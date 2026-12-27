#!/usr/bin/env bash
# Keep the song decoder separate from ReXGlue's title-specific codec build.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
out=$root/build/media
sdk=${PS5_PAYLOAD_SDK:-"$HOME/.cache/ghwor-ps5/v0.50/ps5-payload-sdk"}
mkdir -p "$out"
if [[ -s "$out/libavformat.a" && "$out/libavformat.a" -nt "$0" && "$out/libavformat.a" -nt "dependencies/import-ffmpeg/configure" ]]; then exit 0; fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ln -s "$root/dependencies/import-ffmpeg" "$tmp/src"
cd "$tmp"
./src/configure --enable-cross-compile --target-os=freebsd --arch=x86_64 --cc="$sdk/bin/prospero-clang" \
    --cxx="$sdk/bin/prospero-clang++" --ar=llvm-ar --ranlib=llvm-ranlib --nm=llvm-nm --strip=llvm-strip \
    --disable-autodetect --disable-doc --disable-programs --disable-network --disable-debug --disable-everything \
    --disable-avdevice --disable-avfilter --disable-swresample --disable-swscale --disable-asm --disable-pthreads \
    --enable-avcodec --enable-avformat --enable-decoder=xma1,xma2 --enable-demuxer=wav --enable-pic --enable-small \
    --extra-cflags="-march=x86-64-v2 -fvisibility=hidden -fdata-sections -ffunction-sections -ffile-prefix-map=$tmp/=media/" \
    || { cp ffbuild/config.log "$out"/; exit 1; }
make -j"${JOBS:-6}" libavformat/libavformat.a libavcodec/libavcodec.a libavutil/libavutil.a
mkdir -p "$out/libavutil"
cp libavutil/avconfig.h "$out/libavutil/"
cp libavcodec/libavcodec.a libavutil/libavutil.a libavformat/libavformat.a "$out/"
