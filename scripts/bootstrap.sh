#!/usr/bin/env bash
# Fetch pinned code and tools. This script never downloads a game or its data.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
mkdir -p dependencies build
jobs=${JOBS:-6}
mode=${1:-game}
case "$mode" in game|runtime|check|codegen) ;; *) echo 'Expected game, runtime, check or codegen' >&2; exit 2 ;; esac
checkout_pinned() {
    local dest="$ROOT/dependencies/$1" repo=$2 pin=$3 depth=${4:-1}
    if [[ ! -d "$dest/.git" ]]; then
        git init -q "$dest"
        git -C "$dest" remote add origin "https://github.com/$repo.git"
    fi
    if ! git -C "$dest" rev-parse --verify HEAD >/dev/null 2>&1; then
        git -C "$dest" fetch -q --depth="$depth" origin "$pin"
        git -C "$dest" checkout -q --detach "$pin"
    fi
    if [[ $(git -C "$dest" rev-parse HEAD) != "$pin" ]]; then
        echo "Different revision already exists at $dest. Expected $pin." >&2
        exit 1
    fi
}

cache="$HOME/.cache/ghwor-ps5/v0.50"
sdk=${PS5_PAYLOAD_SDK:-"$cache/ps5-payload-sdk"}
if [[ "$sdk" == "$cache/ps5-payload-sdk" ]]; then
    if [[ ! -f "$sdk/target/lib/libc++.a" ]]; then
        mkdir -p "$cache"
        zip="$ROOT/dependencies/sdk.zip"
        if [[ ! -f $zip ]]; then
            curl --fail --location --retry 3 -o "$zip.part" \
                https://github.com/ps5-payload-dev/sdk/releases/download/v0.50/ps5-payload-sdk.zip
            mv "$zip.part" "$zip"
        fi
        echo "2993a69e52fea04a32bf1753318fc60b3f918ab635bdf946870e7d1849557bb2  $zip" | sha256sum -c -
        unzip -qo "$zip" -d "$cache"
    fi
fi
if [[ ! -f "$sdk/target/lib/libc++.a" || "$sdk" == *" "* ]]; then
    echo "A PS5 payload SDK with libc++ is required in a path without spaces. Check PS5_PAYLOAD_SDK." >&2
    exit 1
fi

checkout_pinned platform-sdk mihawk-99/PS5_PayloadSDK 88d6e41ec7ee7e76d871ff14cd78b5cc4c8e5989
if ! git -C dependencies/platform-sdk apply -R --check "$ROOT/patches/platform-stacks.patch" 2>/dev/null; then
    git -C dependencies/platform-sdk apply "$ROOT/patches/platform-stacks.patch"
fi
# Align the PS5 machine context layout in the private SDK with the platform layer.
header=dependencies/platform-sdk/include/freebsd/sys/_ucontext.h
if [[ "$sdk" == "$cache/ps5-payload-sdk" ]] && ! cmp -s "$header" "$sdk/target/include/sys/_ucontext.h"; then
    cp "$header" "$sdk/target/include/sys/_ucontext.h"
fi
make -C dependencies/platform-sdk/platform -j "$jobs" CC=clang AR=llvm-ar
if [[ $mode == check ]]; then exit 0; fi
if [[ $mode == game ]]; then
    checkout_pinned native-app drakmor/ps5-native-app-boilerplate dd44bbdc75437332ed22e3ba95126733419ef25a
    scripts/prepare-native.sh
fi

# Reuse a local PS5 Mesa and zlib build. A desktop driver cannot be linked.
native="$ROOT/../PS5NX2/ps5/.work/mihawk-vulkan-review/.deps/native"
local_library() {
    local dest="dependencies/$1" source=$2 variable=$3
    if [[ -n ${!variable:-} ]]; then source=${!variable}
    elif [[ -s $dest ]]; then return 0; fi
    if [[ ! -s $source ]]; then
        echo "Set $variable to the PS5 archive for $dest. See README.md." >&2
        exit 1
    fi
    if ! cmp -s "$source" "$dest"; then
        cp --reflink=auto -L "$source" "$dest.new"
        mv "$dest.new" "$dest"
    fi
}
local_library libradv.a "$native/radv-release/lib/libvulkan_radeon.ps5.a" PS5_RADV
local_library libz.a "$native/zlib/root/usr/lib/libz.a" PS5_ZLIB
if [[ ! -s build/radv.a || dependencies/libradv.a -nt build/radv.a || scripts/prepare-radv.sh -nt build/radv.a ]]; then
    scripts/prepare-radv.sh dependencies/libradv.a
fi

checkout_pinned rexglue-sdk ElGuslml/rexglue-sdk 31c6649f311f77e6ab456992d7ecaaac42e32109
checkout_pinned GXNovaLauncher ElGuslml/GXNovaLauncher c16d2d167a61664e3b29776243d9e9c34b0b10f7
checkout_pinned vgmstream vgmstream/vgmstream d9875b1fff307e4759dfb85e49e3d5e6fb196f7c
scripts/prepare-media.sh
checkout_pinned NativeXRenderer ElGuslml/NativeXRenderer 67dfd9ae98e3be27dc92cda08ea191170212c7c6
checkout_pinned ps5-rex renan-marcel/rexglue-sdk-ps5 2423a30dbd208b16d97d3c10e14ba0dbdc523fc5 2
git -C dependencies/rexglue-sdk submodule update --init --depth 1 --jobs "$jobs" -- \
    thirdparty/{FFmpeg,Vulkan-Headers,VulkanMemoryAllocator,cli11,excrypt,glslang,imgui,inja,libmspack,sdl3,simde,spdlog,tlsf,tomlplusplus,tracy,xxHash}
if [[ ! -d dependencies/runtime ]]; then scripts/prepare-runtime.sh; fi
for patch in patches/runtime-*.patch; do
    if ! git -C dependencies/runtime apply -R --check "$ROOT/$patch" 2>/dev/null; then
        # Allow a new, cleanly applicable port patch on an existing SDK checkout.
        if git -C dependencies/runtime apply --check "$ROOT/$patch" 2>/dev/null; then
            git -C dependencies/runtime apply "$ROOT/$patch"
            continue
        fi
        echo "Runtime differs from $patch. Move dependencies/runtime aside and rerun bootstrap." >&2
        exit 1
    fi
done
if [[ $mode != codegen ]]; then exit 0; fi
if ! git -C dependencies/rexglue-sdk apply -R --check "$ROOT/patches/host-linux.patch" 2>/dev/null; then
    git -C dependencies/rexglue-sdk apply "$ROOT/patches/host-linux.patch"
fi
cmake -S dependencies/rexglue-sdk -B build/codegen -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DREXGLUE_BUILD_TESTS=OFF \
    -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_ENABLE_PERF_COUNTERS=ON \
    -DCMAKE_CXX_FLAGS=-Wno-error=deprecated-declarations
cmake --build build/codegen -j "$jobs" --target rexglue
