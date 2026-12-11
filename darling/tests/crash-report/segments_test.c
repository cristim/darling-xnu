// Host unit test of crash_segments_hold, the check that keeps the crash report from naming an image for an address
// that is merely above its header (SkyLight reported for code of the shared-cache CoreGraphics).
//   cc -I darling/src/libsystem_kernel/emulation/include/linux_premigration/signal -o segments_test segments_test.c && ./segments_test
// The guest cases of tests/crash-report cannot place a crash just past an image portably; this covers the lookup.
#include <stdio.h>
#include "crash_segments.h"

static int failures;

static void check(const char* what, int got, int want)
{
	if (got != want) {
		printf("FAIL %s: got %d want %d\n", what, got, want);
		failures++;
	}
}

int main(void)
{
	// a header at slide + 0x0 with __PAGEZERO omitted: __TEXT 0x0..0x4000, __DATA 0x8000..0xa000
	struct segment_range segs[] = { { 0x0, 0x4000 }, { 0x8000, 0x2000 } };
	unsigned long long slide = 0x187000000ULL;

	check("header", crash_segments_hold(segs, 2, slide, slide), 1);
	check("last byte of __TEXT", crash_segments_hold(segs, 2, slide, slide + 0x3fff), 1);
	check("one past __TEXT (gap)", crash_segments_hold(segs, 2, slide, slide + 0x4000), 0);
	check("inside __DATA", crash_segments_hold(segs, 2, slide, slide + 0x8000), 1);
	check("one past the image", crash_segments_hold(segs, 2, slide, slide + 0xa000), 0);
	check("far above (another unlisted image)", crash_segments_hold(segs, 2, slide, slide + 0x200000), 0);
	check("below the header", crash_segments_hold(segs, 2, slide, slide - 1), 0);
	check("no segments", crash_segments_hold(segs, 0, slide, slide), 0);
	check("address 0", crash_segments_hold(segs, 2, slide, 0), 0);

	if (failures == 0)
		printf("ok\n");
	return failures != 0;
}
