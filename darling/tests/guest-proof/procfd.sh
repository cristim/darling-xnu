#!/bin/sh
# darling-xnu#397: /proc/self/fd/1 can be opened while it is a pipe or a file in the prefix. /dev/stdout is the control:
# /dev leads out of the prefix to the host's, and works without the fix.
# Exit 0: fixed, 1: the bug, 2: setup failed.
setup() { echo "setup: $*"; echo "MARK procfd setup"; exit 2; }
cleanup() { [ -z "$dir" ] || { rm -f "$dir/t701"; rmdir "$dir"; }; }
dir=
trap cleanup EXIT
trap 'exit 2' HUP INT TERM
dir=$(mktemp -d /private/tmp/procfd.XXXXXX) || setup "mktemp"
file=$dir/t701
echo control > "$file" && [ "$(cat "$file")" = control ] && [ -d /proc/self/fd ] || setup "control write"

# succeeds if "echo ok > $1" arrives, with stdout a pipe and with stdout a file
check() {
	piped=$(/bin/sh -c "echo ok > $1" | cat)
	/bin/sh -c "echo ok > $1" > "$file"
	written=$(cat "$file")
	echo "$1: pipe=[$piped] file=[$written]"
	[ "$piped" = ok ] && [ "$written" = ok ]
}

check /dev/stdout || setup "control: /dev/stdout"
if check /proc/self/fd/1; then
	echo "MARK procfd ok"
	exit 0
fi
echo "MARK procfd bug"
exit 1
