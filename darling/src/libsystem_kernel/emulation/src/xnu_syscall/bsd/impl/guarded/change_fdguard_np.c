#include <darling/emulation/xnu_syscall/bsd/impl/guarded/change_fdguard_np.h>

#include <stddef.h>

#include <sys/errno.h>
#include <sys/fcntl.h>

#include <darling/emulation/common/guarded/table.h>
#include <darling/emulation/xnu_syscall/bsd/impl/fcntl/fcntl.h>

// bsd/sys/guarded.h only exposes these to PRIVATE builds; values and masks
// as in it and bsd/kern/kern_guarded.c
#define GUARD_CLOSE (1u << 0)
#define GUARD_DUP (1u << 1)
#define GUARD_SOCKET_IPC (1u << 2)
#define GUARD_FILEPORT (1u << 3)
#define GUARD_WRITE (1u << 4)
#define GUARD_REQUIRED GUARD_DUP
#define GUARD_ALL (GUARD_REQUIRED | GUARD_CLOSE | GUARD_SOCKET_IPC | GUARD_FILEPORT | GUARD_WRITE)

// The old guard is never compared with the guard the descriptor has (see
// guard_table_user_check), so the EPERM of XNU for a mismatched guard is not
// produced. XNU also fails every call whose old guard value is zero: EPERM
// when the fd is guarded, EINVAL when it is not. A zero old guard returns EINVAL
// and the guarded EPERM is not reproduced. The EINVAL checks that need no guard
// state run after the F_GETFD that validates the fd, as XNU validates the fd
// first, and before *fdflagsp is written (XNU writes it before the guard checks;
// this does not). The mode is read from which guards were passed, as in the
// examples in bsd/kern/kern_guarded.c: a new guard on an unguarded fd, or no new
// guard to remove one. The fd flag side effects are modelled, and the new guard
// is recorded (or the old one forgotten) for guarded_close_np and the guarded
// writes.
long sys_change_fdguard_np(int fd, const uint64_t* guard, unsigned int guardflags,
	const uint64_t* nguard, unsigned int nguardflags, int* fdflagsp)
{
	// the flags the caller wants restored when the guard is removed
	int new_flags = fdflagsp ? *fdflagsp : 0;
	// both calls use the nocancel variant so no cancellation point lies between them
	long old = sys_fcntl_nocancel(fd, F_GETFD, 0);

	if (old < 0)
		return old;

	// a guard and its flags go together, and the fd must be changed in some way
	if ((guard == NULL) != (guardflags == 0))
		return -EINVAL;
	if (guard == NULL && nguard == NULL)
		return -EINVAL;
	if (guard != NULL && *guard == 0)
		return -EINVAL;

	if (nguard != NULL) {
		if (*nguard == 0)
			return -EINVAL;
		if ((nguardflags & GUARD_REQUIRED) != GUARD_REQUIRED || (nguardflags & ~GUARD_ALL) != 0)
			return -EINVAL;
	} else if (nguardflags != 0) {
		return -EINVAL;
	}

	if (fdflagsp)
		*fdflagsp = (old & FD_CLOEXEC) ? FD_CLOEXEC : 0;

	// guarding forces close-on-exec on; unguarding restores the saved state
	int cloexec = nguard ? FD_CLOEXEC : (new_flags & FD_CLOEXEC);
	long rv = sys_fcntl_nocancel(fd, F_SETFD, cloexec);
	if (rv < 0)
		return rv;

	if (nguard == NULL) {
		guard_table_user_clear(fd);
		return 0;
	}
	// GUARD_CLOSE descriptors are also closed in a fork child (UF_FORKCLOSE)
	return guard_table_user_set(fd, *nguard, nguardflags | ((nguardflags & GUARD_CLOSE) ? DARLING_GUARD_CLOFORK : 0));
}
