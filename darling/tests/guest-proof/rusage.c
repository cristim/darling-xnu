// darling-xnu#399: ru_maxrss is in bytes, from getrusage() and from wait4().
// Exit 0: fixed, 1: the bug, 2: setup failed.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#define SIZE (32 * 1024 * 1024)

static int setup_failed(void)
{
	printf("MARK rusage setup\n");
	return 2;
}

static void touch(void)
{
	volatile char* p = malloc(SIZE);
	if (!p)
		exit(setup_failed());
	for (size_t i = 0; i < SIZE; i += 4096)
		p[i] = 1;
}

int main(void)
{
	struct rusage self, child;
	int status;
	touch();
	if (getrusage(RUSAGE_SELF, &self) != 0)
		return setup_failed();
	pid_t pid = fork();
	if (pid == 0)
	{
		touch();
		_exit(0);
	}
	if (pid < 0 || wait4(pid, &status, 0, &child) != pid)
		return setup_failed();
	printf("getrusage %ld wait4 %ld (want at least %d bytes)\n", self.ru_maxrss, child.ru_maxrss, SIZE);
	int ok = self.ru_maxrss >= SIZE && child.ru_maxrss >= SIZE;
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
		return setup_failed();
	printf("MARK rusage %s\n", ok ? "ok" : "bug");
	return ok ? 0 : 1;
}
