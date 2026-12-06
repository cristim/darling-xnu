#include <darling/emulation/linux_premigration/signal/crash_trace.h>
#include <darling/emulation/linux_premigration/signal/crash_report.h>

#include <stddef.h>
#include <mach-o/dyld_images.h>
#include <mach-o/loader.h>
#include <mach-o/nlist.h>

#include <darling/emulation/common/base.h>
#include <darling/emulation/common/simple.h>
#include <darling/emulation/linux_premigration/linux-syscalls/linux.h>

// Call chains for crash diagnostics. See crash_trace.h for what is printed and why it is safe to run in a crashed
// process. Nothing here uses the heap, a lock, stdio or dyld: it runs in a signal handler, possibly with the
// process's own locks held.

bool crash_fpwalk_on = false;
bool abort_trace_on = false;

#define MAX_CHAIN 64
#define MAX_SEGMENTS 16
#define MAX_IMAGES 16384
#define MAX_SYMBOLS 4000000ULL
#define MAX_LOAD_COMMANDS 1024
#define MAX_LOAD_COMMAND_BYTES (1 << 20)
#define PATH_SHOWN 200
#define NAME_SHOWN 128

// Names the guest asked for, tested by the same exact-match rule as DARLING_CRASH_REPORT=1.
void crash_trace_enable(const char* envp[])
{
	for (int i = 0; envp && envp[i]; i++) {
		if (crash_report_str_eq(envp[i], "DARLING_CRASH_FPWALK=1"))
			crash_fpwalk_on = true;
		else if (crash_report_str_eq(envp[i], "DARLING_ABORT_TRACE=1"))
			abort_trace_on = true;
	}
}

#if defined(__aarch64__)

struct io_vec {
	void* base;
	unsigned long len;
};

// Reads n bytes at addr of this process into buf. process_vm_readv on our own thread id (the leader of the process may
// have exited, a live thread never has) reports EFAULT for an unmapped
// or unreadable range instead of raising SIGSEGV, so an address taken from a corrupt structure is safe to try.
static bool safe_read(unsigned long long addr, void* buf, unsigned long n)
{
	if (n == 0)
		return true;
	struct io_vec local = { buf, n };
	struct io_vec remote = { (void*)(unsigned long)addr, n };
	long r = LINUX_SYSCALL(__NR_process_vm_readv, LINUX_SYSCALL(__NR_gettid), &local, 1, &remote, 1, 0);
	return r == (long)n;
}

struct segment_range {
	unsigned long long vmaddr, vmsize;
};

struct image {
	unsigned long long header;
	unsigned long long slide;
	char path[PATH_SHOWN];
	struct segment_range segments[MAX_SEGMENTS];
	int segment_count;
	bool has_text;
	bool has_linkedit;
	bool has_symtab;
	unsigned long long linkedit_vmaddr, linkedit_fileoff;
	struct symtab_command symtab;
};

// The address of the greatest image header at or below addr, and the address of that image's path, from the
// public dyld_all_image_infos table.
static bool image_header_below(unsigned long long addr, unsigned long long* header, unsigned long long* path)
{
	unsigned long long all_image_infos = crash_report_image_infos();
	if (all_image_infos == 0)
		return false;

	unsigned long long raw[(offsetof(struct dyld_all_image_infos, infoArray) + sizeof(void*) + 7) / 8];
	if (!safe_read(all_image_infos, raw, offsetof(struct dyld_all_image_infos, infoArray) + sizeof(void*)))
		return false;
	const struct dyld_all_image_infos* infos = (const struct dyld_all_image_infos*)raw;
	unsigned long long count = infos->infoArrayCount;
	unsigned long long array = (unsigned long long)infos->infoArray;
	if (array == 0 || count == 0 || count > MAX_IMAGES)
		return false;

	struct dyld_image_info chunk[32];
	unsigned long long best = 0;
	unsigned long long best_path = 0;
	for (unsigned long long i = 0; i < count;) {
		unsigned long n = count - i < 32 ? (unsigned long)(count - i) : 32;
		if (!safe_read(array + i * sizeof(struct dyld_image_info), chunk, n * sizeof(struct dyld_image_info)))
			return false;
		for (unsigned long j = 0; j < n; j++) {
			unsigned long long h = (unsigned long long)chunk[j].imageLoadAddress;
			if (h <= addr && h > best) {
				best = h;
				best_path = (unsigned long long)chunk[j].imageFilePath;
			}
		}
		i += n;
	}
	if (best == 0)
		return false;
	*header = best;
	*path = best_path;
	return true;
}

