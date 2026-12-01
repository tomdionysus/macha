#!/bin/sh
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds the Debian package (macha and its debug symbols) on Debian trixie from a git
# checkout, natively for the machine's architecture. The package is written to build-deb/.
#
#   sudo apt install dpkg-dev && sudo apt build-dep ./
#   tools/build-deb.sh [dpkg-buildpackage options]
#
# libdannan-dev and libdagda-dev come from their own projects' packages. The version comes
# from `git describe`: the tag 0.97.0 gives 0.97.0, and a build three commits later
# 0.97.0+git3.gabc1234, which sorts after 0.97.0 and before 0.97.1. Where no tag is reachable
# it is the tree's version and +git.g<hash>. Uncommitted changes add .dirty.

set -eu

top=$(git rev-parse --show-toplevel)
cd "$top"

project=$(sed -nE 's/^project\(macha VERSION ([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' CMakeLists.txt)
if describe=$(git describe --tags --match '[0-9]*.[0-9]*.[0-9]*' --dirty 2>/dev/null) &&
    [ "${describe%%[-+]*}" = "$project" ]; then
    version=$(echo "$describe" | sed -E 's/-([0-9]+)-g([0-9a-f]+)/+git\1.g\2/; s/-dirty$/.dirty/')
else
    describe=$(git describe --always --dirty --exclude '*')
    version=$(echo "$project+git.g$describe" | sed -E 's/-dirty$/.dirty/')
fi

# A build of a tag is a release, and has to be the version the tree says.
case "$version" in
    *+git*) ;;
    "$project" | "$project".dirty) ;;
    *)
        echo "build-deb.sh: the tag says $describe and CMakeLists.txt says $project" >&2
        exit 1
        ;;
esac

cat >debian/changelog <<END
macha ($version) trixie; urgency=medium

  * Built from $describe.

 -- tomdionysus <tomdionysus@users.noreply.github.com>  $(date -R)
END

DEB_BUILD_OPTIONS="${DEB_BUILD_OPTIONS:-nocheck}" dpkg-buildpackage -us -uc -b "$@"

mkdir -p build-deb
for f in ../macha*_"$version"_*.deb ../macha_"$version"_*.buildinfo ../macha_"$version"_*.changes; do
    if [ -e "$f" ]; then mv "$f" build-deb/; fi
done
ls -l build-deb/*"$version"*
