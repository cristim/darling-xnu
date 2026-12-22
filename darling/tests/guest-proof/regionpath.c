// darling-xnu#398: proc_regionfilename() of a mapped host file gives the guest's path (/Volumes/SystemRoot/...).
// Exit 0: fixed, 1: the bug, 2: setup failed.
#include <fcntl.h>
#include <libproc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/param.h>
#include <unistd.h>

static char dir[] = "/Volumes/SystemRoot/tmp/regionpath.XXXXXX";
static char target[sizeof(dir) + 8];

static void cleanup(void)
{
	unlink(target);
	rmdir(dir);
}

static int setup_failed(const char* what)
{
	perror(what);
	printf("MARK regionpath setup\n");
	return 2;
}

int main(void)
{
	if (!mkdtemp(dir))
		return setup_failed("mkdtemp");
	snprintf(target, sizeof(target), "%s/target", dir);
	atexit(cleanup);
	int fd = open(target, O_RDWR | O_CREAT | O_EXCL, 0644);
	if (fd < 0 || write(fd, "sentinel\n", 9) != 9)
		return setup_failed("target");
	void* map = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, fd, 0);
	if (map == MAP_FAILED)
		return setup_failed("map");
	char path[MAXPATHLEN] = "";
	int length = proc_regionfilename(getpid(), (uint64_t)map, path, sizeof(path));
	printf("length %d path %s, want %s\n", length, path, target);
	if (length <= 0)
		return setup_failed("proc_regionfilename");
	int ok = strcmp(path, target) == 0;
	printf("MARK regionpath %s\n", ok ? "ok" : "bug");
	return ok ? 0 : 1;
}