static void read_text(unsigned long long addr, char* out, int max)
{
	int len = 0;
	out[0] = '\0';
	while (len < max - 1) {
		// 16 bytes at a time, then byte by byte near the end of a mapping
		char piece[16];
		int want = max - 1 - len < 16 ? max - 1 - len : 16;
		int got = want;
		while (got > 0 && !safe_read(addr + (unsigned long long)len, piece, (unsigned long)got))
			got = got > 1 ? 1 : 0;
		if (got == 0)
			break;
		for (int i = 0; i < got; i++) {
			if (piece[i] == '\0') {
				out[len] = '\0';
				return;
			}
			out[len++] = piece[i];
		}
	}
	out[len] = '\0';
}

// Reads the Mach-O header and load commands of the image whose header is at header_addr.
static bool load_image(unsigned long long header_addr, unsigned long long path_addr, struct image* im)
{
	struct mach_header_64 mh;
	if (!safe_read(header_addr, &mh, sizeof(mh)) || mh.magic != MH_MAGIC_64)
		return false;
	if (mh.ncmds > MAX_LOAD_COMMANDS || mh.sizeofcmds > MAX_LOAD_COMMAND_BYTES)
		return false;

	im->header = header_addr;
	im->segment_count = 0;
	im->has_text = im->has_linkedit = im->has_symtab = false;
	im->slide = 0;
	read_text(path_addr, im->path, sizeof(im->path));

	unsigned long long text_vmaddr = 0;
	unsigned int off = 0;
	for (unsigned int i = 0; i < mh.ncmds; i++) {
		struct load_command lc;
		if (off + sizeof(lc) > mh.sizeofcmds || !safe_read(header_addr + sizeof(mh) + off, &lc, sizeof(lc)))
			return false;
		if (lc.cmdsize < sizeof(lc) || (lc.cmdsize & 7) || lc.cmdsize > mh.sizeofcmds - off)
			return false;

		unsigned long long at = header_addr + sizeof(mh) + off;
		if (lc.cmd == LC_SEGMENT_64 && lc.cmdsize >= sizeof(struct segment_command_64)) {
			struct segment_command_64 seg;
			if (!safe_read(at, &seg, sizeof(seg)))
				return false;
			if (crash_report_str_eq(seg.segname, "__TEXT")) {
				text_vmaddr = seg.vmaddr;
				im->has_text = true;
			} else if (crash_report_str_eq(seg.segname, "__LINKEDIT")) {
				im->linkedit_vmaddr = seg.vmaddr;
				im->linkedit_fileoff = seg.fileoff;
				im->has_linkedit = true;
			}
			// the zero page spans the low 4 GiB of the unslid address space and holds no code
			if (!crash_report_str_eq(seg.segname, "__PAGEZERO") && seg.vmsize != 0 && im->segment_count < MAX_SEGMENTS) {
				im->segments[im->segment_count].vmaddr = seg.vmaddr;
				im->segments[im->segment_count].vmsize = seg.vmsize;
				im->segment_count++;
			}
		} else if (lc.cmd == LC_SYMTAB && lc.cmdsize >= sizeof(struct symtab_command)) {
			if (!safe_read(at, &im->symtab, sizeof(im->symtab)))
				return false;
			im->has_symtab = true;
		}
		off += lc.cmdsize;
	}
	if (!im->has_text)
		return false;
	im->slide = header_addr - text_vmaddr;
	return true;
}

