#ifndef _CRASH_SEGMENTS_H
#define _CRASH_SEGMENTS_H

// The mapped segments of one image, as (unslid vmaddr, vmsize) pairs from its LC_SEGMENT_64 commands. No dependencies,
// so tests/crash-report/segments_test.c builds it on the host.
struct segment_range {
	unsigned long long vmaddr, vmsize;
};

// True when addr lies inside one of the count segments once they are slid by `slide`. An address that is merely above
// the image's header, in a gap or in an image that dyld does not list, is not inside the image.
static inline int crash_segments_hold(const struct segment_range* segments, int count, unsigned long long slide, unsigned long long addr)
{
	for (int i = 0; i < count; i++) {
		if (addr - (segments[i].vmaddr + slide) < segments[i].vmsize)
			return 1;
	}
	return 0;
}

#endif // _CRASH_SEGMENTS_H
