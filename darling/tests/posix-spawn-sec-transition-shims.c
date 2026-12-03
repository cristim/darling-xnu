// posix_spawnattr_set_use_sec_transition_shims_np(): a valid attribute is accepted (the request is dropped, Darling has no kernel
// support for the shims), an uninitialised or NULL attribute is EINVAL, and the attribute still spawns a child.
//   clang -o /tmp/posix-spawn-sec-transition-shims darling/tests/posix-spawn-sec-transition-shims.c   (run inside Darling; any arch)
// Exits non-zero on failure.
#include <errno.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/wait.h>

extern int posix_spawnattr_set_use_sec_transition_shims_np(const posix_spawnattr_t* attr, uint32_t flags);
extern char** environ;

static int fail;

static void check(bool ok, const char* what)
{
	printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
	fail |= !ok;
}

int main(void)
{
	posix_spawnattr_t attr;
	posix_spawnattr_init(&attr);
	check(posix_spawnattr_set_use_sec_transition_shims_np(&attr, 1) == 0, "valid attribute is accepted");
	check(posix_spawnattr_set_use_sec_transition_shims_np(NULL, 1) == EINVAL, "NULL attribute is EINVAL");
	posix_spawnattr_t empty = NULL;
	check(posix_spawnattr_set_use_sec_transition_shims_np(&empty, 1) == EINVAL, "uninitialised attribute is EINVAL");

	pid_t pid;
	char* argv[] = { "true", NULL };
	int status = -1;
	check(posix_spawn(&pid, "/usr/bin/true", NULL, &attr, argv, environ) == 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0,
		"a child still spawns with the attribute");
	posix_spawnattr_destroy(&attr);
	return fail;
}
