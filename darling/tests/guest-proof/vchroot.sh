#!/bin/sh
# darling-xnu#395: when the openat2 fast path resolves a relative path and then leaves it to the component walk, the
# walk still starts from the directory it was read from. The fast path leaves it when the result is in the prefix's
# /proc or is /Volumes/SystemRoot itself. A link to a file below /Volumes/SystemRoot is the control: nothing is mounted
# there, so the fast path finds nothing and the fix makes no difference.
# Exit 0: fixed, 1: the bug, 2: setup failed.
setup() { echo "setup: $*"; echo "MARK vchroot setup"; exit 2; }
# removes exactly what was made: each name is set only once mktemp has made its directory
cleanup() {
	cd /
	[ -z "$deep" ] || {
		rm -f "$deep/$below/x"
		rmdir "$deep/$below" "$deep/${below%/*}" "$deep" 2>/dev/null
	}
	[ -z "$short" ] || { rm -f "$short/y" "$short/r"; rmdir "$short"; }
	[ -z "$host" ] || { rm -f "$host/target"; rmdir "$host"; }
}
deep= short= host=
below=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
trap cleanup EXIT
trap 'exit 2' HUP INT TERM
deep=$(mktemp -d /private/tmp/t395.XXXXXX) || setup "mktemp in the prefix"
short=$(mktemp -d /private/tmp/g.XXXXXX) || setup "mktemp in the prefix"
host=$(mktemp -d /Volumes/SystemRoot/tmp/vchroot.XXXXXX) || setup "mktemp on the host"

# control: a link to a host file, from a deep directory
echo sentinel > "$host/target"
[ "$(cat "$host/target")" = sentinel ] && mkdir -p "$deep/$below" && ln -sf "$host/target" "$deep/$below/x" &&
	[ -L "$deep/$below/x" ] || setup "link to the host file"
# links into /proc and to the host root, from a directory whose path is shorter than what the /proc link resolves to
want=$(cat /proc/sys/kernel/random/boot_id)
[ -n "$want" ] && ln -s /proc/sys/kernel/random/boot_id "$short/y" && [ -L "$short/y" ] || setup "link into /proc"
ln -s /Volumes/SystemRoot "$short/r" && [ -L "$short/r" ] || setup "link to the host root"

got_host=$(cd "$deep/$below" && cat x)
[ "$got_host" = sentinel ] || setup "control: read [$got_host] through the link to the host file, want [sentinel]"
result=ok
got_proc=$(cd "$short" && cat y)
[ "$got_proc" = "$want" ] || { echo "failed: link into /proc: read [$got_proc], want [$want]"; result=bug; }
(cd "$short" && [ r -ef /Volumes/SystemRoot ]) ||
	{ echo "failed: link to /Volumes/SystemRoot does not lead to it"; result=bug; }
echo "MARK vchroot $result"
[ "$result" = ok ] && exit 0
exit 1
