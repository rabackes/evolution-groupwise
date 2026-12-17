#!/bin/sh
# Builds evolution-groupwise as a Flatpak extension of Evolution from Flathub
# (org.gnome.Evolution), from the working tree of this repository (changed
# and new files included, ignored ones not), and
# writes a single-file bundle to install with "flatpak install".
#
# Needs (user installation is enough):
#   flatpak install --user flathub org.flatpak.Builder org.gnome.Sdk//51 \
#       org.gnome.Platform//51 org.gnome.Evolution
# The SDK version goes with the Evolution on Flathub (its "runtime-version");
# the extension must be rebuilt when Flathub moves Evolution to a new GNOME
# runtime, since the modules are built against that Evolution.
#
# Usage: packaging/flatpak/build.sh [--install]
#   --install  also installs the built extension for the current user
# Output: packaging/flatpak/out/evolution-groupwise-<version>.flatpak
#         (git-ignored) and the firewall script next to it
#
# Copyright (C) 2026 bond Software Entwicklung GmbH
# SPDX-License-Identifier: LGPL-2.1-or-later

set -eu

id=org.gnome.Evolution.Extension.evolution-groupwise
here=$(cd "$(dirname "$0")" && pwd)
repo_root=$(git -C "$here" rev-parse --show-toplevel)
# Run from the repository root: the working-tree snapshot below copies the
# index via "git rev-parse --git-path index", which prints a path relative to
# the repository, so the script must be able to resolve it from here.
cd "$repo_root"
version=$(sed -n 's/^project(evolution-groupwise VERSION \([0-9.]*\).*/\1/p' "$repo_root/CMakeLists.txt")
date=$(git -C "$repo_root" log -1 --format=%cs HEAD)

# The build runs on a local disk: flatpak-builder needs hard links and
# xattrs, which a network share may not offer
work="${XDG_CACHE_HOME:-$HOME/.cache}/evolution-groupwise-flatpak"
out="$here/out"
mkdir -p "$work" "$out"

if command -v flatpak-builder >/dev/null 2>&1; then
	builder=flatpak-builder
else
	builder="flatpak run --filesystem=$work --filesystem=$out org.flatpak.Builder"
fi

cp "$here/$id.json" "$here/evolution-groupwise-open-port.sh" "$work/"
sed -e "s/@VERSION@/$version/" -e "s/@DATE@/$date/" \
	"$here/$id.metainfo.xml.in" >"$work/$id.metainfo.xml"
# The working tree as a git tree, through an index of its own: the
# repository's index and working tree stay as they are
index=$(mktemp)
cp "$(git -C "$repo_root" rev-parse --git-path index)" "$index"
GIT_INDEX_FILE="$index" git -C "$repo_root" add -A
tree=$(GIT_INDEX_FILE="$index" git -C "$repo_root" write-tree)
rm -f "$index"
git -C "$repo_root" archive --format=tar.gz --prefix="evolution-groupwise-$version/" \
	-o "$work/evolution-groupwise.tar.gz" "$tree"

cd "$work"
# No cache: it took a changed source archive (same path, no checksum) for
# the old one and kept the translations of an earlier build
$builder --user --force-clean --disable-rofiles-fuse --disable-cache \
	--state-dir="$work/state" --repo="$work/repo" \
	"$work/build" "$work/$id.json"

# Written locally first: build-bundle written straight to a network share
# gave a bundle that flatpak refused ("no ref in metadata")
bundle="$out/evolution-groupwise-$version.flatpak"
flatpak build-bundle --runtime "$work/repo" "$work/bundle.flatpak" "$id" stable
cp "$work/bundle.flatpak" "$bundle"
cp "$here/evolution-groupwise-open-port.sh" "$out/"

if [ "${1:-}" = "--install" ]; then
	flatpak install --user -y --noninteractive --reinstall "$bundle"
fi

echo "Fertig: $bundle"
