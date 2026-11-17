// SPDX-License-Identifier: GPL-3.0-or-later
// A guarded descriptor remembers its guard: guarded_close_np refuses a different guard (EPERM) and an
// unguarded descriptor (EINVAL), and the guard does not outlive the descriptor. Errors as in
// bsd/kern/kern_guarded.c (fp_lookup_guarded); the prototypes are the PRIVATE ones of bsd/sys/guarded.h.
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

typedef uint64_t guardid_t;
extern int guarded_open_np(const char *path, const guardid_t *guard, unsigned guardflags, int flags, ...);
extern int guarded_kqueue_np(const guardid_t *guard, unsigned guardflags);
extern int guarded_close_np(int fd, const guardid_t *guard);
extern int change_fdguard_np(int fd, const guardid_t *guard, unsigned guardflags,
    const guardid_t *nguard, unsigned nguardflags, int *fdflagsp);

#define GUARD_CLOSE (1u << 0)
#define GUARD_DUP (1u << 1)
#define MANY 1500
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define CHECK_ERRNO(call, e) CHECK((call) == -1 && errno == (e))
#define OPEN_FLAGS (O_RDWR | O_CREAT | O_CLOEXEC)

static int is_open(int fd) { return fcntl(fd, F_GETFD) != -1; }

int main(void) {
	const char *path = "/tmp/guarded-fd-guard.dat";
	guardid_t g = 0x1122334455667788ULL, bad = 0x99, g2 = 0x5566, zero = 0;
	int fl = 0;

	/* the descriptor keeps its guard; a different guard and no guard are refused and leave it open */
	int fd = guarded_open_np(path, &g, GUARD_CLOSE | GUARD_DUP, OPEN_FLAGS, 0600);
	CHECK(fd >= 0);
	CHECK_ERRNO(guarded_close_np(fd, &bad), EPERM);
	CHECK(is_open(fd));
	CHECK_ERRNO(guarded_close_np(fd, NULL), EFAULT);
	CHECK(is_open(fd));
	CHECK(guarded_close_np(fd, &g) == 0);
	CHECK(!is_open(fd));
	CHECK_ERRNO(guarded_close_np(fd, &g), EBADF);

	/* an unguarded descriptor is EINVAL, an unopened one EBADF */
	int plain = open(path, O_RDWR);
	CHECK(plain >= 0);
	CHECK_ERRNO(guarded_close_np(plain, &g), EINVAL);
	CHECK(is_open(plain));
	CHECK_ERRNO(guarded_close_np(900, &g), EBADF);
	CHECK_ERRNO(guarded_close_np(-1, &g), EBADF);

	/* the guard does not survive a plain close: the next descriptor with this number is unguarded */
	close(plain);
	fd = guarded_open_np(path, &g, GUARD_DUP, OPEN_FLAGS, 0600);
	CHECK(fd >= 0);
	close(fd);
	plain = open(path, O_RDWR);
	CHECK(plain == fd);
	CHECK_ERRNO(guarded_close_np(plain, &g), EINVAL);

	/* nor a dup2 over it */
	fd = guarded_open_np(path, &g, GUARD_DUP, OPEN_FLAGS, 0600);
	CHECK(fd >= 0);
	CHECK(dup2(plain, fd) == fd);
	CHECK_ERRNO(guarded_close_np(fd, &g), EINVAL);
	close(fd);
	close(plain);

	/* change_fdguard_np guards, re-guards and unguards */
	int a = open(path, O_RDWR), b = open(path, O_RDWR);
	CHECK(a >= 0 && b >= 0);
	CHECK(change_fdguard_np(a, NULL, 0, &g, GUARD_DUP, &fl) == 0);
	CHECK_ERRNO(guarded_close_np(a, &bad), EPERM);
	CHECK(change_fdguard_np(a, &g, GUARD_DUP, &g2, GUARD_DUP, &fl) == 0);
	CHECK_ERRNO(guarded_close_np(a, &g), EPERM);
	CHECK(guarded_close_np(a, &g2) == 0);
	CHECK(change_fdguard_np(b, NULL, 0, &g, GUARD_DUP, &fl) == 0);
	CHECK(change_fdguard_np(b, &g, GUARD_DUP, NULL, 0, &fl) == 0);
	CHECK_ERRNO(guarded_close_np(b, &g), EINVAL);
	close(b);

	/* a guarded kqueue */
	int kq = guarded_kqueue_np(&g, GUARD_DUP);
	CHECK(kq >= 0);
	CHECK_ERRNO(guarded_close_np(kq, &bad), EPERM);
	CHECK(guarded_close_np(kq, &g) == 0);

	/* a plain close of a guarded kqueue forgets the guard, and closing a descriptor leaves its neighbours alone */
	kq = guarded_kqueue_np(&g, GUARD_DUP);
	CHECK(kq >= 0);
	close(kq);
	plain = open(path, O_RDWR);
	CHECK(plain == kq);
	CHECK_ERRNO(guarded_close_np(plain, &g), EINVAL);
	a = guarded_open_np(path, &g, GUARD_DUP, OPEN_FLAGS, 0600);
	b = guarded_open_np(path, &g, GUARD_DUP, OPEN_FLAGS, 0600);
	CHECK(a >= 0 && b >= 0);
	close(a);
	CHECK_ERRNO(guarded_close_np(b, &bad), EPERM);
	CHECK(guarded_close_np(b, &g) == 0);
	close(plain);

	/* O_CLOEXEC is required, as in XNU */
	CHECK_ERRNO(guarded_open_np(path, &g, GUARD_DUP, O_RDWR | O_CREAT, 0600), EINVAL);

	/* change_fdguard_np takes the old guard and its flags only when they are the recorded ones */
	a = open(path, O_RDWR);
	CHECK(a >= 0);
	CHECK(change_fdguard_np(a, NULL, 0, &g, GUARD_DUP, &fl) == 0);
	CHECK_ERRNO(change_fdguard_np(a, &bad, GUARD_DUP, NULL, 0, &fl), EPERM);
	CHECK_ERRNO(change_fdguard_np(a, &g, GUARD_DUP | GUARD_CLOSE, NULL, 0, &fl), EPERM);
	CHECK_ERRNO(change_fdguard_np(a, &bad, GUARD_DUP, &g2, GUARD_DUP, &fl), EPERM);
	CHECK_ERRNO(guarded_close_np(a, &bad), EPERM);
	CHECK_ERRNO(change_fdguard_np(a, &bad, GUARD_DUP, &zero, GUARD_DUP, &fl), EINVAL);   /* the new guard is validated first */
	CHECK_ERRNO(change_fdguard_np(a, &bad, GUARD_DUP, &g2, GUARD_CLOSE, &fl), EINVAL);
	CHECK_ERRNO(change_fdguard_np(a, &zero, GUARD_DUP, NULL, 0, &fl), EPERM);   /* a zero old guard on a guarded fd */
	CHECK(change_fdguard_np(a, &g, GUARD_DUP, NULL, 0, &fl) == 0);
	close(a);

	/* a fork child has no descriptor that guarded_open_np or guarded_kqueue_np made, nor one guarded with GUARD_CLOSE */
	int opened = guarded_open_np(path, &g, GUARD_DUP, OPEN_FLAGS, 0600);
	int kqf = guarded_kqueue_np(&g, GUARD_DUP);
	int closing = open(path, O_RDWR), staying = open(path, O_RDWR);
	CHECK(opened >= 0 && kqf >= 0 && closing >= 0 && staying >= 0);
	CHECK(change_fdguard_np(closing, NULL, 0, &g, GUARD_DUP | GUARD_CLOSE, &fl) == 0);
	CHECK(change_fdguard_np(staying, NULL, 0, &g, GUARD_DUP, &fl) == 0);
	pid_t child = fork();
	CHECK(child >= 0);
	if (child == 0)
		_exit((!is_open(opened) && !is_open(kqf) && !is_open(closing) && is_open(staying)) ? 0 : 1);
	int status = 0;
	CHECK(waitpid(child, &status, 0) == child);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	CHECK(is_open(opened) && is_open(kqf) && is_open(closing) && is_open(staying));
	CHECK(guarded_close_np(opened, &g) == 0 && guarded_close_np(kqf, &g) == 0);
	CHECK(change_fdguard_np(closing, &g, GUARD_DUP | GUARD_CLOSE, NULL, 0, &fl) == 0);
	CHECK(change_fdguard_np(staying, &g, GUARD_DUP, NULL, 0, &fl) == 0);
	close(closing);
	close(staying);

	/* a guarded kqueue is closed by libkqueue in a fork child; closing it here too would close the descriptor
	   that fork gave the child's darlingserver pipes, which take the lowest free numbers. The child makes Mach
	   calls and a pipe right after the fork (they need those pipes); every second child execs. The kqueue sits
	   above 0 to 3 free numbers, so one of the new pipes lands on it. */
	for (int round = 0; round < 4; round++) {
		int extra[4];
		for (int i = 0; i <= round; i++) {
			extra[i] = open(path, O_RDWR);
			CHECK(extra[i] >= 0);
		}
		kqf = guarded_kqueue_np(&g, GUARD_DUP);
		CHECK(kqf >= 0);
		for (int i = 0; i <= round; i++)
			close(extra[i]);
		child = fork();
		CHECK(child >= 0);
		if (child == 0) {
			int fds[2];
			char c = 'x';
			for (int i = 0; i < 100; i++) {
				mach_port_t port;
				if (mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port) != KERN_SUCCESS ||
				    mach_port_destroy(mach_task_self(), port) != KERN_SUCCESS)
					_exit(2);
			}
			if (pipe(fds) != 0 || write(fds[1], &c, 1) != 1 || read(fds[0], &c, 1) != 1)
				_exit(3);
			if (round & 1) {
				execl("/bin/echo", "echo", NULL);
				_exit(4);
			}
			_exit(0);
		}
		status = 0;
		CHECK(waitpid(child, &status, 0) == child);
		if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
			printf("FAIL round %d: the child of a guarded kqueue ended with status 0x%x\n", round, status);
			return 1;
		}
		CHECK(guarded_close_np(kqf, &g) == 0);
	}

	/* far more guarded descriptors than the 1024 slots of the internal guard table */
	struct rlimit rl = { 4096, 4096 };
	struct rlimit cur;
	CHECK(getrlimit(RLIMIT_NOFILE, &cur) == 0);
	if (cur.rlim_cur < rl.rlim_cur) {
		rl.rlim_max = cur.rlim_max < rl.rlim_max ? cur.rlim_max : rl.rlim_max;
		rl.rlim_cur = rl.rlim_max;
		CHECK(setrlimit(RLIMIT_NOFILE, &rl) == 0);
	}
	static int many[MANY];
	for (int i = 0; i < MANY; i++) {
		many[i] = guarded_open_np(path, &g, GUARD_DUP, OPEN_FLAGS, 0600);
		if (many[i] < 0) {
			printf("FAIL guarded_open_np #%d failed with errno %d\n", i, errno);
			return 1;
		}
	}
	for (int i = 0; i < MANY; i++)
		CHECK_ERRNO(guarded_close_np(many[i], &bad), EPERM);
	for (int i = 0; i < MANY; i++)
		CHECK(guarded_close_np(many[i], &g) == 0);

	unlink(path);
	puts("PASS: guarded descriptors keep their guard until they are closed");
	return 0;
}
