#!/usr/bin/env bash
# Run the PS5 upscaler offscreen on a host Vulkan device, with synthetic input.
set -euo pipefail
cd "$(dirname "$0")/.."
sdk=dependencies/runtime
work=$(mktemp -d "$PWD/build/ps5-fsr.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
scripts/build-fsr.sh "$work"
clang++ -std=c++23 -O2 -Iinclude -I"$work" -I"$sdk/thirdparty/Vulkan-Headers/include" \
    -I"$sdk/src/gpu/xenos/host/shaders/vulkan_spirv" -I"$sdk/include" -Ibuild/ps5/rex/include \
    tests/ps5_fsr_test.cpp -lvulkan -o "$work/test"
"$work/test"
