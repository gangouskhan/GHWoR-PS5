#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
p="$PWD/dependencies/platform-sdk/platform"
work=$(mktemp -d "$PWD/build/ps5-stack-test.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
for file in src/threads src/placement src/cxa tests/host_kernel; do
    clang -std=gnu11 -O1 -ffunction-sections -fdata-sections -pthread -I"$p/include" -I"$p/src" \
        -c "$p/$file.c" -o "$work/${file##*/}.o"
done
clang++ -std=c++23 -O1 -pthread -I"$p/tests" tests/ps5_stack_test.cpp "$work"/*.o \
    -Wl,--gc-sections,--wrap=pthread_create,--wrap=pthread_join,--wrap=pthread_detach \
    -Wl,--wrap=pthread_attr_setstack -o "$work/test"
"$work/test"
