#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Every tracked source, script and build file names its licence in an SPDX line
# near its top.
set -eu
top=$(git rev-parse --show-toplevel)
cd "$top"
missing=0
count=0
# TODO/ holds the record, archived evidence among it, and is not source.
for file in $(git ls-files '*.c' '*.cc' '*.cpp' '*.h' '*.hpp' '*.sh' 'CMakeLists.txt' '*.cmake' '*.cmake.in' ':!:TODO/'); do
    count=$((count + 1))
    if ! head -n 5 "$file" | grep -q 'SPDX-License-Identifier:'; then
        echo "no SPDX line: $file"
        missing=1
    fi
done
[ "$missing" -eq 0 ] || exit 1
[ "$count" -gt 0 ] || { echo "check-spdx: no file to check" >&2; exit 1; }
echo "SPDX: ok, $count files"
