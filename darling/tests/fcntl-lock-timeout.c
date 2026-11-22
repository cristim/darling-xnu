// SPDX-License-Identifier: GPL-3.0-or-later
// F_SETLKWTIMEOUT and F_OFD_SETLKWTIMEOUT: F_SETLKW and F_OFD_SETLKW that give up after a timeout and then fail with ETIMEDOUT
// (bsd/kern/kern_lockf.c lf_setlock, xnu-7195.141.2; the request is a struct flocktimeout of bsd/sys/fcntl.h). Before the change both
// returned EINVAL; in a Notes run the call was repeated 191121 times in a tight loop. A timeout of {0, 0} has no deadline in xnu
// (msleep sets one only for a non-zero timespec). The checks marked "guest" are deliberate deviations: xnu does not validate the
// timespec, the guest answers EINVAL for a negative field or a tv_nsec >= 1e9.
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef F_SETLKWTIMEOUT // the SDK header defines it together with struct flocktimeout
#define F_SETLKWTIMEOUT 10
struct flocktimeout { struct flock fl; struct timespec timeout; };
#endif
#ifndef F_OFD_SETLK
#define F_OFD_SETLK 90
#define F_OFD_SETLKW 91
#define F_OFD_GETLK 92
#endif
#ifndef F_OFD_SETLKWTIMEOUT
#define F_OFD_SETLKWTIMEOUT 93
#endif

static int failures;
#define CHECK(cond, what) do { if (cond) printf("PASS: %s\n", what); else { printf("FAIL line %d: %s (errno %d)\n", __LINE__, what, errno); failures++; } } while (0)

static void on_alarm(int sig) { (void) sig; }

static double now_ms(void) { struct timeval tv; gettimeofday(&tv, NULL); return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0; }

// Forks a child that unlocks the OFD lock of `fd` (the same open file description, inherited) after `ms` and exits.
static pid_t release_later(int fd, int ms)
{
    pid_t child = fork();
    if (child == 0) {
        usleep(ms * 1000);
        struct flock un;
        memset(&un, 0, sizeof un);
        un.l_type = F_UNLCK; un.l_whence = SEEK_SET;
        _exit(fcntl(fd, F_OFD_SETLK, &un) == 0 ? 0 : 1);
    }
    return child;
}

static struct flocktimeout request(short type, long long ms)
{
    struct flocktimeout r;
    memset(&r, 0, sizeof r);
    r.fl.l_type = type;
    r.fl.l_whence = SEEK_SET;
    r.timeout.tv_sec = ms / 1000;
    r.timeout.tv_nsec = (ms % 1000) * 1000000L;
    return r;
}

