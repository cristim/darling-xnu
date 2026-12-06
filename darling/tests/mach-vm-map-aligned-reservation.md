# Large aligned mach_vm_map reservations (JavaScriptCore start-up)

Build `mach-vm-map-aligned-reservation.c` for the guest and run it in Darling:

```
darling shell <guest-path>/mach-vm-map-aligned-reservation
```

JavaScriptCore reserves aligned anonymous regions of several GB with mach_vm_map() when it starts, passing a maximum protection
that is not VM_PROT_ALL. libsyscall used to send such a call to darlingserver, and a darlingserver whose mach_vm_map is a stub
returned KERN_SUCCESS without setting `*address`. JavaScriptCore then used a null region, hit a release assertion and the process
died with SIGTRAP (si_code TRAP_BRKPT, pc in JavaScriptCore). Every line passes on macOS. Before the fix the `max=read-write`
lines fail with `kr=0 address=0x0`.
