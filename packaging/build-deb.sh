#!/bin/sh
# Builds the .deb package and puts it in the current folder.
#
# dpkg-buildpackage needs the packaging files in a debian/ folder at the top of
# the source tree, so this builds in a temporary copy of the project with
# packaging/debian copied to debian/. Your own folder stays untouched.
#
# Usage (on Debian 13+ / Ubuntu 26.04+): packaging/build-deb.sh
set -eu

project=$(cd "$(dirname "$0")/.." && pwd)
out_dir=$(pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

mkdir "$work/naviplayer"
tar -C "$project" --exclude=./.git --exclude='./build*' --exclude='./obj-*' -cf - . \
    | tar -C "$work/naviplayer" -xf -
cp -r "$work/naviplayer/packaging/debian" "$work/naviplayer/debian"

(cd "$work/naviplayer" && dpkg-buildpackage -us -uc -b)

cp "$work"/naviplayer_*.deb "$out_dir"/
ls -1 "$out_dir"/naviplayer_*.deb
