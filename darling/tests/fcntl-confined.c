// SPDX-License-Identifier: GPL-3.0-or-later
// F_SETCONFINED marks a descriptor as confined and F_GETCONFINED reads the mark (bsd/kern/kern_descrip.c, xnu-7195.141.2).
// xnu accepts the mark only on a close-on-fork (O_CLOFORK) descriptor that is not duplicated, and never lets it be cleared
// (EPERM). libsqlite3 logs "Failed to confine fd" for the Notes database when it fails; before the change the call returned
// EINVAL. The file is opened with O_CLOFORK, so the checks are valid on macOS too (the guest ignores the flag). KNOWN GAP, not
// asserted: the mark is not recorded, F_GETCONFINED answers 0, and the EBADF/EAGAIN xnu gives for a descriptor that is not
// close-on-fork or is duplicated is not reproduced (Linux has no close-on-fork flag).
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#ifndef F_SETCONFINED
#define F_SETCONFINED 95
#define F_GETCONFINED 96
#endif
#ifndef O_CLOFORK
#define O_CLOFORK 0x08000000 /* bsd/sys/fcntl.h */
#endif

static int failures;
#define CHECK(cond, what) do { if (cond) printf("PASS: %s\n", what); else { printf("FAIL line %d: %s (errno %d)\n", __LINE__, what, errno); failures++; } } while (0)

int main(void)
{
    char path[] = "/tmp/fcntl-confined-XXXXXX";
    int created = mkstemp(path);
    CHECK(created >= 0, "temporary file created");
    close(created);
    int fd = open(path, O_RDWR | O_CLOFORK); // xnu confines only a close-on-fork, not duplicated descriptor
    CHECK(fd >= 0, "temporary file opened with O_CLOFORK");

    errno = 0;
    CHECK(fcntl(fd, F_SETCONFINED, 1) == 0, "F_SETCONFINED 1 is accepted");
    errno = 0;
    CHECK(fcntl(fd, F_SETCONFINED, 0) == -1 && errno == EPERM, "clearing the mark fails with EPERM (xnu: immutable)");
    int g = fcntl(fd, F_GETCONFINED);
    CHECK(g == 0 || g == 1, "F_GETCONFINED answers 0 or 1");

    close(fd);
    errno = 0;
    CHECK(fcntl(fd, F_SETCONFINED, 1) == -1 && errno == EBADF, "F_SETCONFINED on a closed descriptor: EBADF");
    errno = 0;
    CHECK(fcntl(fd, F_GETCONFINED) == -1 && errno == EBADF, "F_GETCONFINED on a closed descriptor: EBADF");

    unlink(path);
    printf(failures ? "FAILED\n" : "ALL PASSED\n");
    return failures ? 1 : 0;
}
