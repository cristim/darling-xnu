#include <darling/emulation/xnu_syscall/bsd/impl/fcntl/fcntl.h>

#include <sys/errno.h>
#include <sys/fcntl.h>

#include <darling/emulation/xnu_syscall/bsd/impl/fcntl/open.h>
#include <darling/emulation/common/base.h>
#include <darling/emulation/common/simple.h>
#include <darling/emulation/conversion/fcntl/fcntl.h>
#include <darling/emulation/conversion/fcntl/open.h>
#include <darling/emulation/conversion/errno.h>
#include <darling/emulation/linux_premigration/linux-syscalls/linux.h>
#include <darling/emulation/xnu_syscall/bsd/helper/bsdthread/cancelable.h>
#include <darling/emulation/xnu_syscall/bsd/helper/misc/fdpath.h>

#ifndef O_NOFOLLOW
#   define O_NOFOLLOW 0x0100
#endif
#ifndef O_DIRECTORY
#   define O_DIRECTORY 0x100000
#endif
#ifndef MAXPATHLEN
#	define MAXPATHLEN 1024
#endif
// bsd/sys/fcntl.h, xnu-7195.141.2; the SDK header this file is built against does not define them.
#ifndef F_OFD_SETLK
#	define F_OFD_SETLK 90
#	define F_OFD_SETLKW 91
#	define F_OFD_GETLK 92
#	define F_OFD_SETLKWTIMEOUT 93
#endif
#ifndef F_SETLKWTIMEOUT
#	define F_SETLKWTIMEOUT 10
#endif
// Linux's numbers (asm-generic/fcntl.h; the same on x86_64, arm64 and i386).
#ifndef LINUX_F_OFD_GETLK
#	define LINUX_F_OFD_GETLK 36
#	define LINUX_F_OFD_SETLK 37
#	define LINUX_F_OFD_SETLKW 38
#endif
// bsd/sys/fcntl.h, xnu-7195.141.2 (same as above).
#ifndef F_SETCONFINED
#	define F_SETCONFINED 95
#endif
#ifndef F_GETCONFINED
#	define F_GETCONFINED 96
#endif

int oflags_bsd_to_linux(int flags);
int oflags_linux_to_bsd(int flags);

extern int sprintf(char *str, const char *format, ...);
long sys_readlink(const char* path, char* buf, unsigned long bsize);

extern void kqueue_dup(int oldfd, int newfd);

static short int flock_type_linux_to_bsd(short int linux) {
	switch (linux) {
		case LINUX_F_RDLCK: return F_RDLCK;
		case LINUX_F_WRLCK: return F_WRLCK;
		case LINUX_F_UNLCK: return F_UNLCK;
		default:            return -1;
	};
};

static short int flock_type_bsd_to_linux(short int bsd) {
	switch (bsd) {
		case F_RDLCK: return LINUX_F_RDLCK;
		case F_WRLCK: return LINUX_F_WRLCK;
		case F_UNLCK: return LINUX_F_UNLCK;
		default:      return -1;
	};
};

static int cmd_bsd_to_linux(int bsd) {
	switch (bsd) {
		case F_DUPFD:  return LINUX_F_DUPFD;
		case F_GETFD:  return LINUX_F_GETFD;
		case F_SETFD:  return LINUX_F_SETFD;
		case F_GETFL:  return LINUX_F_GETFL;
		case F_SETFL:  return LINUX_F_SETFL;
		case F_GETOWN: return LINUX_F_GETOWN;
		case F_SETOWN: return LINUX_F_SETOWN;
		case F_SETLK:  return LINUX_F_SETLK;
		case F_SETLKW: return LINUX_F_SETLKW;
		case F_GETLK:  return LINUX_F_GETLK;
		// Linux (3.15 and later) has open file description locks with the same semantics under other numbers.
		case F_OFD_SETLK:  return LINUX_F_OFD_SETLK;
		case F_OFD_SETLKW: return LINUX_F_OFD_SETLKW;
		case F_OFD_GETLK:  return LINUX_F_OFD_GETLK;
		case F_DUPFD_CLOEXEC: return LINUX_F_DUPFD_CLOEXEC;
		default:       return -1;
	};
};

