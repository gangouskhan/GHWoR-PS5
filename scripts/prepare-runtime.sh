#!/usr/bin/env bash
# Combine GHWoR's SDK with only the applicable platform changes from the PS5 fork.
set -euo pipefail
cd "$(dirname "$0")/../dependencies"
if [[ -e runtime ]]; then
    echo 'dependencies/runtime already exists. Move it aside to generate a new SDK.' >&2
    exit 1
fi
git clone -q --no-local --no-checkout rexglue-sdk runtime
git -C runtime checkout -q --detach 31c6649f311f77e6ab456992d7ecaaac42e32109
for dep in rexglue-sdk/thirdparty/*/.git; do
    rel=$(dirname "${dep#rexglue-sdk/}")
    rmdir "runtime/$rel"
    ln -s "../../rexglue-sdk/$rel" "runtime/$rel"
done
p=2423a30dbd208b16d97d3c10e14ba0dbdc523fc5
git -C ps5-rex diff "$p^" "$p" -- . ':!tests/**' ':!src/gpu/xenos/vulkan/command_processor.*' |
    git -C runtime apply --index
for patch in ../patches/runtime-*.patch; do
    if [[ -f $patch ]]; then git -C runtime apply "$(realpath "$patch")"; fi
done
