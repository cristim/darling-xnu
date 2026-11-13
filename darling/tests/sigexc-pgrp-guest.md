# sigexc must not signal the process group

`sigexc-pgrp-guest.c` is a guest test (build it like the other plain guest tests and run it inside Darling). It puts a victim and a bystander in a process group of their own, drives the victim through `sigexc_handler`'s default-action emulation, and checks that the bystander is never signalled:

- `crash`: the victim dereferences NULL. The handler resets SIGSEGV to the default and re-raises it on the faulting thread. The victim dies of SIGSEGV, the bystander keeps running.
- `tstp`: the victim receives SIGTSTP. The handler emulates the stop with a SIGSTOP of its own process. The victim stops, the bystander keeps running.

`kill(0, sig)` signals every process in the caller's group, so an emulation that re-sends with pid 0 also stops or kills the bystander and every other member of the group. The `crash` check is a regression guard for the earlier tgkill fix; the `tstp` check fails before the SIGSTOP fix. It prints `PASS` or `FAIL` and exits 0 or 1.
