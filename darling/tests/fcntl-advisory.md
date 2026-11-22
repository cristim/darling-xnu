# fcntl F_RDAHEAD, F_NOCACHE and F_BARRIERFSYNC

`F_RDAHEAD` (45) and `F_NOCACHE` (48) set or clear an advisory flag on an open file and return 0;
`F_BARRIERFSYNC` (85) is fsync plus a barrier to the drive (`bsd/kern/kern_descrip.c`, xnu-7195.141.2). The guest
`fcntl` maps only a fixed list of commands to Linux and answered `EINVAL` for the rest. Calls of this kind on the Notes
database are the reason this was looked at; a plain probe showed `EINVAL` for all three.

The first two only check that the descriptor is open: Linux keeps the page cache and read-ahead on for every file, and
`posix_fadvise` has no hint that matches these flags closely enough to be worth mapping.
`F_BARRIERFSYNC` calls `fsync`, which is at least as strong. Open point: xnu answers `EBADF` for a descriptor that is
not a file (a socket, a pipe); here it is accepted.

Compile `fcntl-advisory.c` as a Darwin executable with the configured Darling SDK and run it in the matching private runtime:

```sh
darling shell /Volumes/SystemRoot/absolute/path/to/fcntl-advisory
```

It prints `PASS: ...` per check and `ALL PASSED`. Before the change `F_NOCACHE` prints `FAIL ... errno 22`.
