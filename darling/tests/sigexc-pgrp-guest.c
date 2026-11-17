/*
 * Guest test: the signal-exception handler must act on the signalled process only.
 *
 * V (victim) and B (bystander) share one process group of their own. V is made to reach
 * sigexc_handler's default-action emulation, and B must be left alone.
 *   crash:  V dereferences NULL (SIGSEGV, default action re-raised)  -> V dies, B is not signalled
 *   tstp:   V receives SIGTSTP (default action emulated as a stop)   -> V stops, B keeps running
 * pid 0 in either re-send would reach B (and every other member of the group).
 *
 * Build and run inside a Darling guest; prints PASS or FAIL and exits 0 or 1.
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void sleep_ms(long ms)
{
	struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
	nanosleep(&ts, NULL);
}

/* Child in the group led by `pgid` (0: lead a new one). `crash` selects what the victim does. */
static pid_t spawn(pid_t pgid, int crash)
{
	pid_t p = fork();
	if (p < 0) {
		perror("fork");
		exit(2);
	}
	if (p == 0) {
		struct rlimit rl = { 0, 0 };
		setrlimit(RLIMIT_CORE, &rl);
		setpgid(0, pgid);
		if (crash) {
			sleep_ms(300); /* let the parent finish placing the bystander in the group */
			*(volatile int *) 0 = 1;
		}
		for (;;)
			pause();
	}
	setpgid(p, pgid ? pgid : p); /* both sides call it, so neither races the other */
	return p;
}

/* Wait up to 5 s for `p` to change state; returns waitpid's result and fills *st. */
static pid_t wait_state(pid_t p, int *st)
{
	for (int i = 0; i < 500; i++) {
		pid_t r = waitpid(p, st, WNOHANG | WUNTRACED);
		if (r != 0)
			return r;
		sleep_ms(10);
	}
	return 0;
}

static int bystander_untouched(pid_t b)
{
	int st;
	sleep_ms(500); /* anything V's handler sent has been delivered by now */
	return waitpid(b, &st, WNOHANG | WUNTRACED) == 0;
}

static void reap(pid_t p)
{
	int st;
	kill(p, SIGCONT);
	kill(p, SIGKILL);
	waitpid(p, &st, 0);
}

static int failures;

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "NOT OK", what);
	if (!ok)
		failures++;
}

int main(void)
{
	int st = 0;
	pid_t v, b;

	v = spawn(0, 1);
	b = spawn(v, 0);
	pid_t r = wait_state(v, &st);
	check(r == v && WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV, "crash: victim dies of SIGSEGV");
	check(bystander_untouched(b), "crash: bystander in the same process group is not signalled");
	reap(b);

	v = spawn(0, 0);
	b = spawn(v, 0);
	sleep_ms(300);
	kill(v, SIGTSTP);
	r = wait_state(v, &st);
	check(r == v && WIFSTOPPED(st), "tstp: victim stops");
	check(bystander_untouched(b), "tstp: bystander in the same process group keeps running");
	reap(v);
	reap(b);

	if (failures) {
		printf("FAIL: sigexc re-sent a signal beyond the signalled process (%d checks)\n", failures);
		return 1;
	}
	printf("PASS: sigexc default-action emulation leaves the process group alone\n");
	return 0;
}
