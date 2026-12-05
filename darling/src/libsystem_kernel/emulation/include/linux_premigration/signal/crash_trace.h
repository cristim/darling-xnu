#ifndef _CRASH_TRACE_H
#define _CRASH_TRACE_H

#include <stdbool.h>
#include <darling/emulation/xnu_syscall/bsd/impl/signal/sigaction.h>

// Diagnostics that name the code that led to a crash. Both are off unless the guest environment asks for them,
// and nothing is printed or changed when they are off.
//
//   DARLING_CRASH_FPWALK=1  the crash report (crash_report.h) gains the call chain of the faulting thread
//
// A chain is the saved frame-pointer chain of the thread's own stack (arm64 only). Every memory read goes
// through process_vm_readv on our own process, which fails with EFAULT instead of faulting, so a corrupt
// chain, a corrupt image table or a stack overflow ends the walk instead of crashing the handler.
// Each address is printed as the dyld-registered image, the offset in it, and the nearest symbol of that
// image's own symbol table. The output is a diagnostic for people running a program; it says who called
// whom and nothing about how a function works.
extern bool crash_fpwalk_on;

// Reads the environment given to __libkernel_init (called by crash_report_enable).
void crash_trace_enable(const char* envp[]);

// Prints, to fd 2, the frames of the faulting thread described by ctxt: the pc, the lr and the frame-pointer chain.
void crash_trace_print_frames(const struct linux_ucontext* ctxt);

#endif // _CRASH_TRACE_H
