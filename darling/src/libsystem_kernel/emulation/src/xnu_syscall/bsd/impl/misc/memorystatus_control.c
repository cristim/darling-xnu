#include <darling/emulation/xnu_syscall/bsd/impl/misc/memorystatus_control.h>

#include <sys/errno.h>

// Darling has no jetsam priorities or limits. Fail with ENOSYS and, like necp.c, without the "Unimplemented syscall"
// report: top makes this call for every process in every sample.
// Test: darling/tests/memorystatus-control.c
long sys_memorystatus_control(uint32_t command, int32_t pid, uint32_t flags, void* buffer, size_t buffer_size)
{
	(void) command;
	(void) pid;
	(void) flags;
	(void) buffer;
	(void) buffer_size;
	return -ENOSYS;
}
