// Copyright (C) 2026 Cristian Magherusan-Stanciu
//
// Licensed under the MIT license, the same as the rest of this project.
//
// QUIRK test (inference, not observed on macOS): statfs(NULL, &buf) fails with EFAULT instead of crashing the
// process. libxar was seen calling statfs with a NULL path under Darling; the emulation copied the path with
// strcpy and took a SIGSEGV. Also checked: statfs("/") still succeeds and names its mount point "/".
// Prints PASS, or FAIL lines on stderr and exit status 1.
// Build: clang statfs-null-path.c
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void)
{
	struct statfs buf;
	errno = 0;
	CHECK(statfs(NULL, &buf) == -1);
	CHECK(errno == EFAULT);

	memset(&buf, 0, sizeof buf);
	CHECK(statfs("/", &buf) == 0);
	CHECK(strcmp(buf.f_mntonname, "/") == 0);

	if (failures)
		return 1;
	printf("PASS\n");
	return 0;
}
