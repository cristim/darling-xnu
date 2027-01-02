// Copyright (C) 2027 Lubos Dolezel
//
// rename(2), renameat(2) and renamex_np(2) to another spelling of the item's own name (letter case, composed or decomposed accents)
// give it that spelling, as on APFS, where both spellings find the item. Passes on macOS 10.14.4 and 26.7.3.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/stdio.h>
#include <unistd.h>

#define COMPOSED "\xC3\xA9"
#define DECOMPOSED "e\xCC\x81"

static int failures;

static void check(const char* what, int ok)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	failures += !ok;
}

// Whether `name` is the only item in the folder, in exactly this spelling
static int only(const char* folder, const char* name)
{
	DIR* dir = opendir(folder);
	struct dirent* entry;
	int found = 0, others = 0;

	while (dir != NULL && (entry = readdir(dir)) != NULL)
	{
		if (strcmp(entry->d_name, name) == 0)
			found++;
		else if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
			others++;
	}
	if (dir != NULL)
		closedir(dir);
	return found == 1 && others == 0;
}

static void make(const char* path, int directory)
{
	if (directory)
		mkdir(path, 0755);
	else
		close(open(path, O_CREAT | O_WRONLY, 0644));
}

static void between(const char* from, const char* to, int directory)
{
	printf("%s %s -> %s\n", directory ? "folder" : "file", from, to);
	make(from, directory);
	check("rename", rename(from, to) == 0 && only(".", to));
	check("renameat", renameat(AT_FDCWD, to, AT_FDCWD, from) == 0 && only(".", from));
	check("renamex_np", renamex_np(from, to, 0) == 0 && only(".", to));
	check("rename to the same name", rename(to, to) == 0 && only(".", to));
	check("a path in the old spelling still works", access(from, F_OK) == 0 && rename(from, from) == 0 && only(".", to));
	check("remove", (directory ? rmdir(from) : unlink(from)) == 0);
}

int main(void)
{
	char root[] = "/tmp/rename-spelling-XXXXXX";
	if (mkdtemp(root) == NULL || chdir(root) != 0)
		return 2;
	for (int directory = 0; directory < 2; directory++)
	{
		between("name", "Name", directory);
		between(COMPOSED, DECOMPOSED, directory);
		between(DECOMPOSED, COMPOSED, directory);
		between(DECOMPOSED "a", "E\xCC\x81" "A", directory);
	}

	mkdir("folder", 0755);
	check("a folder with a trailing slash", rename("folder/", "FOLDER/") == 0 && only(".", "FOLDER"));
	make("FOLDER/name", 0);
	check("in a folder given in another case", rename("folder/name", "Folder/NAME") == 0 && only("FOLDER", "NAME") && only(".", "FOLDER"));
	check("into another folder", mkdir("other", 0755) == 0 && rename("FOLDER/NAME", "other/name") == 0 && only("other", "name"));
	unlink("other/name");
	rmdir("other");
	rmdir("FOLDER");
	chdir("/");
	rmdir(root);
	printf("%s\n", failures == 0 ? "OK" : "FAILED");
	return failures != 0;
}
