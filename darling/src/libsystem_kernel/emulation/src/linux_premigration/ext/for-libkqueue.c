#include <darling/emulation/linux_premigration/ext/for-libkqueue.h>

#include <sys/errno.h>

#include <darling/emulation/linux_premigration/linux-syscalls/linux.h>
#include <darling/emulation/conversion/duct_errno.h>
#include <darling/emulation/conversion/errno.h>
#include <darling/emulation/conversion/network/duct.h>
#include <darling/emulation/conversion/network/getsockopt.h>
#include <darling/emulation/conversion/signal/duct_signals.h>
#include <darling/emulation/linux_premigration/signal/sigexc.h>
#include <darling/emulation/xnu_syscall/bsd/helper/network/duct.h>
#include <darling/emulation/xnu_syscall/bsd/impl/network/sendto.h>

#include <darlingserver/rpc.h>

int _dserver_rpc_kqchan_mach_port_open_4libkqueue(uint32_t port_name, void* receive_buffer, uint64_t receive_buffer_size, uint64_t saved_filter_flags, int* out_socket) {
	return dserver_rpc_kqchan_mach_port_open(port_name, receive_buffer, receive_buffer_size, saved_filter_flags, out_socket);
};

int _dserver_rpc_kqchan_proc_open_4libkqueue(int32_t pid, uint32_t flags, int* out_socket) {
	return dserver_rpc_kqchan_proc_open(pid, flags, out_socket);
};

int _dup_4libkqueue(int fd) {
	int ret;

	ret = LINUX_SYSCALL1(__NR_dup, fd);
	if (ret < 0)
		ret = errno_linux_to_bsd(ret);

	return ret;
};

int _signal_watch_4libkqueue(int signum, int eventfd) {
	int linux_signum = signum_bsd_to_linux(signum);
	if (linux_signum <= 0)
		return -EINVAL;
	return sigexc_kqueue_watch(linux_signum, eventfd);
};

void _signal_unwatch_4libkqueue(int signum, int eventfd) {
	int linux_signum = signum_bsd_to_linux(signum);
	if (linux_signum > 0)
		sigexc_kqueue_unwatch(linux_signum, eventfd);
};

int _socket_write_closed_4libkqueue(int fd) {
	if (linux_socket_option(fd, LINUX_SO_TYPE) != LINUX_SOCK_STREAM)
		return 0;

	if (linux_socket_option(fd, LINUX_SO_DOMAIN) == LINUX_PF_LOCAL) {
		// A send of no bytes puts nothing in the stream, but it fails after the shutdown.
#ifdef __NR_socketcall
		return LINUX_SOCKETCALL(LINUX_SYS_SENDTO, fd, (long)"", 0, LINUX_MSG_DONTWAIT | LINUX_MSG_NOSIGNAL, 0, 0) == -LINUX_EPIPE;
#else
		return LINUX_SYSCALL(__NR_sendto, fd, "", 0, LINUX_MSG_DONTWAIT | LINUX_MSG_NOSIGNAL, NULL, 0) == -LINUX_EPIPE;
#endif
	}

	// On TCP that send would take a pending error from the program. The state is the first byte of struct tcp_info.
	unsigned char state = 0;
	int size = sizeof(state);
#ifdef __NR_socketcall
	int ret = LINUX_SOCKETCALL(LINUX_SYS_GETSOCKOPT, fd, 6 /* IPPROTO_TCP */, LINUX_TCP_INFO, (long)&state, (long)&size, 0);
#else
	int ret = LINUX_SYSCALL(__NR_getsockopt, fd, 6 /* IPPROTO_TCP */, LINUX_TCP_INFO, &state, &size);
#endif
	if (ret < 0)
		return 0;

	switch (state) {
		case 4: // FIN_WAIT1
		case 5: // FIN_WAIT2
		case 6: // TIME_WAIT
		case 9: // LAST_ACK
		case 11: // CLOSING
			return 1;
		default:
			return 0;
	}
}
