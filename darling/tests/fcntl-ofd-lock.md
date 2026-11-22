# fcntl F_OFD_SETLK, F_OFD_SETLKW and F_OFD_GETLK

Open file description locks (90, 91 and 92; `bsd/kern/kern_descrip.c`, xnu-7195.141.2) belong to the open file description,
not to the process: two descriptors opened separately by one process conflict, and a lock survives a `close` of a duplicate
descriptor. In a Notes run the Apple libraries' own calls of `F_OFD_GETLK` on the Notes database failed with `EINVAL` (found by logging
failing calls from inside the guest). The guest `fcntl` mapped only the classic `F_SETLK`, `F_SETLKW` and `F_GETLK`, so these answered
`EINVAL`.

They map to Linux's `F_OFD_SETLK`, `F_OFD_SETLKW` and `F_OFD_GETLK` (36 to 38 in `asm-generic/fcntl.h`, Linux 3.15 and later)
through the same `struct flock` conversion as the classic commands. xnu does not look at `l_pid` for these commands (no check in
`kern_descrip.c` or `kern_lockf.c`, xnu-7195.141.2); Linux answers `EINVAL` for a non-zero one, so the field is cleared on the way
in. `F_OFD_GETLK` reports `l_pid == -1` for the conflicting lock, as Linux does and as xnu does for an ordinary description; xnu
reports the owner's pid instead when the locking description is confined (`kern_lockf.c` lines 343 to 347 and 1114 to 1121), and the
confine mark is not recorded here (see `fcntl-confined.md`), so the guest always answers -1. The timeout variants (93 and 94) are not
mapped. 64-bit guests only: 32-bit Linux takes a `struct flock64` for these commands, so the i386 slice still answers `EINVAL`.

The test covers: two descriptions of one file in one process conflict; a non-zero `l_pid` is ignored; a description inherited
through `fork` shares the lock while a new description of the child conflicts; closing one descriptor of a description keeps its
lock, closing the last one releases it, and another description's lock is untouched.

Compile `fcntl-ofd-lock.c` as a Darwin executable with the configured Darling SDK and run it in the matching private runtime:

```sh
darling shell /Volumes/SystemRoot/absolute/path/to/fcntl-ofd-lock
```

It prints `PASS: ...` per check and `ALL PASSED`.