int main(void)
{
    char path[] = "/tmp/fcntl-lock-timeout-XXXXXX";
    int first = mkstemp(path);
    CHECK(first >= 0 && write(first, "x", 1) == 1, "temporary file created");
    int second = open(path, O_RDWR);
    CHECK(second >= 0, "a second open file description of it");

    // OFD: two descriptions of one process conflict, and the timed request fails with ETIMEDOUT after about the timeout.
    struct flock lock;
    memset(&lock, 0, sizeof lock);
    lock.l_type = F_WRLCK; lock.l_whence = SEEK_SET;
    CHECK(fcntl(first, F_OFD_SETLK, &lock) == 0, "F_OFD_SETLK write lock on the first description");
    struct flocktimeout r = request(F_WRLCK, 150);
    double t0 = now_ms();
    errno = 0;
    int rc = fcntl(second, F_OFD_SETLKWTIMEOUT, &r);
    double took = now_ms() - t0;
    CHECK(rc == -1 && errno == ETIMEDOUT, "F_OFD_SETLKWTIMEOUT on a conflict fails with ETIMEDOUT");
    CHECK(took >= 120 && took < 2000, "and only after about the timeout (150 ms)");

    // Released during the wait: a child holding the same description unlocks after 100 ms; the wait ends well before the timeout.
    pid_t child = release_later(first, 100);
    r = request(F_WRLCK, 5000);
    t0 = now_ms();
    errno = 0;
    CHECK(fcntl(second, F_OFD_SETLKWTIMEOUT, &r) == 0, "F_OFD_SETLKWTIMEOUT succeeds when the lock is released during the wait");
    took = now_ms() - t0;
    CHECK(took < 3000, "and returns long before the 5 s timeout");
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0, "the child released its lock");
    lock.l_type = F_UNLCK;
    fcntl(second, F_OFD_SETLK, &lock);

    // Classic: another PROCESS holds a POSIX write lock; the timed request fails with ETIMEDOUT, then succeeds once it is gone.
    int ready[2];
    CHECK(pipe(ready) == 0, "pipe");
    child = fork();
    if (child == 0) {
        int fd = open(path, O_RDWR);
        struct flock w;
        memset(&w, 0, sizeof w);
        w.l_type = F_WRLCK; w.l_whence = SEEK_SET;
        int locked = fd >= 0 && fcntl(fd, F_SETLK, &w) == 0;
        write(ready[1], locked ? "1" : "0", 1);
        usleep(600000);
        _exit(0);
    }
    char c = 0;
    CHECK(read(ready[0], &c, 1) == 1 && c == '1', "the child holds a POSIX write lock");
    r = request(F_WRLCK, 150);
    errno = 0;
    CHECK(fcntl(first, F_SETLKWTIMEOUT, &r) == -1 && errno == ETIMEDOUT, "F_SETLKWTIMEOUT on a conflict fails with ETIMEDOUT");
    r = request(F_WRLCK, 5000);
    CHECK(fcntl(first, F_SETLKWTIMEOUT, &r) == 0, "F_SETLKWTIMEOUT succeeds once the other process has exited");
    CHECK(waitpid(child, &status, 0) == child, "child reaped");
    // The parent now holds a POSIX write lock through `first`; a POSIX and an OFD lock conflict (different owners), so release it.
    lock.l_type = F_UNLCK;
    CHECK(fcntl(first, F_SETLK, &lock) == 0, "release the POSIX lock");

    // Invalid timeouts are rejected (guest deviation: xnu does not validate the timespec).
    r = request(F_WRLCK, 100);
    r.timeout.tv_nsec = 2000000000L;
    errno = 0;
    CHECK(fcntl(second, F_OFD_SETLKWTIMEOUT, &r) == -1 && errno == EINVAL, "guest: tv_nsec out of range: EINVAL");
    r = request(F_WRLCK, 100);
    r.timeout.tv_nsec = -1;
    errno = 0;
    CHECK(fcntl(second, F_OFD_SETLKWTIMEOUT, &r) == -1 && errno == EINVAL, "guest: negative tv_nsec: EINVAL");
    r = request(F_WRLCK, 100);
    r.timeout.tv_sec = -1;
    errno = 0;
    CHECK(fcntl(second, F_OFD_SETLKWTIMEOUT, &r) == -1 && errno == EINVAL, "guest: negative tv_sec: EINVAL");

    // A timeout of {0, 0} has no deadline in xnu, and in the guest neither has one too large for 64-bit nanoseconds (xnu wraps that
    // product): on a HELD lock they wait for the release (here after 100 ms) instead of failing at once with ETIMEDOUT.
    lock.l_type = F_WRLCK;
    CHECK(fcntl(first, F_OFD_SETLK, &lock) == 0, "hold the OFD lock on the first description");
    pid_t releaser = release_later(first, 100);
    CHECK(releaser > 0, "fork"); // without it the wait below would never end
    r = request(F_WRLCK, 0);
    t0 = now_ms();
    errno = 0;
    CHECK(fcntl(second, F_OFD_SETLKWTIMEOUT, &r) == 0 && now_ms() - t0 >= 60 && now_ms() - t0 < 3000, "{0, 0} has no deadline: it waits for the release");
    CHECK(waitpid(releaser, &status, 0) == releaser, "releaser reaped");
    lock.l_type = F_UNLCK;
    fcntl(second, F_OFD_SETLK, &lock);
    lock.l_type = F_WRLCK;
    CHECK(fcntl(first, F_OFD_SETLK, &lock) == 0, "hold the OFD lock again");
    releaser = release_later(first, 100);
    CHECK(releaser > 0, "fork");
    r = request(F_WRLCK, 0);
    r.timeout.tv_sec = LONG_MAX;
    t0 = now_ms();
    errno = 0;
    CHECK(fcntl(second, F_OFD_SETLKWTIMEOUT, &r) == 0 && now_ms() - t0 >= 60 && now_ms() - t0 < 3000, "guest: a huge tv_sec waits for the release (saturates)");
    CHECK(waitpid(releaser, &status, 0) == releaser, "releaser reaped");
    lock.l_type = F_UNLCK;
    fcntl(second, F_OFD_SETLK, &lock);

    // A signal ends the wait with EINTR, like F_SETLKW (no SA_RESTART).
    lock.l_type = F_WRLCK;
    CHECK(fcntl(first, F_OFD_SETLK, &lock) == 0, "lock again on the first description");
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_alarm;
    sigaction(SIGALRM, &sa, NULL);
    struct itimerval timer;
    memset(&timer, 0, sizeof timer);
    timer.it_value.tv_usec = 100000;
    setitimer(ITIMER_REAL, &timer, NULL);
    r = request(F_WRLCK, 5000);
    t0 = now_ms();
    errno = 0;
    rc = fcntl(second, F_OFD_SETLKWTIMEOUT, &r);
    CHECK(rc == -1 && errno == EINTR && now_ms() - t0 < 3000, "a signal during the wait: EINTR, long before the 5 s timeout");

    close(first);
    close(second);
    unlink(path);
    printf(failures ? "FAILED\n" : "ALL PASSED\n");
    return failures ? 1 : 0;
}
