#!/usr/bin/env bash
# Run from the project root. Release builds consume the existing generated code, never a disc or assets folder.
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-game}
jobs=${JOBS:-6}
source_dir=${GH_SOURCE:-"$HOME/Documents/GHRecomp/GHWoR-Ultimate-Edition-2.2.0"}
case "$mode" in
    game)
        if [[ ! -s build/port/generated/default/sources.cmake ]]; then
            echo 'No generated title code. See the developer section in README.md.' >&2
            exit 1
        fi
        ;;
    runtime|check) ;;
    *) echo 'Usage: scripts/build.sh [game|runtime|check]' >&2; exit 2 ;;
esac
scripts/bootstrap.sh "$mode"
runtime=ON
build=build/ps5
targets=(guitar_check)
if [[ $mode == check ]]; then
    runtime=OFF
    build=build/check
else
    scripts/stage.py "$source_dir"
    if [[ $mode == game ]]; then
        targets=(GHWoR)
    else
        targets+=(runtime_probe)
    fi
fi
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/PS5.cmake" -DGH_RUNTIME="$runtime"
cmake --build "$build" -j "$jobs" --target "${targets[@]}"
cmake -S . -B build/tests -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/tests -j "$jobs"
ctest --test-dir build/tests --output-on-failure
if [[ $mode == game ]]; then
    scripts/test-ps5-stacks.sh
    if [[ -s dependencies/rexglue-sdk/out/linux-amd64/librexcodegen.a && -f build/codegen/include/rex/version.h ]]; then
        scripts/test-ps5-song.sh
        scripts/test-rex-profile.sh
        scripts/test-legacy-scores.sh
        scripts/test-ps5-memory.sh
    fi
    scripts/native-app.sh
    scripts/package.py
    python3 tests/native_release.py
else
    scripts/verify-elf.py "$build/guitar_check.elf" --strip-to build/guitar_check.elf
    if [[ $mode == runtime ]]; then
        scripts/verify-elf.py "$build/runtime_probe.elf" --strip-to build/runtime_probe.elf
    fi
fi
