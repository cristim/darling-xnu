// darling-xnu#408: a failed posix_spawn() leaves no child behind. Valid on macOS too.
// Exit 0: fixed, 1: the bug, 2: setup failed.
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

int main(void)
{
	char* args[] = { "x", NULL };
	char* env[] = { NULL };
	pid_t pid = -1;
	int error = posix_spawn(&pid, "/no/such/program", NULL, NULL, args, env);
	if (error != ENOENT) {
		printf("setup: posix_spawn returned %d\n", error);
		printf("MARK leftover setup\n");
		return 2;
	}
	sleep(1); // the child has exited by now
	pid_t left = waitpid(-1, NULL, WNOHANG);
	if (left == -1 && errno == ECHILD) {
		printf("MARK leftover ok\n");
		return 0;
	}
	// the failed spawn's own child, whose pid posix_spawn() wrote out
	if (pid > 0 && left == pid) {
		printf("MARK leftover bug\n");
		return 1;
	}
	printf("setup: waitpid returned %d, spawned pid %d (errno %d)\n", left, pid, errno);
	printf("MARK leftover setup\n");
	return 2;
}
