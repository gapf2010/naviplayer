#!/bin/sh
# Creates naviplayer-<version>.tar.gz, the source tarball the RPM and Arch
# packages are built from. It contains the files committed in git (HEAD), so
# commit your changes first.
#
# Usage: packaging/make-tarball.sh [output folder]   (default: current folder)
set -eu

out_dir=${1:-.}
mkdir -p "$out_dir"
out_dir=$(cd "$out_dir" && pwd)

cd "$(dirname "$0")/.."
version=$(sed -n 's/^project(naviplayer VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
if [ -z "$version" ]; then
    echo "Couldn't read the version from CMakeLists.txt" >&2
    exit 1
fi

tarball="$out_dir/naviplayer-$version.tar.gz"
git archive --format=tar.gz --prefix="naviplayer-$version/" -o "$tarball" HEAD
echo "$tarball"
