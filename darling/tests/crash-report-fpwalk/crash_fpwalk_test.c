// Crashing programs for the call chains of Darling's crash diagnostics (DARLING_CRASH_FPWALK=1 and DARLING_ABORT_TRACE=1).
// Each case calls its crash through three functions of this program with known names, so the chain printed for the crash
// must contain them in order. The program prints what the chain must say, computed with dladdr() (dyld's own image
// search, independent of the reporter), then crashes.
//
//   crash_fpwalk_test <case>
//
// Lines on stdout:
//   EXPECT chain <name> <name> ...   symbols that must appear in this order (innermost first) in the frame lines
//   EXPECT sym <name> <image> <hex>  where the symbol lives: the image path and its offset from the image header
//   EXPECT end <text>                the text the "frames end:" line must contain (cases that corrupt the chain)
//   EXPECT noimage                   frame 0 must be "no image" (the pc is in no image)
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern void abort_with_payload(uint32_t reason_namespace, uint64_t reason_code, void* payload, uint32_t payload_size,
	const char* reason_string, uint64_t reason_flags) __attribute__((noreturn));
extern void __assert_rtn(const char*, const char*, int, const char*) __attribute__((noreturn));
extern void __stack_chk_fail(void) __attribute__((noreturn));

#define NOINLINE __attribute__((noinline, optnone))

static void expect_sym(const char* name, const void* fn)
{
	Dl_info info;
	if (dladdr(fn, &info) && info.dli_fname && info.dli_fbase)
		printf("EXPECT sym %s %s %llx\n", name, info.dli_fname, (unsigned long long)((uintptr_t)fn - (uintptr_t)info.dli_fbase));
	else
		printf("EXPECT sym %s dladdr-failed 0\n", name);
}

static void expect_chain(const char* chain, const void* const* fns, const char* const* names, int n)
{
	printf("EXPECT chain %s\n", chain);
	for (int i = 0; i < n; i++)
		expect_sym(names[i], fns[i]);
	fflush(stdout);
}

typedef void (*leaf_fn)(void);

// outer -> mid -> inner -> leaf, where leaf is the crash. Each case names the functions it expects in the chain.
#define CHAIN(prefix, leaf_call)                                                                                    \
	void NOINLINE prefix##_inner(void) { leaf_call; __builtin_trap(); }                                             \
	void NOINLINE prefix##_mid(void) { prefix##_inner(); __asm__ volatile("" ::: "memory"); }                       \
	void NOINLINE prefix##_outer(void) { prefix##_mid(); __asm__ volatile("" ::: "memory"); }

CHAIN(fpwalk_abort, abort())
CHAIN(fpwalk_payload, abort_with_payload(7, 42, NULL, 0, "reason from the fpwalk test", 0))
CHAIN(fpwalk_assert, __assert_rtn("fpwalk_assert_inner", "crash_fpwalk_test.c", 1, "1 == 2"))
CHAIN(fpwalk_stackchk, __stack_chk_fail())
CHAIN(fpwalk_trap, __builtin_trap())
CHAIN(fpwalk_null, *(volatile int*)8 = 1)
CHAIN(fpwalk_dispatch, dispatch_group_leave(dispatch_group_create()))

// Announce a chain: the functions of the case (innermost first), preceded by an extra library function when given.
static void run_chain(const char* extra_name, const void* extra_fn, const char* const names[3], const void* const fns[3], void (*outer)(void))
{
	char chain[400] = "";
	if (extra_name) {
		strlcat(chain, extra_name, sizeof(chain));
		strlcat(chain, " ", sizeof(chain));
	}
	for (int i = 0; i < 3; i++) {
		strlcat(chain, names[i], sizeof(chain));
		strlcat(chain, i < 2 ? " " : "", sizeof(chain));
	}
	printf("EXPECT chain %s\n", chain);
	if (extra_name)
		expect_sym(extra_name, extra_fn);
	for (int i = 0; i < 3; i++)
		expect_sym(names[i], fns[i]);
	fflush(stdout);
	outer();
}

