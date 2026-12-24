#include <darling/emulation/xnu_syscall/bsd/impl/network/shutdown.h>

#include <limits.h>
#include <stddef.h>
#include <sys/socket.h>

#include <darling/emulation/common/base.h>
#include <darling/emulation/conversion/errno.h>
#include <darling/emulation/conversion/network/duct.h>
#include <darling/emulation/conversion/network/getsockopt.h>
#include <darling/emulation/linux_premigration/linux-syscalls/linux.h>
#include <darling/emulation/xnu_syscall/bsd/impl/network/recvfrom.h>
#include <darling/emulation/xnu_syscall/bsd/impl/network/socket.h>
#include <darling/emulation/xnu_syscall/bsd/helper/network/duct.h>

// Darwin drops what is queued when a stream's read side is shut down; Linux still returns it.
// A local peer cannot send anymore. A TCP peer can, so there it is at most a full receive buffer.
static void discard_queued_data(int fd)
{
	char buffer[4096];
	int left, count;

	if (linux_socket_option(fd, LINUX_SO_TYPE) != LINUX_SOCK_STREAM)
		return;

	left = linux_socket_option(fd, LINUX_SO_DOMAIN) == LINUX_PF_LOCAL ? INT_MAX : linux_socket_option(fd, LINUX_SO_RCVBUF);
	for (; left > 0; left -= count) {
#ifdef __NR_socketcall
		count = LINUX_SOCKETCALL(LINUX_SYS_RECVFROM, fd, (long)buffer, sizeof(buffer), LINUX_MSG_DONTWAIT, 0, 0);
#else
		count = LINUX_SYSCALL(__NR_recvfrom, fd, buffer, sizeof(buffer), LINUX_MSG_DONTWAIT, NULL, NULL);
#endif
		if (count <= 0)
			return;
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
