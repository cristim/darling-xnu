// SPDX-License-Identifier: GPL-3.0-or-later
// F_RDAHEAD, F_NOCACHE and F_BARRIERFSYNC succeed on an open file and fail with EBADF on a descriptor that is not open.
// (bsd/kern/kern_descrip.c, xnu-7195.141.2: the first two set or clear an advisory per-file flag and return 0, the third is
// fsync plus a barrier to the drive.) Before the change all three returned EINVAL.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#ifndef F_BARRIERFSYNC
#define F_BARRIERFSYNC 85
#endif

static int failures;
#define CHECK(cond, what) do { if (cond) printf("PASS: %s\n", what); else { printf("FAIL line %d: %s (errno %d)\n", __LINE__, what, errno); failures++; } } while (0)

int main(void)
{
    char path[] = "/tmp/fcntl-advisory-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0, "temporary file opened");
    CHECK(write(fd, "data", 4) == 4, "four bytes written");

    CHECK(fcntl(fd, F_NOCACHE, 1) == 0, "F_NOCACHE on");
    CHECK(fcntl(fd, F_NOCACHE, 0) == 0, "F_NOCACHE off");
    CHECK(fcntl(fd, F_RDAHEAD, 1) == 0, "F_RDAHEAD on");
    CHECK(fcntl(fd, F_RDAHEAD, 0) == 0, "F_RDAHEAD off");
    CHECK(fcntl(fd, F_BARRIERFSYNC) == 0, "F_BARRIERFSYNC after a write");

    close(fd);
    errno = 0;
    CHECK(fcntl(fd, F_NOCACHE, 1) == -1 && errno == EBADF, "F_NOCACHE on a closed descriptor: EBADF");
    errno = 0;
    CHECK(fcntl(fd, F_RDAHEAD, 1) == -1 && errno == EBADF, "F_RDAHEAD on a closed descriptor: EBADF");
    errno = 0;
    CHECK(fcntl(fd, F_BARRIERFSYNC) == -1 && errno == EBADF, "F_BARRIERFSYNC on a closed descriptor: EBADF");

    unlink(path);
    printf(failures ? "FAILED\n" : "ALL PASSED\n");
    return failures ? 1 : 0;
}
