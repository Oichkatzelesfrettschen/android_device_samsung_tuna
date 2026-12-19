#!/bin/sh
# Builds and runs the host regression check for secril-shim-normalize.h, then
# confirms that the pre-normalization forwarding fails it.
# Usage: run-normalize-test.sh RIL_INCLUDE_DIR (hardware/ril/include of the tree)
set -eu
[ "$#" -eq 1 ] || { echo "usage: run-normalize-test.sh RIL_INCLUDE_DIR" >&2; exit 2; }
inc=$1
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
CXX=${CXX:-c++}
tmp=$(mktemp -d)
trap 'rm -f "$tmp/post" "$tmp/pre" "$tmp/race"; rmdir "$tmp"' EXIT
"$CXX" -std=c++17 -Wall -Wextra -Werror -pthread -I"$inc" "$here/normalize_test.cpp" -o "$tmp/post"
"$tmp/post"
"$CXX" -std=c++17 -Wall -Wextra -Werror -pthread -DSECRIL_PRE_FIX -I"$inc" "$here/normalize_test.cpp" -o "$tmp/pre"
if "$tmp/pre" >/dev/null 2>&1; then
	echo "control: the pre-fix forwarding passed; the check cannot fail" >&2
	exit 1
fi
echo "control: the pre-fix forwarding fails as expected"
cpus=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)
if [ "$cpus" -lt 2 ]; then
	echo "control: race check skipped, it needs two CPUs (found $cpus)"
	exit 0
fi
"$CXX" -std=c++17 -Wall -Wextra -Werror -pthread -DSECRIL_RACE_CONTROL -I"$inc" "$here/normalize_test.cpp" -o "$tmp/race"
if "$tmp/race" >/dev/null 2>&1; then
	echo "control: the non-atomic claim passed; the race check cannot fail" >&2
	exit 1
fi
echo "control: the non-atomic claim fails the race check as expected"
