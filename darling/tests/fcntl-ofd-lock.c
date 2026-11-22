// SPDX-License-Identifier: GPL-3.0-or-later
// F_OFD_SETLK, F_OFD_SETLKW and F_OFD_GETLK: open file description locks (bsd/kern/kern_descrip.c, xnu-7195.141.2). Unlike F_SETLK
// they belong to the open file description, not to the process, so two descriptors opened separately by the SAME process conflict.
// Before the change all three returned EINVAL.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef F_OFD_SETLK
#define F_OFD_SETLK 90
#define F_OFD_SETLKW 91
#define F_OFD_GETLK 92
#endif

static int failures;
#define CHECK(cond, what) do { if (cond) printf("PASS: %s\n", what); else { printf("FAIL line %d: %s (errno %d)\n", __LINE__, what, errno); failures++; } } while (0)

static struct flock whole(short type)
{
    struct flock fl;
    memset(&fl, 0, sizeof fl);
    fl.l_type = type;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0; // to the end of the file
    fl.l_pid = 0; // must be 0 for an open file description lock
    return fl;
}

int main(void)
{
    char path[] = "/tmp/fcntl-ofd-lock-XXXXXX";
    int first = mkstemp(path);
    CHECK(first >= 0, "temporary file opened");
    CHECK(write(first, "x", 1) == 1, "one byte written");
    int second = open(path, O_RDWR);
    CHECK(second >= 0, "the same file opened a second time (a second open file description)");

    struct flock fl = whole(F_WRLCK);
    errno = 0;
    CHECK(fcntl(first, F_OFD_SETLK, &fl) == 0, "F_OFD_SETLK write lock on the first description");

    fl = whole(F_WRLCK);
    errno = 0;
    CHECK(fcntl(second, F_OFD_SETLK, &fl) == -1 && (errno == EAGAIN || errno == EACCES),
          "the second description of the same process conflicts (EAGAIN or EACCES)");

    fl = whole(F_WRLCK);
    errno = 0;
    CHECK(fcntl(second, F_OFD_GETLK, &fl) == 0 && fl.l_type == F_WRLCK, "F_OFD_GETLK reports the conflicting write lock");

    // The description that holds the lock is not blocked by it (a POSIX F_GETLK would report it, the owners differ).
    fl = whole(F_WRLCK);
    CHECK(fcntl(first, F_OFD_GETLK, &fl) == 0 && fl.l_type == F_UNLCK, "F_OFD_GETLK on the holder reports no conflict");

    fl = whole(F_UNLCK);
    CHECK(fcntl(first, F_OFD_SETLK, &fl) == 0, "unlock on the first description");
    fl = whole(F_WRLCK);
    CHECK(fcntl(second, F_OFD_SETLKW, &fl) == 0, "F_OFD_SETLKW now succeeds on the second description");

    fl = whole(F_WRLCK);
    CHECK(fcntl(first, F_OFD_GETLK, &fl) == 0 && fl.l_type == F_WRLCK, "and the first sees the second's lock");

    // l_pid is not checked by xnu (bsd/kern/kern_descrip.c and kern_lockf.c, xnu-7195.141.2: no test of it); the lock is
    // the description's. A non-zero l_pid must not make the call fail (Linux alone would answer EINVAL for it).
    fl = whole(F_UNLCK);
    CHECK(fcntl(second, F_OFD_SETLK, &fl) == 0, "release the second description's lock");
    fl = whole(F_WRLCK);
    fl.l_pid = 12345;
    CHECK(fcntl(first, F_OFD_SETLK, &fl) == 0, "a non-zero l_pid does not fail F_OFD_SETLK");
    fl = whole(F_UNLCK);
    CHECK(fcntl(first, F_OFD_SETLK, &fl) == 0, "unlock");

    // Descriptions inherited through fork are the SAME description: the child may lock through the inherited descriptor (no
    // conflict with the parent's lock on it), but a description of its own conflicts with that lock.
    fl = whole(F_WRLCK);
    CHECK(fcntl(first, F_OFD_SETLK, &fl) == 0, "parent locks the first description");
    pid_t child = fork();
    if (child == 0) {
        struct flock cfl = whole(F_WRLCK);
        int inherited = fcntl(first, F_OFD_SETLK, &cfl);
        int own = open(path, O_RDWR);
        struct flock ofl = whole(F_WRLCK);
        errno = 0;
        int conflict = own >= 0 ? fcntl(own, F_OFD_SETLK, &ofl) : 0;
        _exit(inherited == 0 && conflict == -1 && (errno == EAGAIN || errno == EACCES) ? 0 : 1);
    }
    int status = 0;
    CHECK(child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "fork: the inherited description shares the lock, a new description of the child conflicts");
    fl = whole(F_UNLCK);
    fcntl(first, F_OFD_SETLK, &fl);

    // Closing a description releases only its own lock, and only when its LAST descriptor closes.
    struct flock lo = whole(F_WRLCK); lo.l_start = 0; lo.l_len = 1;
    struct flock hi = whole(F_WRLCK); hi.l_start = 1; hi.l_len = 1;
    CHECK(fcntl(first, F_OFD_SETLK, &lo) == 0, "first description locks byte 0");
    CHECK(fcntl(second, F_OFD_SETLK, &hi) == 0, "second description locks byte 1");
    int third = open(path, O_RDWR);
    struct flock t0 = whole(F_WRLCK); t0.l_start = 0; t0.l_len = 1;
    errno = 0;
    CHECK(third >= 0 && fcntl(third, F_OFD_SETLK, &t0) == -1, "a third description cannot lock byte 0");
    int dup_of_first = dup(first);
    close(first);
    errno = 0;
    CHECK(fcntl(third, F_OFD_SETLK, &t0) == -1, "closing one descriptor of a description that is still open keeps its lock");
    close(dup_of_first);
    CHECK(fcntl(third, F_OFD_SETLK, &t0) == 0, "closing the last descriptor of the first description releases its lock");
    struct flock t1 = whole(F_WRLCK); t1.l_start = 1; t1.l_len = 1;
    errno = 0;
    CHECK(fcntl(third, F_OFD_SETLK, &t1) == -1, "and the second description's lock on byte 1 is untouched");
    close(third);
    close(second);
    unlink(path);
    printf(failures ? "FAILED\n" : "ALL PASSED\n");
    return failures ? 1 : 0;
}
