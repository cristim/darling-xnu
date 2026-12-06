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
//   EXPECT info <text>               a message that "crash info" must print (case info)
//   EXPECT noinfo <text>             text that no "crash info" line may contain (case info)
//   EXPECT infoimage <path>          the image that holds the section of the case info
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

// A section named __crash_info in this program, filled by the case "info" with pointers to strings of every kind: only a
// message in a readable mapping, printable, NUL-terminated within 240 bytes and at least 4 long may print, and a pointer into an
// executable mapping only if it points into this image's __TEXT,__cstring (word 2 does, words 3 and 9 do not).
__attribute__((section("__DATA,__crash_info"), used)) unsigned long long fpwalk_crash_info[16];
__attribute__((section("__TEXT,__const"), used)) static const char fpwalk_text_const[] = "text const section message, never printed";

static void NOINLINE crash_info_case(void)
{
	Dl_info info;
	dladdr((const void*)crash_info_case, &info);
	printf("EXPECT infoimage %s\n", info.dli_fname);
	char* one = strdup("heap message one");
	char* two = strdup("second heap message");
	char* too_short = strdup("abc");
	char* binary = strdup("bin\x01\x02ary text");
	char* unterminated = malloc(400);
	memset(unterminated, 'A', 400);
	fpwalk_crash_info[10] = 5;
	fpwalk_crash_info[11] = (unsigned long long)(uintptr_t)one | (1ULL << 60);	// a tagged pointer
	fpwalk_crash_info[1] = (unsigned long long)(uintptr_t)one;
	fpwalk_crash_info[2] = (unsigned long long)(uintptr_t)"literal in this image cstring section";
	fpwalk_crash_info[3] = (unsigned long long)(uintptr_t)crash_info_case;
	fpwalk_crash_info[4] = (unsigned long long)(uintptr_t)unterminated;
	fpwalk_crash_info[5] = (unsigned long long)(uintptr_t)binary;
	fpwalk_crash_info[6] = (unsigned long long)(uintptr_t)two;
	fpwalk_crash_info[7] = (unsigned long long)(uintptr_t)too_short;
	fpwalk_crash_info[8] = 0xdead00001000ULL;
	fpwalk_crash_info[9] = (unsigned long long)(uintptr_t)fpwalk_text_const;
	printf("EXPECT info heap message one\nEXPECT info second heap message\nEXPECT info literal in this image cstring section\n");
	printf("EXPECT noinfo text const section\nEXPECT noinfo AAAAAAAA\nEXPECT noinfo abc\nEXPECT noinfo binary\nEXPECT noinfo ary text\n");
	fflush(stdout);
	abort();
}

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
		fprintf(stderr, "usage: %s abort|payload|assert|stackchk|trap|null|tail|info|dispatch|thread|fp0|fpodd|fpfar|fphigh|fploop|overflow|wild\n", argv[0]);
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
	else if (!strcmp(c, "info"))
		crash_info_case();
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