long sys_fcntl(int fd, int cmd, long arg)
{
	CANCELATION_POINT();
	return sys_fcntl_nocancel(fd, cmd, arg);
}

#ifdef __LP64__
// struct flocktimeout of bsd/sys/fcntl.h: the lock request and a relative timeout (the 64-bit Darwin timespec).
struct bsd_flocktimeout {
	struct bsd_flock fl;
	long tv_sec;
	long tv_nsec;
};

// F_SETLKWTIMEOUT and F_OFD_SETLKWTIMEOUT are F_SETLKW and F_OFD_SETLKW that give up after a timeout and then fail with
// ETIMEDOUT (bsd/kern/kern_lockf.c, lf_setlock: EWOULDBLOCK becomes ETIMEDOUT; xnu-7195.141.2). Linux has no timed lock (a real
// blocking wait with a timeout would need a helper thread or a timer around F_(OFD_)SETLKW), so this is an approximation: the
// non-blocking command is tried until it succeeds or the time is up, sleeping 1 ms and doubling up to 20 ms between tries. Its limits:
// a release is noticed up to 20 ms late, and there is no queueing, so a waiter can lose to a newcomer (xnu serves waiters in order).
// The deadline uses CLOCK_MONOTONIC. A timeout of {0, 0} has no deadline (xnu's msleep sets one only when tv_sec or tv_nsec is
// non-zero, bsd/kern/kern_synch.c). DEVIATION: a timeout too large for a signed 64-bit nanosecond count also has no deadline here (xnu
// wraps the unsigned product instead). DEVIATION: xnu does not validate the
// timespec (it computes tv_sec * 1e9 + tv_nsec unsigned, so a negative value becomes a huge timeout); here a negative field or a
// tv_nsec >= 1e9 is EINVAL, so garbage does not wait forever.
// More limits: the sleep is interruptible and a signal ends the wait with EINTR, even for a handler installed with SA_RESTART (xnu
// restarts the call then; a plain F_SETLKW here restarts too); a signal that arrives between the try and the sleep is handled but
// does not end the wait; xnu's deadlock detection (EDEADLK) is not reproduced; a pthread_cancel during the wait is only acted on at
// the next call.
static long lock_with_timeout(int fd, int linux_cmd, struct bsd_flocktimeout* request)
{
	struct linux_flock lfl;
	long start[2], now[2], sleep_for[2];

	if (request->tv_sec < 0 || request->tv_nsec < 0 || request->tv_nsec >= 1000000000L)
		return -EINVAL;
	lfl.l_type = flock_type_bsd_to_linux(request->fl.l_type);
	lfl.l_whence = request->fl.l_whence;
	lfl.l_start = request->fl.l_start;
	lfl.l_len = request->fl.l_len;
	// Linux requires l_pid == 0 for an open file description lock; the field is not used for the others.
	lfl.l_pid = 0;

	long timeout_ns = (request->tv_sec == 0 && request->tv_nsec == 0) || request->tv_sec >= 9223372035L
	                  ? 0x7fffffffffffffffL // no deadline
	                  : request->tv_sec * 1000000000L + request->tv_nsec;
	long delay_ns = 1000000;
	LINUX_SYSCALL(__NR_clock_gettime, 1 /* CLOCK_MONOTONIC */, start);
	for (;;) {
#ifdef __NR_fcntl64
		long ret = LINUX_SYSCALL(__NR_fcntl64, fd, linux_cmd, &lfl);
#else
		long ret = LINUX_SYSCALL(__NR_fcntl, fd, linux_cmd, &lfl);
#endif
		if (ret >= 0)
			return 0;
		if (ret != -11 /* EAGAIN */ && ret != -13 /* EACCES */)
			return errno_linux_to_bsd(ret);

		LINUX_SYSCALL(__NR_clock_gettime, 1, now);
		long elapsed_ns = (now[0] - start[0]) * 1000000000L + (now[1] - start[1]);
		if (elapsed_ns >= timeout_ns)
			return -ETIMEDOUT;
		long left_ns = timeout_ns - elapsed_ns;
		long nap_ns = delay_ns < left_ns ? delay_ns : left_ns;
		sleep_for[0] = nap_ns / 1000000000L;
		sleep_for[1] = nap_ns % 1000000000L;
		long slept = LINUX_SYSCALL(__NR_nanosleep, sleep_for, 0);
		if (slept == -4 /* EINTR: a signal arrived */)
			return errno_linux_to_bsd(slept);
		if (delay_ns < 20000000L)
			delay_ns *= 2;
	}
}
#endif

