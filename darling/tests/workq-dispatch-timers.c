/* Guest stress test for the workqueue emulation (sys_workq_kernreturn: parked-thread list, sem_down/sem_up).
 *
 * Notes under Darling crashed intermittently with SIGSEGV on the dispatch manager thread inside
 * sys_workq_kernreturn, reached from _dispatch_timers_run -> _dispatch_root_queue_poke_slow ->
 * _pthread_workqueue_addthreads. A worker that parks itself races a REQTHREADS wakeup; with the old
 * sem_down()/sem_up() the wakeup can be lost, the worker then times out (15 s) although it was already
 * dequeued, removes its entry a second time and leaves a dangling pointer in the parked list.
 *
 * The test provokes that window: many timer sources on every global-queue QoS fire in short intervals and each
 * fire async-dispatches several short jobs (so many workers park and are woken in quick succession); the burst is
 * followed by an idle phase longer than the 15 s park timeout (workers time out and exit); then it repeats.
 * Per cycle it checks that every dispatched job ran (a lost wakeup also leaks a workq_sem slot, which hangs the
 * pool after 64 of them). A broken pool shows up as SIGSEGV (process dies), as a FAIL line, or as a watchdog abort.
 *
 * Usage: workq-dispatch-timers [cycles=4] [burst_seconds=4] [idle_seconds=17]
 * Prints PASS/FAIL lines and "RESULT failures=N" on stderr; exit status is the failure count (capped at 100).
 */
#include <dispatch/dispatch.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NTIMERS 48
#define JOBS_PER_FIRE 4

static atomic_long dispatched, completed;
static atomic_int running;
static int failures;

static const qos_class_t qos_list[] = {
	QOS_CLASS_USER_INTERACTIVE, QOS_CLASS_USER_INITIATED, QOS_CLASS_DEFAULT, QOS_CLASS_UTILITY, QOS_CLASS_BACKGROUND,
};

static void pass(const char* what) { fprintf(stderr, "PASS: %s\n", what); }
static void fail(const char* what) { failures++; fprintf(stderr, "FAIL: %s\n", what); }

static void job(void* ctx)
{
	/* a few microseconds of work, then maybe chain another job: threads finish quickly and park again */
	unsigned n = (unsigned)(uintptr_t) ctx;
	for (volatile unsigned i = 0; i < 200 + (n % 7) * 100; i++) {}
	if (n % 5 == 0)
		usleep(50);
	atomic_fetch_add(&completed, 1);
}

static void fire(void* ctx)
{
	unsigned t = (unsigned)(uintptr_t) ctx;
	if (!atomic_load(&running))
		return;
	for (int k = 0; k < JOBS_PER_FIRE; k++)
	{
		dispatch_queue_t q = dispatch_get_global_queue(qos_list[(t + k) % 5], 0);
		atomic_fetch_add(&dispatched, 1);
		dispatch_async_f(q, (void*)(uintptr_t)(t * 31 + k), job);
	}
}

static dispatch_source_t timers[NTIMERS];

static void start_timers(void)
{
	for (unsigned t = 0; t < NTIMERS; t++)
	{
		dispatch_queue_t q = dispatch_get_global_queue(qos_list[t % 5], 0);
		timers[t] = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, q);
		dispatch_source_set_timer(timers[t], dispatch_time(DISPATCH_TIME_NOW, 1000000),
			(1 + t % 9) * 1000000ull /* 1..9 ms */, 0);
		dispatch_set_context(timers[t], (void*)(uintptr_t) t);
		dispatch_source_set_event_handler_f(timers[t], fire);
		dispatch_resume(timers[t]);
	}
}

static void stop_timers(void)
{
	atomic_store(&running, 0);
	for (unsigned t = 0; t < NTIMERS; t++)
	{
		dispatch_source_cancel(timers[t]);
		dispatch_release(timers[t]);
	}
}

int main(int argc, char** argv)
{
	int cycles = argc > 1 ? atoi(argv[1]) : 4;
	int burst = argc > 2 ? atoi(argv[2]) : 4;
	int idle = argc > 3 ? atoi(argv[3]) : 17;

	atomic_store(&running, 1);
	start_timers();

	for (int c = 0; c < cycles; c++)
	{
		char msg[128];

		atomic_store(&running, 1);
		sleep(burst);
		atomic_store(&running, 0);

		/* a fire already running when `running` was cleared may still dispatch: let it finish before the two counters are compared */
		usleep(500000);
		/* every job must finish well within the idle time */
		for (int w = 0; w < idle * 10 && atomic_load(&completed) != atomic_load(&dispatched); w++)
			usleep(100000);
		long done = atomic_load(&completed), sent = atomic_load(&dispatched);
		snprintf(msg, sizeof msg, "cycle %d: %ld jobs dispatched, %ld completed", c, sent, done);
		if (done == sent)
			pass(msg);
		else
			fail(msg);
		/* idle: parked workers pass the 15 s timeout and exit; the next burst must respawn them cleanly */
		sleep(idle);
	}
	stop_timers();
	fprintf(stderr, "RESULT failures=%d\n", failures);
	return failures > 100 ? 100 : failures;
}