static bool image_holds(const struct image* im, unsigned long long addr)
{
	for (int i = 0; i < im->segment_count; i++) {
		if (addr - (im->segments[i].vmaddr + im->slide) < im->segments[i].vmsize)
			return true;
	}
	return false;
}

// The defined symbol of the image's own symbol table with the greatest address at or below addr.
static bool nearest_symbol(const struct image* im, unsigned long long addr, char* name, int max, unsigned long long* sym_addr)
{
	if (!im->has_symtab || !im->has_linkedit || im->symtab.nsyms == 0 || im->symtab.nsyms > MAX_SYMBOLS)
		return false;

	unsigned long long linkedit = im->linkedit_vmaddr + im->slide - im->linkedit_fileoff;
	unsigned long long target = addr - im->slide;
	struct nlist_64 chunk[64];
	bool found = false;
	bool best_external = false;
	unsigned long long best_value = 0;
	unsigned int best_strx = 0;

	for (unsigned long long i = 0; i < im->symtab.nsyms;) {
		unsigned long n = im->symtab.nsyms - i < 64 ? (unsigned long)(im->symtab.nsyms - i) : 64;
		if (!safe_read(linkedit + im->symtab.symoff + i * sizeof(struct nlist_64), chunk, n * sizeof(struct nlist_64)))
			return false;
		for (unsigned long j = 0; j < n; j++) {
			unsigned char t = chunk[j].n_type;
			if ((t & N_STAB) || (t & N_TYPE) != N_SECT || chunk[j].n_value > target)
				continue;
			if (chunk[j].n_un.n_strx == 0 || chunk[j].n_un.n_strx >= im->symtab.strsize)
				continue;
			bool external = (t & N_EXT) != 0;
			if (!found || chunk[j].n_value > best_value || (chunk[j].n_value == best_value && external && !best_external)) {
				found = true;
				best_value = chunk[j].n_value;
				best_external = external;
				best_strx = chunk[j].n_un.n_strx;
			}
		}
		i += n;
	}
	if (!found)
		return false;

	read_text(linkedit + im->symtab.stroff + best_strx, name, max);
	if (name[0] == '\0')
		return false;
	*sym_addr = best_value + im->slide;
	return true;
}

// One line for one address. A return address is looked up one byte earlier so that a call that is the last
// instruction of a function, as every call to a noreturn function is, is attributed to the caller.
static void print_frame(int index, const char* tag, unsigned long long addr, bool return_address, struct image* im)
{
	addr &= VA_MASK;
	unsigned long long lookup = return_address && addr != 0 ? addr - 1 : addr;
	unsigned long long header, path;

	// im holds the image of the previous frame: frames of one image follow each other, so its load commands are read once
	if (!image_header_below(lookup, &header, &path) || (im->header != header && !load_image(header, path, im)) || !image_holds(im, lookup)) {
		im->header = 0;
		__simple_fprintf(2, "frame %d%s: no image, address 0x%llx\n", index, tag, addr);
		return;
	}

	char name[NAME_SHOWN];
	unsigned long long sym_addr;
	if (nearest_symbol(im, lookup, name, sizeof(name), &sym_addr)) {
		// the leading underscore of a C symbol is not part of its name for a reader
		const char* shown = name[0] == '_' && name[1] ? name + 1 : name;
		__simple_fprintf(2, "frame %d%s: %s+0x%llx (%s+0x%llx)\n", index, tag, im->path, addr - header, shown, addr - sym_addr);
	} else {
		__simple_fprintf(2, "frame %d%s: %s+0x%llx\n", index, tag, im->path, addr - header);
	}
}