#define RUN(prefix, extra_name, extra_fn)                                                                           \
	do {                                                                                                            \
		const char* names_[3] = { #prefix "_inner", #prefix "_mid", #prefix "_outer" };                              \
		const void* fns_[3] = { (const void*)prefix##_inner, (const void*)prefix##_mid, (const void*)prefix##_outer }; \
		run_chain(extra_name, (const void*)(extra_fn), names_, fns_, prefix##_outer);                               \
	} while (0)

// The last instruction of this function is the call to abort(): its return address is the first byte of whatever follows it,
// so a lookup of the return address itself would name that function instead of fpwalk_tail_inner.
void fpwalk_tail_inner(void);
__asm__(".text\n.globl _fpwalk_tail_inner\n.p2align 2\n_fpwalk_tail_inner:\n\tstp x29, x30, [sp, #-16]!\n\tmov x29, sp\n\tbl _abort\n");
void NOINLINE fpwalk_tail_after(void) { __builtin_trap(); }

static void* thread_body(void* arg)
{
	(void)arg;
	RUN(fpwalk_null, NULL, NULL);
	return NULL;
}

// A broken frame-pointer chain. The store below faults with a bad x29, so the walk starts on it: it must stop with a
// reason and the report must still be complete.
static void NOINLINE bad_fp(unsigned long long fp)
{
	__asm__ volatile("mov x29, %0\n\tstr wzr, [%1]" ::"r"(fp), "r"(8ULL) : "memory");
}

static void NOINLINE loop_fp(void)
{
	// a frame record on the stack that names itself as the caller's frame
	unsigned long long record[2] __attribute__((aligned(16)));
	record[0] = (unsigned long long)record;
	record[1] = (unsigned long long)(uintptr_t)loop_fp + 4;
	bad_fp((unsigned long long)record);
}

static int NOINLINE recurse(int n)
{
	volatile char pad[4096];
	pad[0] = (char)n;
	return recurse(n + 1) + pad[0];
}

int main(int argc, char** argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s abort|payload|assert|stackchk|trap|null|tail|dispatch|thread|fp0|fpodd|fpfar|fphigh|fploop|overflow|wild\n", argv[0]);
		return 2;
	}
	const char* c = argv[1];
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (!strcmp(c, "abort"))
		RUN(fpwalk_abort, "abort", abort);
	else if (!strcmp(c, "payload"))
		RUN(fpwalk_payload, NULL, NULL);
	else if (!strcmp(c, "assert"))
		RUN(fpwalk_assert, "__assert_rtn", __assert_rtn);
	else if (!strcmp(c, "stackchk"))
		RUN(fpwalk_stackchk, "__stack_chk_fail", __stack_chk_fail);
	else if (!strcmp(c, "trap"))
		RUN(fpwalk_trap, NULL, NULL);
	else if (!strcmp(c, "tail")) {
		printf("EXPECT chain abort fpwalk_tail_inner\n");
		expect_sym("abort", (const void*)abort);
		expect_sym("fpwalk_tail_inner", (const void*)fpwalk_tail_inner);
		fflush(stdout);
		fpwalk_tail_inner();
		fpwalk_tail_after();
	} else if (!strcmp(c, "dispatch"))
		RUN(fpwalk_dispatch, "dispatch_group_leave", dispatch_group_leave);
	else if (!strcmp(c, "null"))
		RUN(fpwalk_null, NULL, NULL);
	else if (!strcmp(c, "thread")) {
		pthread_t t;
		pthread_create(&t, NULL, thread_body, NULL);
		pthread_join(t, NULL);
	} else if (!strcmp(c, "fp0")) {
		printf("EXPECT end frame pointer is 0\n");
		fflush(stdout);
		bad_fp(0);
	} else if (!strcmp(c, "fpodd")) {
		printf("EXPECT end not 16-byte aligned\n");
		fflush(stdout);
		bad_fp(0x1001);
	} else if (!strcmp(c, "fpfar")) {
		printf("EXPECT end outside the stack\n");
		fflush(stdout);
		bad_fp(0x10000ULL);
	} else if (!strcmp(c, "fphigh")) {
		printf("EXPECT end outside the stack\n");
		fflush(stdout);
		bad_fp(0x7ffffffff000ULL);
	} else if (!strcmp(c, "fploop")) {
		printf("EXPECT end loop\n");
		fflush(stdout);
		loop_fp();
	} else if (!strcmp(c, "overflow")) {
		printf("EXPECT end depth limit\n");
		fflush(stdout);
		recurse(0);
	} else if (!strcmp(c, "wild")) {
		printf("EXPECT noimage\n");
		fflush(stdout);
		((void (*)(void))(uintptr_t)0x300000000000ULL)();
	} else {
		fprintf(stderr, "unknown case %s\n", c);
		return 2;
	}
	return 0;
}
