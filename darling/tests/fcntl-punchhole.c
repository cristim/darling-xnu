// SPDX-License-Identifier: GPL-3.0-or-later
// F_PUNCHHOLE deallocates a range of a file: the range reads back as zeros and the file size is unchanged. It needs the file
// open for writing (EPERM otherwise) and fails with EBADF on a descriptor that is not open (bsd/kern/kern_descrip.c,
// xnu-7195.141.2; struct fpunchhole of bsd/sys/fcntl.h). Before the change the call returned EINVAL.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef F_PUNCHHOLE
#define F_PUNCHHOLE 99
typedef struct fpunchhole { unsigned int fp_flags; unsigned int reserved; off_t fp_offset; off_t fp_length; } fpunchhole_t;
#endif

static int failures;
#define CHECK(cond, what) do { if (cond) printf("PASS: %s\n", what); else { printf("FAIL line %d: %s (errno %d)\n", __LINE__, what, errno); failures++; } } while (0)

int main(void)
{
    char path[] = "/tmp/fcntl-punchhole-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0, "temporary file opened");
    char page[4096];
    memset(page, 'x', sizeof page);
    for (int i = 0; i < 3; i++)
        CHECK(write(fd, page, sizeof page) == (ssize_t) sizeof page, "page written");

    fpunchhole_t hole = { 0, 0, 4096, 4096 };
    errno = 0;
    int r = fcntl(fd, F_PUNCHHOLE, &hole);
    if (r == -1 && (errno == ENOTSUP || errno == EOPNOTSUPP)) {
        printf("SKIP: the file system under /tmp does not support punching holes\n");
        unlink(path);
        return 0;
    }
    CHECK(r == 0, "F_PUNCHHOLE of the middle page");

    struct stat st;
    CHECK(fstat(fd, &st) == 0 && st.st_size == 3 * 4096, "the file size is unchanged");
    char back[4096];
    CHECK(pread(fd, back, sizeof back, 4096) == (ssize_t) sizeof back, "the hole is read back");
    int zeros = 1;
    for (size_t i = 0; i < sizeof back; i++)
        if (back[i] != 0) zeros = 0;
    CHECK(zeros, "the hole reads as zeros");
    CHECK(pread(fd, back, sizeof back, 0) == (ssize_t) sizeof back && back[0] == 'x' && back[4095] == 'x', "the first page is intact");
    CHECK(pread(fd, back, sizeof back, 8192) == (ssize_t) sizeof back && back[0] == 'x' && back[4095] == 'x', "the last page is intact");
    close(fd);

    int ro = open(path, O_RDONLY);
    errno = 0;
    CHECK(ro >= 0 && fcntl(ro, F_PUNCHHOLE, &hole) == -1 && errno == EPERM, "a read-only descriptor: EPERM");
    close(ro);
    errno = 0;
    CHECK(fcntl(ro, F_PUNCHHOLE, &hole) == -1 && errno == EBADF, "a closed descriptor: EBADF");

    unlink(path);
    printf(failures ? "FAILED\n" : "ALL PASSED\n");
    return failures ? 1 : 0;
}
