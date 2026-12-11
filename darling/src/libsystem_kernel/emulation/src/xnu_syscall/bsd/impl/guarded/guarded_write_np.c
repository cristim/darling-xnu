#include <darling/emulation/xnu_syscall/bsd/impl/guarded/guarded_write_np.h>

#include <sys/errno.h>

#include <darling/emulation/common/base.h>
#include <darling/emulation/xnu_syscall/bsd/impl/unistd/pwrite.h>
#include <darling/emulation/xnu_syscall/bsd/impl/unistd/write.h>
#include <darling/emulation/xnu_syscall/bsd/impl/unistd/writev.h>

// Guards are not tracked (see guarded_close_np), so these are the plain writes once the guard is readable;
// XNU copies the guard in and fails with EFAULT when it cannot be read.

long sys_guarded_write_np(int fd, const uint64_t* guardid, const void* buf, unsigned long nbyte)
{
	if (!guardid)
		return -EFAULT;
	return sys_write_nocancel(fd, buf, nbyte);
}

long sys_guarded_pwrite_np(int fd, const uint64_t* guardid, const void* buf, unsigned long nbyte, long long offset)
{
	if (!guardid)
		return -EFAULT;
	return sys_pwrite_nocancel(fd, buf, nbyte, offset);
}

long sys_guarded_writev_np(int fd, const uint64_t* guardid, struct iovec* iovp, int iovcnt)
{
	if (!guardid)
		return -EFAULT;
	return sys_writev_nocancel(fd, iovp, iovcnt);
}
