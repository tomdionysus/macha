#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Every tracked C and C++ source must be as clang-format leaves it. The version
# is pinned (CLANG_FORMAT, default clang-format-19), since another version
# formats differently.
set -eu
top=$(git rev-parse --show-toplevel)
cd "$top"
clang_format=${CLANG_FORMAT:-clang-format-19}
command -v "$clang_format" >/dev/null || { echo "check-format: $clang_format not found" >&2; exit 2; }
count=$(git ls-files '*.c' '*.cc' '*.cpp' '*.h' '*.hpp' | wc -l)
[ "$count" -gt 0 ] || { echo "check-format: no file to check" >&2; exit 1; }
git ls-files -z '*.c' '*.cc' '*.cpp' '*.h' '*.hpp' |
    xargs -0 "$clang_format" --dry-run --Werror
echo "format: ok, $((count)) files"
