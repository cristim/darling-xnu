# fcntl F_PUNCHHOLE

`F_PUNCHHOLE` (99) deallocates a range of a file, described by a `struct fpunchhole` (`bsd/sys/fcntl.h`; `fp_flags` is unused).
The range reads back as zeros and the file size is unchanged. xnu requires the file to be open for writing (`EPERM`
otherwise) and passes the structure to the file system (`bsd/kern/kern_descrip.c`, xnu-7195.141.2). The guest `fcntl` answered
`EINVAL`.

It maps to Linux `fallocate(FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE)`. 64-bit guests only: the 32-bit `fallocate` takes its
offsets in register pairs, so the i386 slice still answers `EINVAL`. A file system that cannot punch holes returns
`ENOTSUP` (the test then prints `SKIP`).

Compile `fcntl-punchhole.c` as a Darwin executable with the configured Darling SDK and run it in the matching private runtime:

```sh
darling shell /Volumes/SystemRoot/absolute/path/to/fcntl-punchhole
```

It prints `PASS: ...` per check and `ALL PASSED`.
