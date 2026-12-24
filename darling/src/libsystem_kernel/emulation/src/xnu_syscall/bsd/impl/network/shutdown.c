#include <darling/emulation/xnu_syscall/bsd/impl/network/shutdown.h>

#include <stddef.h>
#include <sys/socket.h>

#include <darling/emulation/common/base.h>
#include <darling/emulation/conversion/errno.h>
#include <darling/emulation/conversion/ioctl/termios.h>
#include <darling/emulation/conversion/network/duct.h>
#include <darling/emulation/linux_premigration/linux-syscalls/linux.h>
#include <darling/emulation/xnu_syscall/bsd/impl/network/recvfrom.h>
#include <darling/emulation/xnu_syscall/bsd/impl/network/socket.h>
#include <darling/emulation/xnu_syscall/bsd/helper/network/duct.h>

// Darwin drops what is queued when a stream's read side is shut down; Linux still returns it.
// Only the bytes queued now: a TCP peer may keep sending.
static void discard_queued_data(int fd)
{
	char buffer[4096];
	int queued = 0;

	if (!socket_is_stream(fd) || LINUX_SYSCALL(__NR_ioctl, fd, LINUX_FIONREAD, &queued) < 0)
		return;

	while (queued > 0) {
		unsigned long size = queued < (int) sizeof(buffer) ? queued : sizeof(buffer);
#ifdef __NR_socketcall
		int count = LINUX_SOCKETCALL(LINUX_SYS_RECVFROM, fd, buffer, size, LINUX_MSG_DONTWAIT, NULL, NULL);
#else
		int count = LINUX_SYSCALL(__NR_recvfrom, fd, buffer, size, LINUX_MSG_DONTWAIT, NULL, NULL);
#endif
		if (count <= 0)
			return;
		queued -= count;
	}
}

long sys_shutdown(int fd, int how)
{
	int ret;

#ifdef __NR_socketcall
	ret = LINUX_SOCKETCALL(LINUX_SYS_SHUTDOWN, fd, how);
#else
	ret = LINUX_SYSCALL(__NR_shutdown, fd, how);
#endif

	if (ret < 0)
		ret = errno_linux_to_bsd(ret);
	else if (how == SHUT_RD || how == SHUT_RDWR)
		discard_queued_data(fd);

	return ret;
}
