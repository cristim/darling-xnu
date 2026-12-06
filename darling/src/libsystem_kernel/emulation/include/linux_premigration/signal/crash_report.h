#ifndef _CRASH_REPORT_H
#define _CRASH_REPORT_H

#include <stdbool.h>
#include <darling/emulation/xnu_syscall/bsd/impl/signal/sigaction.h>

// Set once from the guest environment (DARLING_CRASH_REPORT=1, or DARLING_CRASH_FPWALK=1) by crash_report_enable.
extern bool crash_report_on;

// Reads the environment given to __libkernel_init; when DARLING_CRASH_REPORT=1 it turns the report on and
// caches the address of dyld's all-image-infos table (task_info is not safe to call at crash time).
void crash_report_enable(const char* envp[]);

// Exact string comparison, usable where libc is not.
bool crash_report_str_eq(const char* a, const char* b);

#define VA_MASK 0x0000ffffffffffffULL

// The mapping that holds addr, from /proc/self/maps: 1 found (lo, hi and whether it is readable and executable are set),
// 0 not mapped, -1 the map could not be read.
int crash_report_region_of(unsigned long long addr, unsigned long long* lo, unsigned long long* hi, bool* readable, bool* executable);

// The address of dyld's all-image-infos table cached at init; 0 when neither the report nor DARLING_ABORT_TRACE is on.
unsigned long long crash_report_image_infos(void);

// Prints the report to fd 2. Called from sigexc_handler when the process is about to take the default
// action for a fatal signal.
void crash_report_print(int bsd_signum, const struct linux_siginfo* info, const struct linux_ucontext* ctxt);

#endif // _CRASH_REPORT_H
