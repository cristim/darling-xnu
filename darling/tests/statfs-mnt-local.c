// SPDX-License-Identifier: GPL-3.0-or-later
// statfs reports MNT_LOCAL for local filesystems. SQLite (os_unix.c, autoProxy) uses proxy locking, with dotlock
// directories that outlive a killed process, for every database on a filesystem without MNT_LOCAL.
#include <stdio.h>
#include <sys/mount.h>

static int failed;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed = 1; } } while (0)

int main(void) {
	const char *paths[] = { "/", "/tmp", "/Users" };
	for (int i = 0; i < 3; i++) {
		struct statfs sf;
		int rc = statfs(paths[i], &sf);
		printf("%s rc=%d type=%s flags=0x%x\n", paths[i], rc, rc == 0 ? sf.f_fstypename : "?", rc == 0 ? sf.f_flags : 0);
		CHECK(rc == 0);
		CHECK(rc == 0 && (sf.f_flags & MNT_LOCAL));
	}
	printf(failed ? "FAIL\n" : "PASS\n");
	return failed;
}
