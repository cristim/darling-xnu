/*
This file is part of Darling.

Copyright (C) 2027 Lubos Dolezel

Darling is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Darling is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef DARLING_EMULATION_HELPER_RENAME_SPELLING_H
#define DARLING_EMULATION_HELPER_RENAME_SPELLING_H

#include <darling/emulation/linux_premigration/vchroot_expand.h>

// The last component of a path; trailing slashes are not part of it.
static inline const char* darling_last_component(const char* path, unsigned long* length)
{
	unsigned long end = 0, start;

	while (path[end])
		end++;
	while (end > 0 && path[end - 1] == '/')
		end--;
	start = end;
	while (start > 0 && path[start - 1] != '/')
		start--;
	*length = end - start;
	return path + start;
}

static inline int darling_same_component(const char* a, unsigned long a_length, const char* b, unsigned long b_length)
{
	unsigned long i = 0;

	if (a_length != b_length)
		return 0;
	while (i < a_length && a[i] == b[i])
		i++;
	return i == a_length;
}

// QUIRK: renaming an item to another spelling of its own name (letter case, composed or decomposed accents) gives it that spelling,
// unless both paths spell the name the same way. Not documented. Evidence: black-box observation on macOS 10.14.4 and 26.7.3 with
// APFS (tier 2). Test: darling/tests/rename-other-spelling.c
// The lookup finds the item under both names, and Linux does nothing for a rename from a path to itself. from and to are
// the paths as the program gave them, found and target what they were expanded to.
static inline void darling_rename_keep_spelling(const char* from, const char* to, const struct vchroot_expand_args* found,
	struct vchroot_expand_args* target)
{
	unsigned long from_length, to_length, old_length, i = 0, start;
	const char* from_name = darling_last_component(from, &from_length);
	const char* to_name = darling_last_component(to, &to_length);
	const char* old_name;

	if (to_length == 0 || darling_same_component(from_name, from_length, to_name, to_length))
		return;
	while (found->path[i] && found->path[i] == target->path[i])
		i++;
	if (found->path[i] != target->path[i] || found->dfd != target->dfd)
		return;
	old_name = darling_last_component(target->path, &old_length);
	start = (unsigned long) (old_name - target->path);
	if (start + to_length >= sizeof(target->path))
		return;
	for (i = 0; i < to_length; i++)
		target->path[start + i] = to_name[i];
	target->path[start + to_length] = '\0';
}

#endif
