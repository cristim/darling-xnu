# fcntl F_SETLKWTIMEOUT and F_OFD_SETLKWTIMEOUT

`F_SETLKWTIMEOUT` (10) and `F_OFD_SETLKWTIMEOUT` (93) are `F_SETLKW` and `F_OFD_SETLKW` that stop waiting after a timeout and then
fail with `ETIMEDOUT` (`bsd/kern/kern_lockf.c`, `lf_setlock`: `EWOULDBLOCK` becomes `ETIMEDOUT`, xnu-7195.141.2). The argument is a
`struct flocktimeout` (`bsd/sys/fcntl.h`): the lock request and a relative `timespec`. The guest `fcntl` answered `EINVAL`: in a Notes run
the Apple libraries called command 93 191121 times in a tight loop (seen in the failing-call log), a real CPU burn that this removes.

Linux has no timed lock (a real blocking wait with a timeout would need a helper thread or a timer around `F_(OFD_)SETLKW`), so the
guest approximates: it tries the non-blocking lock until it succeeds or the time is up (`CLOCK_MONOTONIC` deadline), sleeping 1 ms
and doubling up to 20 ms between tries. Limits: a release is noticed up to 20 ms late, and there is no queueing (a waiter can lose
to a newcomer; xnu serves waiters in order). The sleep is interruptible: a signal ends the wait with `EINTR`, even for a handler
installed with `SA_RESTART` (xnu restarts the call then); a signal arriving between the try and the sleep is handled but does not end
the wait; xnu's deadlock detection (`EDEADLK`) is not reproduced; a `pthread_cancel` during the wait is only acted on at the next call.
64-bit guests only (the 32-bit Linux lock structure differs).

What the xnu source settles: a timeout of `{0, 0}` has no deadline (`msleep` sets one only when `tv_sec` or `tv_nsec` is non-zero,
`bsd/kern/kern_synch.c`). Deliberate deviations: a timeout too large for a 64-bit nanosecond count has no deadline here (xnu wraps the
unsigned product); and xnu does not validate the
`timespec` (it computes `tv_sec * 1e9 + tv_nsec` unsigned, so a negative value becomes a huge timeout); the guest answers `EINVAL` for a
negative field or a `tv_nsec` of 1e9 or more, so garbage does not wait forever. The test marks those three checks as guest-only.

Compile `fcntl-lock-timeout.c` as a Darwin executable with the configured Darling SDK and run it in the matching private runtime:

```sh
darling shell /Volumes/SystemRoot/absolute/path/to/fcntl-lock-timeout
```

It prints `PASS: ...` per check and `ALL PASSED`. The timing checks are generous (a 150 ms timeout must take between 120 ms and 2 s).