// The Linux F_GETFL of a descriptor: its flags, or a negative Linux errno (EBADF when it is not open). Used by the commands
// that only need to know that the descriptor is valid, or how it was opened.
static long linux_fd_flags(int fd)
{
#ifdef __NR_fcntl64
	return LINUX_SYSCALL(__NR_fcntl64, fd, LINUX_F_GETFL, 0);
#else
	return LINUX_SYSCALL(__NR_fcntl, fd, LINUX_F_GETFL, 0);
#endif
}

long sys_fcntl_nocancel(int fd, int cmd, long arg)
{
	int ret, linux_cmd = cmd_bsd_to_linux(cmd);
	long original_arg = arg;

#ifndef __LP64__
	// 32-bit Linux takes a struct flock64 for the open file description locks, not the struct flock built below.
	if (cmd == F_OFD_SETLK || cmd == F_OFD_SETLKW || cmd == F_OFD_GETLK)
		return -EINVAL;
#endif

	switch (cmd)
	{
		case F_CHECK_LV:
			return 0;
		case F_SETFD:
			if (arg & ~FD_CLOEXEC)
				return -EINVAL;
			break;
		case F_SETFL:
			arg = oflags_bsd_to_linux(arg);
			break;
		case F_GETPATH:
		{
			ret = fdpath(fd, arg, MAXPATHLEN);
			if (ret < 0)
				return errno_linux_to_bsd(ret);

			return 0;
		}
		case F_SETLK:
		case F_SETLKW:
		case F_GETLK:
		case F_OFD_SETLK:
		case F_OFD_SETLKW:
		case F_OFD_GETLK: {
			struct bsd_flock* bsd_struct = arg;
			struct linux_flock* linux_struct = __builtin_alloca(sizeof(struct linux_flock));
			linux_struct->l_type = flock_type_bsd_to_linux(bsd_struct->l_type);
			linux_struct->l_whence = bsd_struct->l_whence;
			linux_struct->l_start = bsd_struct->l_start;
			linux_struct->l_len = bsd_struct->l_len;
			linux_struct->l_pid = bsd_struct->l_pid;
			// Linux requires l_pid == 0 for an open file description lock (it belongs to the description, not to a process).
			if (cmd == F_OFD_SETLK || cmd == F_OFD_SETLKW || cmd == F_OFD_GETLK)
				linux_struct->l_pid = 0;
			arg = linux_struct;
		} break;
		case F_FULLFSYNC: {
			ret = LINUX_SYSCALL1(__NR_fsync, fd);
			if (ret < 0)
				ret = errno_linux_to_bsd(ret);
			return 0;
		};
		// F_RDAHEAD and F_NOCACHE set or clear a per-file advisory flag and return 0 (bsd/kern/kern_descrip.c, xnu-7195.141.2).
		// Linux keeps the page cache and read-ahead on for every file; posix_fadvise() has per-description hints, but none
		// that matches these two flags closely enough to be worth mapping, so the call only checks that the descriptor
		// is open. GUESS: a descriptor that is not a regular file is accepted too (xnu answers EBADF for a non-vnode).
		case F_RDAHEAD:
		case F_NOCACHE:
			ret = linux_fd_flags(fd);
			if (ret < 0)
				return errno_linux_to_bsd(ret);
			return 0;
		// F_BARRIERFSYNC is fsync plus a barrier to the drive (xnu: a VNOP_IOCTL on the vnode). fsync is at least as
		// strong as a barrier, which is the safe direction.
		case F_BARRIERFSYNC:
			ret = LINUX_SYSCALL1(__NR_fsync, fd);
			if (ret < 0)
				return errno_linux_to_bsd(ret);
			return 0;
		// F_PUNCHHOLE deallocates a range of the file: xnu needs the file open for writing (EPERM otherwise) and hands the
		// fpunchhole_t to the file system (bsd/kern/kern_descrip.c, xnu-7195.141.2; its fp_flags field is unused). Linux has
		// the same operation as fallocate(FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE), which leaves the file size alone.
		// Only for 64-bit guests: the 32-bit fallocate passes the offsets in register pairs, not done here.
		case F_PUNCHHOLE: {
#ifdef __LP64__
			fpunchhole_t* hole = (fpunchhole_t*) arg;
			ret = linux_fd_flags(fd);
			if (ret < 0)
				return errno_linux_to_bsd(ret);
			if ((ret & (LINUX_O_WRONLY | LINUX_O_RDWR)) == 0) // O_RDONLY: no write access
				return -EPERM;
			ret = LINUX_SYSCALL4(__NR_fallocate, fd, 0x03 /* PUNCH_HOLE | KEEP_SIZE */, hole->fp_offset, hole->fp_length);
			if (ret < 0)
				return errno_linux_to_bsd(ret);
			return 0;
#else
			return -EINVAL;
#endif
		}
		// F_SETCONFINED marks a close-on-fork, undup'ed descriptor as confined for good (it can never be passed to another
		// process, and clearing the mark fails with EPERM); F_GETCONFINED reports the mark (bsd/kern/kern_descrip.c,
		// xnu-7195.141.2). libsqlite3 sets it on the Notes database descriptors and logs "Failed to confine fd" when the
		// call fails (seen in the log of a Notes run).
		// Linux has no close-on-fork flag and nothing here passes descriptors between processes, so there is nothing to
		// enforce: the mark is accepted, clearing it fails like xnu's, and GUESS: the mark is not recorded, so
		// F_GETCONFINED always answers 0 and the EBADF/EAGAIN xnu gives for a descriptor that is not close-on-fork or is
		// duplicated is not reproduced.
		case F_SETCONFINED:
			ret = linux_fd_flags(fd);
			if (ret < 0)
				return errno_linux_to_bsd(ret);
			if (!(int) arg) // xnu tests the low 32 bits of the argument
				return -EPERM;
			return 0;
		case F_GETCONFINED:
			ret = linux_fd_flags(fd);
			if (ret < 0)
				return errno_linux_to_bsd(ret);
			return 0;
		case F_SETLKWTIMEOUT:
		case F_OFD_SETLKWTIMEOUT:
#ifdef __LP64__
			return lock_with_timeout(fd, cmd == F_OFD_SETLKWTIMEOUT ? LINUX_F_OFD_SETLK : LINUX_F_SETLK,
			    (struct bsd_flocktimeout*) arg);
#else
			return -EINVAL; // 32-bit Linux takes a struct flock64; not done here
#endif
		// Linux files have no per-file data protection, which is iOS's
		// class D. iOS apps (Cydia's setnsfpn) query and set it.
		case F_GETPROTECTIONCLASS:
			return 4;
		case F_SETPROTECTIONCLASS:
			return 0;
		// TODO: implement remaining commands
		default:
			if (linux_cmd == -1)
				return -EINVAL;
	}

#ifdef __NR_fcntl64
	ret = LINUX_SYSCALL(__NR_fcntl64, fd, linux_cmd, arg);
#else
	ret = LINUX_SYSCALL(__NR_fcntl, fd, linux_cmd, arg);
#endif
	if (ret < 0)
	{
		ret = errno_linux_to_bsd(ret);
		return ret;
	}

	switch (cmd)
	{
		case F_GETFL:
			ret = oflags_linux_to_bsd(ret);
			break;
		case F_SETLK:
		case F_SETLKW:
		case F_GETLK:
		case F_OFD_SETLK:
		case F_OFD_SETLKW:
		case F_OFD_GETLK: {
			struct bsd_flock* bsd_struct = original_arg;
			struct linux_flock* linux_struct = arg;
			bsd_struct->l_type = flock_type_linux_to_bsd(linux_struct->l_type);
			bsd_struct->l_whence = linux_struct->l_whence;
			bsd_struct->l_start = linux_struct->l_start;
			bsd_struct->l_len = linux_struct->l_len;
			bsd_struct->l_pid = linux_struct->l_pid;
		} break;
		case F_DUPFD:
		case F_DUPFD_CLOEXEC:
			kqueue_dup(fd, ret);
			break;
	}

	return ret;
}
