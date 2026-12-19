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
trap 'rm -f "$tmp/post" "$tmp/pre"; rmdir "$tmp"' EXIT
"$CXX" -std=c++17 -Wall -Wextra -Werror -pthread -I"$inc" "$here/normalize_test.cpp" -o "$tmp/post"
"$tmp/post"
"$CXX" -std=c++17 -Wall -Wextra -Werror -pthread -DSECRIL_PRE_FIX -I"$inc" "$here/normalize_test.cpp" -o "$tmp/pre"
if "$tmp/pre" >/dev/null 2>&1; then
	echo "control: the pre-fix forwarding passed; the check cannot fail" >&2
	exit 1
fi
echo "control: the pre-fix forwarding fails as expected"
