#!/usr/bin/env bash
# Pinned upstream decoders and the Onyx archive reader. No game content.
set -euo pipefail
cd "$(dirname "$0")/.."
base="https://raw.githubusercontent.com/mtolly/onyx/20261111/haskell/packages/onyx-arktool"
mkdir -p dependencies/onyx-arktool
while read -r sha name; do
    dest="dependencies/onyx-arktool/$name"
    if [[ ! -e $dest ]]; then
        path="cbits/ArkTool_v6.1/$name"
        if [[ $name == onyx-arktool.cabal ]]; then path=$name; fi
        curl -fsSL --retry 3 "$base/$path" -o "$dest.part"
        printf '%s  %s\n' "$sha" "$dest.part" | sha256sum --check --quiet -
        mv "$dest.part" "$dest"
    fi
done < scripts/arktool.sha256
(cd dependencies/onyx-arktool && sha256sum --check --quiet ../../scripts/arktool.sha256)

if [[ ! -e dependencies/import-ffmpeg/configure ]]; then
    archive=dependencies/ffmpeg-7.1.2.tar.xz
    curl -fsSL --retry 3 https://ffmpeg.org/releases/ffmpeg-7.1.2.tar.xz -o "$archive"
    printf '%s  %s\n' 089bc60fb59d6aecc5d994ff530fd0dcb3ee39aa55867849a2bbc4e555f9c304 "$archive" | sha256sum -c -
    mkdir -p dependencies/import-ffmpeg
    tar xf "$archive" --strip-components=1 -C dependencies/import-ffmpeg
fi
scripts/build-media.sh
