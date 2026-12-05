/*
 * Host test for the symlink limit of vchroot_expand().
 *
 * Contract (stat(2), open(2); MAXSYMLINKS in <sys/param.h>): translating a path may follow at most 32 symbolic
 * links, counted over the whole path; the 33rd gives ELOOP. The last component is only followed when the call
 * follows symlinks.
 *
 * Build and run on the host with the TEST mode of vchroot_userspace.c (no guest needed). The TEST mode needs a few
 * host stand-ins (-include of a small header: AT_* aliases, __simple_printf, strncasecmp_l); the file's own
 * command-line main() is renamed away:
 *   cc -DTEST -I<dir holding darling/emulation -> ../../include> -include <stand-ins.h> -c vchroot_eloop_test.c
 *   cc -DTEST -Dmain=vchroot_cli_main -I<same> -include <stand-ins.h> -c vchroot_userspace.c
 *   cc -o vchroot_eloop_test vchroot_eloop_test.o vchroot_userspace.o && ./vchroot_eloop_test
 */
#include <darling/emulation/linux_premigration/vchroot_expand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <stdint.h>

extern int __darling_vchroot(int dfd);

// vchroot_userspace.c references it outside TEST-only paths; __darling_vchroot() never calls it in TEST mode.
int dserver_rpc_vchroot_path(char* buf, unsigned long len, uint64_t* out) { (void)buf; (void)len; (void)out; return -1; }

static int failures;

static void expect(const char* what, const char* path, unsigned flags, int want)
{
	struct vchroot_expand_args a = { .dfd = -100, .flags = flags };
	snprintf(a.path, sizeof a.path, "%s", path);
	int rv = vchroot_expand(&a);
	int ok = (rv == want);
	if (!ok)
		failures++;
	printf("%s %-46s rv=%d want=%d\n", ok ? "PASS" : "FAIL", what, rv, want);
}

int main(void)
{
	char root[] = "/tmp/vchroot-eloop-XXXXXX";
	if (!mkdtemp(root)) { perror("mkdtemp"); return 2; }
	int rfd = open(root, O_RDONLY | O_DIRECTORY);
	if (rfd < 0 || __darling_vchroot(rfd) != 0) { perror("vchroot"); return 2; }

	char cmd[512];
	// dir/self -> .  (the shape of Ruby.framework/.../Headers/ruby/ruby in the macOS SDK)
	snprintf(cmd, sizeof cmd, "mkdir -p %s/dir && ln -s . %s/dir/self", root, root);
	if (system(cmd)) return 2;
	// chain: dir/l1 -> l2 -> ... -> l40 -> real (links nested, each target is itself a link)
	snprintf(cmd, sizeof cmd, "touch %s/dir/real", root);
	if (system(cmd)) return 2;
	for (int i = 40; i >= 1; i--) {
		snprintf(cmd, sizeof cmd, "ln -s %s %s/dir/l%d", i == 40 ? "real" : "x", root, i);
		char target[16];
		if (i != 40) { snprintf(target, sizeof target, "l%d", i + 1); snprintf(cmd, sizeof cmd, "ln -s %s %s/dir/l%d", target, root, i); }
		if (system(cmd)) return 2;
	}

	char p[4096];
	for (int n = 1; n <= 34; n++) {
		if (n != 1 && n != 31 && n != 32 && n != 33 && n != 34) continue;
		strcpy(p, "/dir");
		for (int i = 0; i < n; i++) strcat(p, "/self");
		char what[64];
		snprintf(what, sizeof what, "follow, %d x self", n);
		expect(what, p, VCHROOT_FOLLOW, n <= 32 ? 0 : -ELOOP);
		snprintf(what, sizeof what, "nofollow last, %d x self", n);
		expect(what, p, 0, n <= 33 ? 0 : -ELOOP);
	}
	strcpy(p, "/dir");
	for (int i = 0; i < 200; i++) strcat(p, "/self");
	expect("follow, 200 x self", p, VCHROOT_FOLLOW, -ELOOP);

	expect("chain l9 (32 links to real), follow", "/dir/l9", VCHROOT_FOLLOW, 0);
	expect("chain l8 (33 links to real), follow", "/dir/l8", VCHROOT_FOLLOW, -ELOOP);
	expect("chain l8, last not followed", "/dir/l8", 0, 0);
	expect("chain l1 (40 links), follow", "/dir/l1", VCHROOT_FOLLOW, -ELOOP);

	snprintf(cmd, sizeof cmd, "rm -rf %s", root);
	if (system(cmd)) return 2;
	printf(failures ? "FAILED %d\n" : "all passed\n", failures);
	return failures != 0;
}
