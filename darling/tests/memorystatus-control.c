// memorystatus_control (syscall 440) is not provided. It must fail with ENOSYS, as the xnu syscall table lists it for a
// kernel built without the facility, and must not print an "Unimplemented syscall" report, which libsystem_kernel writes
// to descriptor 1. A number beyond the BSD table keeps being reported, which shows that the watch works.
// (macOS itself provides the call: this test pins Darling's answer.)
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define GET_PRIORITY_LIST 1
#define UNKNOWN_BSD_NUMBER 4000

extern int syscall(int number, ...);
extern int memorystatus_control(uint32_t command, int32_t pid, uint32_t flags, void* buffer, size_t buffer_size);

static char buffer[64];

static int call_syscall(void) { return syscall(440, GET_PRIORITY_LIST, getpid(), 0, buffer, sizeof(buffer)); }
static int call_wrapper(void) { return memorystatus_control(GET_PRIORITY_LIST, getpid(), 0, buffer, sizeof(buffer)); }
static int call_unknown(void) { return syscall(UNKNOWN_BSD_NUMBER, 0); }

static void expect(int condition, const char* what)
{
	if (!condition) {
		printf("FAIL: %s\n", what);
		exit(1);
	}
}

// Checks that call() fails with ENOSYS; returns the number of bytes it wrote to descriptor 1.
static long report_bytes(int (*call)(void))
{
	char path[] = "/tmp/memorystatus-control-XXXXXX";
	int scratch = mkstemp(path);
	fflush(stdout);
	int saved = dup(1);
	expect(scratch >= 0 && saved >= 0 && dup2(scratch, 1) == 1, "redirect stdout");
	int result = call();
	int error = errno;
	expect(dup2(saved, 1) == 1, "restore stdout");
	close(saved);
	long bytes = lseek(scratch, 0, SEEK_END);
	close(scratch);
	unlink(path);
	expect(result == -1 && error == ENOSYS, "the call fails with ENOSYS");
	return bytes;
}

int main(void)
{
	expect(report_bytes(call_syscall) == 0, "syscall(440) reports nothing");
	expect(report_bytes(call_wrapper) == 0, "memorystatus_control() reports nothing");
	expect(report_bytes(call_unknown) > 0, "an unknown BSD number is still reported");
	printf("PASS: memorystatus_control fails with ENOSYS silently\n");
	return 0;
}
