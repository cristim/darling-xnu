/* xnu's objc breakpoint helper installs a per-process breakpoint assist; Darling has no kernel to
 * assist, so the call is ignored. Nothing in objc4 calls it, so the arity follows
 * the kernel entry (adr, ctl) and the return value is success. */

#include <stdint.h>

#include <darling/emulation/common/simple.h>

__attribute__ ((visibility ("default")))
int
objc_bp_assist_cfg_np(uint64_t adr, uint64_t ctl)
{
	(void)adr;
	(void)ctl;
	return 0;
}
