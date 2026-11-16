# Guarded descriptors keep their guard

`guarded_open_np`, `guarded_kqueue_np` and `change_fdguard_np` record the guard of the descriptor they
guard. `guarded_close_np` checks it the way `fp_lookup_guarded` in `bsd/kern/kern_guarded.c` does: `EFAULT`
for an unreadable guard, `EBADF` for a descriptor that is not open, `EINVAL` for one that is not guarded,
`EPERM` for a different guard. The record is dropped when the descriptor is closed or replaced by `dup2`.

Compile `guarded-fd-guard.c` as a Darwin executable with the configured Darling SDK and libSystem and run
it in the matching private runtime:

```sh
darling shell /Volumes/SystemRoot/absolute/path/to/guarded-fd-guard
```

It prints `PASS: ...` or `FAIL line N: ...`. Before the change `guarded_close_np` with a different guard
closed the descriptor and returned 0 (first check). The host tests `change-fdguard-np.rb` and
`guarded-np-readonly-guard.rb` mock the guard table.

The guards live in a table of their own (one slot per descriptor number up to 262144, XNU's default limit),
so any number of guarded descriptors works and they cannot take a slot from the internal guards. Like
XNU's, `guarded_open_np` requires `O_CLOEXEC`, and a fork child does not have the descriptors that
`guarded_open_np` and `guarded_kqueue_np` made, nor those guarded with `GUARD_CLOSE` (XNU's O_CLOFORK).
`change_fdguard_np` fails with `EPERM` when the old guard or its flags differ from the recorded ones.

Not modelled: a plain `close`, `dup` or `write` on a descriptor whose guardflags forbid it raises a guard
exception in XNU and kills the process; here it succeeds. `change_fdguard_np` does not fail a guarded
descriptor called without its guard, or an unguarded one called with a guard (`EINVAL` in XNU).
