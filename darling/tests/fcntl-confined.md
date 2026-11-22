# fcntl F_SETCONFINED and F_GETCONFINED

`F_SETCONFINED` (95) marks a descriptor as confined: it must be close-on-fork and not duplicated, and it can then never be passed
to another process; the mark cannot be cleared (`EPERM`). `F_GETCONFINED` (96) reports it (`bsd/kern/kern_descrip.c`,
xnu-7195.141.2). libsqlite3 logged `Failed to confine fd ... NoteStore.sqlite (22): Invalid argument` in a Notes run, which is
what the guest `fcntl` answered because it knew neither command.

Linux has no close-on-fork flag and nothing in the guest passes descriptors between processes, so there is nothing to
enforce. What is implemented: setting the mark succeeds on an open descriptor, clearing it fails with `EPERM`, an invalid
descriptor gives `EBADF`. The test opens its file with `O_CLOFORK`, which xnu requires, so it is valid on macOS as well (the guest
ignores the flag). What is a guess and not asserted by the test: the mark is not recorded (`F_GETCONFINED` answers
0) and xnu's `EBADF` (not close-on-fork) and `EAGAIN` (duplicated) are not reproduced.

Compile `fcntl-confined.c` as a Darwin executable with the configured Darling SDK and run it in the matching private runtime:

```sh
darling shell /Volumes/SystemRoot/absolute/path/to/fcntl-confined
```

It prints `PASS: ...` per check and `ALL PASSED`.
