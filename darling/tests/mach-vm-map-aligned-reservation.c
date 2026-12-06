// mach_vm_map() reserves large, aligned, anonymous regions the way JavaScriptCore does when it starts
// (WTF OSAllocator::tryReserveUncommittedAligned): MEMORY_OBJECT_NULL, VM_FLAGS_ANYWHERE with a memory tag, an alignment mask of
// size - 1, current and maximum protection both read-write, VM_INHERIT_DEFAULT. The call must return KERN_SUCCESS with an
// aligned address in *address that can be read and written. When *address stays 0, JavaScriptCore hits a release assertion
// (SIGTRAP, pc in JavaScriptCore). Also covers maximum protection VM_PROT_ALL. Only the first and last page are touched.
#include <stdint.h>
#include <stdio.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach/vm_statistics.h>

static int failures;

static void check(const char *what, unsigned long gigabytes, vm_prot_t cur, vm_prot_t max)
{
    mach_vm_size_t size = (mach_vm_size_t)gigabytes << 30;
    mach_vm_address_t address = 0;
    kern_return_t kr = mach_vm_map(mach_task_self(), &address, size, size - 1, VM_FLAGS_ANYWHERE | VM_MAKE_TAG(VM_MEMORY_JAVASCRIPT_CORE),
                                   MEMORY_OBJECT_NULL, 0, FALSE, cur, max, VM_INHERIT_DEFAULT);
    int ok = kr == KERN_SUCCESS && address != 0 && (address & (size - 1)) == 0;
    printf("%s: mach_vm_map %s %lu GB aligned (kr=%d address=0x%llx)\n", ok ? "PASS" : "FAIL", what, gigabytes, kr,
           (unsigned long long)address);
    if (!ok) {
        failures++;
        if (kr == KERN_SUCCESS && address != 0)
            mach_vm_deallocate(mach_task_self(), address, size);
        return;
    }
    ((volatile char *)address)[0] = 1;
    ((volatile char *)address)[size - 1] = 1;
    mach_vm_deallocate(mach_task_self(), address, size);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    unsigned long sizes[] = { 1, 4 };
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        check("max=read-write", sizes[i], VM_PROT_READ | VM_PROT_WRITE, VM_PROT_READ | VM_PROT_WRITE);
        check("max=all", sizes[i], VM_PROT_READ | VM_PROT_WRITE, VM_PROT_ALL);
    }
    return failures != 0;
}