// Walks the saved frame-pointer chain that starts at fp. Every frame record is [caller fp, return address] and lies
// above the frame of its callee; the chain must stay inside the mapping of the stack, in 16-byte steps, upward.
// next_index is the number of the first frame printed. Prints why the walk ended.
static void walk_chain(unsigned long long fp, unsigned long long sp, int next_index)
{
	// The stack is the mapping of sp. After an overflow sp is in the guard page or below the mapping: the chain is still
	// good, so the mapping of the frame pointer stands in for it (fp >= sp is checked below either way).
	unsigned long long lo, hi;
	bool readable, executable;
	int found = crash_report_region_of(sp, &lo, &hi, &readable, &executable);
	if (found != 1 || !readable)
		found = crash_report_region_of(fp, &lo, &hi, &readable, &executable);
	if (found != 1 || !readable) {
		__simple_fprintf(2, "frames end: %s\n", found < 0 ? "the memory map could not be read" : "neither sp nor fp is in a readable mapping");
		return;
	}
	struct image image;
	image.header = 0;

	const char* reason = "depth limit";
	unsigned long long previous = 0;
	for (int depth = 0; depth < MAX_CHAIN; depth++) {
		if (fp == 0) {
			reason = "frame pointer is 0";
			break;
		}
		if (fp & 15) {
			reason = "frame pointer is not 16-byte aligned";
			break;
		}
		if (fp < sp || fp + 16 > hi || fp + 16 < fp) {
			reason = "frame pointer is outside the stack";
			break;
		}
		if (fp <= previous) {
			reason = "frame pointer does not move up the stack (loop)";
			break;
		}
		unsigned long long record[2];
		if (!safe_read(fp, record, sizeof(record))) {
			reason = "frame record is unreadable";
			break;
		}
		if ((record[1] & VA_MASK) == 0) {
			reason = "end of chain";
			break;
		}
		print_frame(next_index++, "", record[1], true, &image);
		previous = fp;
		fp = record[0];
	}
	__simple_fprintf(2, "frames end: %s\n", reason);
}

#endif // __aarch64__

void crash_trace_print_frames(const struct linux_ucontext* ctxt)
{
#if defined(__aarch64__)
	unsigned long long pc = ctxt->uc_mcontext.gregs.pc & VA_MASK;
	unsigned long long lr = ctxt->uc_mcontext.gregs.regs[30] & VA_MASK;
	unsigned long long fp = ctxt->uc_mcontext.gregs.regs[29];
	unsigned long long sp = ctxt->uc_mcontext.gregs.sp;

	struct image image;
	image.header = 0;
	print_frame(0, " pc", pc, false, &image);
	int next = 1;
	if (lr != 0)
		print_frame(next++, " lr", lr, true, &image);
	walk_chain(fp, sp, next);
#else
	__simple_fprintf(2, "frames: not supported on this architecture\n");
#endif
}

__attribute__((visibility("default"), noinline))
void darling_abort_trace(const char* what, const char* detail)
{
	if (!abort_trace_on)
		return;
#if defined(__aarch64__)
	__simple_fprintf(2, "=== darling abort trace ===\n");
	__simple_fprintf(2, "process: pid %d tid %d\n", (int)LINUX_SYSCALL(__NR_getpid), (int)LINUX_SYSCALL(__NR_gettid));
	// separate writes: a long message must not push the newline out of the 512-byte buffer of __simple_fprintf
	__simple_fprintf(2, "what: %s", what ? what : "(null)");
	if (detail)
		__simple_fprintf(2, ": %s", detail);
	__simple_fprintf(2, "\n");
	// the frame record of this function holds its caller's frame pointer and the address it returns to
	unsigned long long fp = (unsigned long long)__builtin_frame_address(0);
	walk_chain(fp, fp, 0);
	__simple_fprintf(2, "=== end darling abort trace ===\n");
#else
	__simple_fprintf(2, "darling abort trace: %s: not supported on this architecture\n", what ? what : "(null)");
#endif
}
