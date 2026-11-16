# statfs reports MNT_LOCAL

Linux has no equivalent of `MNT_LOCAL` (`bsd/sys/mount.h`), so `statfs`, `fstatfs`, `getfsstat` and
`getmntinfo` never set it. SQLite (`os_unix.c`, `autoProxy`) uses proxy locking for every database on a
filesystem without `MNT_LOCAL`, and the dotlock directories of that scheme outlive a killed process.

The flag is now derived from the filesystem magic in `f_type`: network filesystems (NFS, SMB, CIFS, Coda,
AFS, Ceph, 9p, NCP, Lustre) are remote, everything else is local. FUSE is reported local, which is a guess:
Linux's own SQLite always uses POSIX locks and FUSE locks are coherent within one host.

- `statfs-mnt-local.rb`: compiles the real conversion with synthetic `f_type` values on the host; local and
  network types, sign-extended magics and the other flags. Takes an optional path to `common.c`.
- `statfs-mnt-local.c`: compile as a Darwin executable with the configured Darling SDK and libSystem and run it
  in the matching private runtime. Before the change `/`, `/tmp` and `/Users` reported no `MNT_LOCAL`.
