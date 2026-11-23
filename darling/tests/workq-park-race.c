/* Host (Linux) stress test for the parked-thread protocol of workq_kernreturn.c.
 *
 * It compiles the REAL sem_down()/sem_up() text out of the source file given at build time
 * (so it can be run against the old and the fixed file) and drives them with the same
 * park / wake / timeout protocol as WQOPS_THREAD_RETURN and WQOPS_QUEUE_REQTHREADS:
 *   waiter: lock; me.sem = 0; insert at head; unlock; sem_down(&me.sem, T);
 *           on "timeout": lock; if (me.sem > 0) woken; else remove from the list; unlock.
 *   waker:  lock; pop head; sem_up(&head->sem); unlock.
 * The "remove" step is where the real code corrupts the list when the waker has already
 * dequeued the entry but the waiter did not see the wakeup (me.sem != 1): a double
 * TAILQ_REMOVE. Here that is counted (stale_remove) instead of executed.
 *
 *   SRC=.../workq_kernreturn.c   (old: git show HEAD:<path>; new: the patched file)
 *   T=$(mktemp -d)
 *   sed -n '/^int sem_down/,/^#define __PTHREAD_PRIORITY_CBIT_USER_INTERACTIVE/p' "$SRC" | sed '$d' > $T/sem.inc
 *   cc -O2 -pthread -include stdbool.h -DSEM_INC="\"$T/sem.inc\"" workq-park-race.c -o $T/race
 *   $T/race [seconds] [waiters] [wakers]      # exit 0 and "RESULT stale_remove=0" when correct
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/queue.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define __simple_printf(...) fprintf(stderr, __VA_ARGS__) /* libsimple in the real file */
#define FUTEX_WAIT 0 /* as in ext/futex.h */
#define FUTEX_WAKE 1

/* Same contract as the Darling shims: __linux_futex() folds every error into -1 (errno set),
 * __linux_futex_reterr() returns the negative errno. */
static int __linux_futex(int *uaddr, int op, int val, const struct timespec *timeout, int *uaddr2, int val3)
{
	long rv = syscall(SYS_futex, uaddr, op, val, timeout, uaddr2, val3);
	return rv < 0 ? -1 : (int) rv;
}
__attribute__((unused)) static int __linux_futex_reterr(int *uaddr, int op, int val, const struct timespec *timeout, int *uaddr2, int val3)
{
	long rv = syscall(SYS_futex, uaddr, op, val, timeout, uaddr2, val3);
	return rv < 0 ? -errno : (int) rv;
}

#include SEM_INC

struct parked { int sem; int in_list; TAILQ_ENTRY(parked) entries; };
static TAILQ_HEAD(, parked) head = TAILQ_HEAD_INITIALIZER(head);
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int stop;
static long woken, timed_out, stale_remove;

static void *waiter(void *arg)
{
	(void) arg;
	while (!stop)
	{
		struct parked me;

		pthread_mutex_lock(&lock);
		me.sem = 0;
		me.in_list = 1;
		TAILQ_INSERT_HEAD(&head, &me, entries);
		pthread_mutex_unlock(&lock);

		if (!sem_down(&me.sem, 1))
		{
			pthread_mutex_lock(&lock);
			if (me.sem > 0)
				__atomic_add_fetch(&woken, 1, __ATOMIC_RELAXED);
			else if (!me.in_list)
				__atomic_add_fetch(&stale_remove, 1, __ATOMIC_RELAXED); /* real code: second TAILQ_REMOVE */
			else
			{
				TAILQ_REMOVE(&head, &me, entries);
				me.in_list = 0;
				__atomic_add_fetch(&timed_out, 1, __ATOMIC_RELAXED);
			}
			pthread_mutex_unlock(&lock);
		}
		else
			__atomic_add_fetch(&woken, 1, __ATOMIC_RELAXED);
	}
	return NULL;
}

static void *waker(void *arg)
{
	(void) arg;
	while (!stop)
	{
		struct parked *t;

		pthread_mutex_lock(&lock);
		t = TAILQ_FIRST(&head);
		if (t)
		{
			TAILQ_REMOVE(&head, t, entries);
			t->in_list = 0;
			sem_up(&t->sem);
		}
		pthread_mutex_unlock(&lock);
		if (!t)
			sched_yield();
	}
	return NULL;
}

int main(int argc, char **argv)
{
	int secs = argc > 1 ? atoi(argv[1]) : 20, nw = argc > 2 ? atoi(argv[2]) : 6, nk = argc > 3 ? atoi(argv[3]) : 2;
	pthread_t th[256];
	int n = 0;

	for (int i = 0; i < nw; i++) pthread_create(&th[n++], NULL, waiter, NULL);
	for (int i = 0; i < nk; i++) pthread_create(&th[n++], NULL, waker, NULL);
	sleep(secs);
	stop = 1;
	/* a waiter may sit in its 1 s wait; wakers are done, so just join */
	for (int i = 0; i < n; i++) pthread_join(th[i], NULL);
	printf("woken=%ld timed_out=%ld\n", woken, timed_out);
	printf("RESULT stale_remove=%ld\n", stale_remove);
	return stale_remove != 0;
}
