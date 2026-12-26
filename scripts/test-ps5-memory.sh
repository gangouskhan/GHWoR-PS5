#!/usr/bin/env bash
# Exercise the PS5 guest memory implementation with host-side platform calls.
set -euo pipefail
cd "$(dirname "$0")/.."
sdk="$PWD/dependencies/runtime"
libs="$PWD/dependencies/rexglue-sdk/out/linux-amd64"
work=$(mktemp -d "$PWD/build/ps5-memory-test.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
clang++ -std=c++23 -O1 -msse4.1 -fno-char8_t -DNDEBUG -DREX_PHYSICAL_OFFSET_IN_CODE=1 \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$sdk/src" -I"$sdk/include" -Ibuild/codegen/include -Idependencies/platform-sdk/platform/include \
    -I"$sdk/thirdparty/simde" -I"$sdk/thirdparty/simde/simde" -I"$sdk/thirdparty/tomlplusplus/include" \
    -include tests/fixture/prospero_memory.h \
    "$sdk/src/base/memory_prospero.cpp" "$sdk/src/kernel/kernel_pool.cpp" \
    "$sdk/src/kernel/memory.cpp" tests/ps5_memory_test.cpp \
    -L"$libs" -Wl,-rpath,"$libs" -lrexkernel -lrexppc -lrexbase -lxxhash -o "$work/test"
# The test deliberately fails two allocations, so only show its log on a test failure.
if ! "$work/test" >"$work/test.log" 2>&1; then
    cat "$work/test.log" >&2
    exit 1
fi
tail -1 "$work/test.log"
