#!/usr/bin/env bash
# Build the pinned public app tools in a path suitable for zlib's makefile.
set -euo pipefail
cd "$(dirname "$0")/.."
base="$PWD/dependencies/native-app"
dest="$PWD/build/native"
mkdir -p "$dest"
if [[ -x "$dest/ps5-native-tool" && -f "$dest/libc.prx" ]] &&
   (cd "$dest" && sha256sum --quiet -c "$base/runtime/libc.prx.sha256"); then
    exit 0
fi
work=$(mktemp -d /tmp/ghwor-app.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/runtime" "$work/.deps/native/zlib"
cp -R "$base/tools" "$base/tooling" "$work/"
cp "$base/runtime/libc.prx.sha256" "$work/runtime/"
archive="$base/.deps/native/zlib/zlib-1.3.2.tar.gz"
if [[ -s $archive ]]; then cp "$archive" "$work/.deps/native/zlib/"; fi
USE_CCACHE=0 bash "$work/tools/rebuild-libc.sh"
cp "$work/build/host/ps5-native-tool" "$work/runtime/libc.prx" "$dest/"
(cd "$dest" && sha256sum -c "$base/runtime/libc.prx.sha256")
