# Large aligned mach_vm_map reservations (JavaScriptCore start-up)

Build `mach-vm-map-aligned-reservation.c` for the guest and run it in Darling:

```
darling shell <guest-path>/mach-vm-map-aligned-reservation
```

JavaScriptCore reserves aligned anonymous regions of several GB with mach_vm_map() when it starts. If the call fails, WTF
hits a release assertion and the process dies with SIGTRAP (si_code TRAP_BRKPT, pc in JavaScriptCore). Every line passes on
macOS. On a Linux host in the default overcommit mode, before mmap() mappings were made MAP_NORESERVE, the in-process trap form
fails with KERN_FAILURE for any size above the host's memory and swap (the 256 GB lines). The read-write form goes to
darlingserver, so it also needs a darlingserver whose allocatePages maps with MAP_NORESERVE and which aligns by mask.
