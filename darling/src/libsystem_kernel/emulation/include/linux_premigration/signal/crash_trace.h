#ifndef _CRASH_TRACE_H
#define _CRASH_TRACE_H

#include <stdbool.h>
#include <darling/emulation/xnu_syscall/bsd/impl/signal/sigaction.h>

// Diagnostics that name the code that led to a crash. Both are off unless the guest environment asks for them,
// and nothing is printed or changed when they are off.
//
//   DARLING_CRASH_FPWALK=1  the crash report (crash_report.h) gains the call chain of the faulting thread
//   DARLING_ABORT_TRACE=1   darling_abort_trace() prints the call chain of its caller
//   DARLING_CRASH_INFO=1    the crash report also prints the messages the images of the process stored for a crash reporter
//
// A chain is the saved frame-pointer chain of the thread's own stack (arm64 only). Every memory read goes
// through process_vm_readv on our own process, which fails with EFAULT instead of faulting, so a corrupt
// chain, a corrupt image table or a stack overflow ends the walk instead of crashing the handler.
// Each address is printed as the dyld-registered image, the offset in it, and the nearest symbol of that
// image's own symbol table. The output is a diagnostic for people running a program; it says who called
// whom and nothing about how a function works.
// The dyld build of this library has its own copy of these flags; only _libkernel_init sets them, so dyld's own aborts
// (a missing symbol, for one) are not traced by darling_abort_trace.
extern bool crash_fpwalk_on;
extern bool crash_info_on;
extern bool abort_trace_on;

// Reads the environment given to __libkernel_init (called by crash_report_enable).
void crash_trace_enable(const char* envp[]);

// Prints, to fd 2, the frames of the faulting thread described by ctxt: the pc, the lr and the frame-pointer chain.
void crash_trace_print_frames(const struct linux_ucontext* ctxt);

// Prints, to fd 2, one line "crash info: <image>: word <n>: "<text>"" for every word of the `__crash_info` section of every
// image that points to a message. A message is a string of 4 to 240 printable ASCII characters that ends in a NUL and lies in
// a readable mapping. In an executable mapping a message is printed only if it lies, with its NUL, inside the __TEXT,__cstring
// section of the same image (type S_CSTRING_LITERALS, no instruction attributes, inside the __TEXT segment, from the section
// table); every other executable target prints nothing. The words are opaque: the layout of
// the section is not used. The text is a lead for a person reading a failing run, never evidence of how a framework works and
// never an input to our code.
void crash_trace_print_info(void);

// True when addr lies inside a mapped segment of the image whose Mach-O header is at `header` (`path` is the address of
// the path dyld lists for it, only used to fill the image record). False when the header cannot be read or addr is
// outside every segment, so a report never names an image for an address that is merely above its header.
bool crash_trace_image_holds(unsigned long long header, unsigned long long path, unsigned long long addr);

// Prints a block "darling abort trace" with <what>[: <detail>] and the call chain of the caller, when
// DARLING_ABORT_TRACE=1. Exported for the other system libraries that raise fatal errors (abort, assert,
// stack protector, dispatch); they must reference it weakly, so that they still load next to a
// libsystem_kernel that does not have it.
__attribute__((visibility("default"), noinline))
void darling_abort_trace(const char* what, const char* detail);

#endif // _CRASH_TRACE_H
