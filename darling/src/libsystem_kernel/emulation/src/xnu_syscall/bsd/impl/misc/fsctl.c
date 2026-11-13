#include <darling/emulation/xnu_syscall/bsd/impl/misc/fsctl.h>

#include <sys/errno.h>
#include <stddef.h>

#include <darling/emulation/common/base.h>
#include <darling/emulation/xnu_syscall/bsd/impl/fcntl/fcntl.h>
#include <darling/emulation/xnu_syscall/bsd/impl/unistd/access.h>

// After xnu bsd/vfs/vfs_syscalls.c fsctl()/ffsctl() and fsctl_internal(). Every command that is not handled by the
// VFS layer itself is passed to the file system (VNOP_IOCTL), and no file system a Darling guest sees implements one
// (the volumes are Linux file systems), so those fail with ENOTTY, the error xnu gives a file system without the
// command. The commands xnu answers in the VFS layer (FSIOC_SYNC_VOLUME and the like) are not implemented.

#define F_GETFD_COMMAND 1
// _IOWR('A', 21, uint32_t) of bsd/sys/fsctl.h
#define FSIOC_FD_ONLY_OPEN_ONCE 0xC0044115UL

static long dispatch(unsigned long cmd)
{
	return -ENOTTY;
}

long sys_fsctl(const char* path, unsigned long cmd, void* data, unsigned int options)
{
	// by definition the file is not open through fsctl(), so "am I the only opener" is refused
	if (cmd == FSIOC_FD_ONLY_OPEN_ONCE)
		return -EINVAL;
	if (path == NULL)
		return -EFAULT;
	long error = sys_access(path, 0);
	if (error < 0)
		return error;
	return dispatch(cmd);
}

long sys_ffsctl(int fd, unsigned long cmd, void* data, unsigned int options)
{
	long error = sys_fcntl(fd, F_GETFD_COMMAND, 0);
	if (error < 0)
		return error;
	return dispatch(cmd);
}
