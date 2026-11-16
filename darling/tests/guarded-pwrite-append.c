// SPDX-License-Identifier: GPL-3.0-or-later
// Known gap: Linux pwrite appends on an O_APPEND descriptor, XNU ignores O_APPEND for pwrite
// (bsd/vfs/vfs_vnops.c), so guarded_pwrite_np, which writes through pwrite64, appends here. This pins what
// happens now: "abc" then a guarded pwrite of "Z" at offset 0 reads back "abcZ" (Linux) or "Zbc" (XNU).
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef uint64_t guardid_t;
extern int guarded_open_np(const char *path, const guardid_t *guard, unsigned guardflags, int flags, ...);
extern ssize_t guarded_pwrite_np(int fd, const guardid_t *guard, const void *buf, size_t nbyte, off_t offset);

int main(void) {
	const char *path = "/tmp/guarded-pwrite-append.dat";
	guardid_t g = 0x1122334455667788ULL;
	char buf[8] = { 0 };
	unlink(path);
	int fd = guarded_open_np(path, &g, 2, O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
	if (fd < 0 || write(fd, "abc", 3) != 3 || guarded_pwrite_np(fd, &g, "Z", 1, 0) != 1 ||
	    pread(fd, buf, sizeof buf - 1, 0) < 0) {
		printf("FAIL setup, errno %d\n", errno);
		return 1;
	}
	unlink(path);
	if (strcmp(buf, "abcZ") == 0) {
		puts("PASS: known gap, guarded_pwrite_np appended on an O_APPEND descriptor (XNU would give Zbc)");
		return 0;
	}
	if (strcmp(buf, "Zbc") == 0) {
		puts("PASS: guarded_pwrite_np honours the offset on an O_APPEND descriptor; drop the known gap from the notes");
		return 0;
	}
	printf("FAIL unexpected content [%s]\n", buf);
	return 1;
}
