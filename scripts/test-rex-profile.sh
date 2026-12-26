#!/usr/bin/env bash
# The codegen build includes the Linux headless runtime for this integration test.
set -euo pipefail
cd "$(dirname "$0")/.."
sdk="$PWD/dependencies/rexglue-sdk"
libs="$sdk/out/linux-amd64"
if [[ ! -s $libs/librexcodegen.a || ! -f build/codegen/include/rex/version.h ]]; then
    echo "Run scripts/bootstrap.sh codegen for the Linux runtime first." >&2
    exit 1
fi
work=$(mktemp -d "$PWD/build/profile-test.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
clang++ -std=c++23 -msse4.1 -fno-char8_t -DREX_PHYSICAL_OFFSET_IN_CODE=0 \
  -Iinclude -I"$sdk/src" -I"$sdk/include" -Ibuild/codegen/include \
  -I"$sdk/thirdparty/simde" -I"$sdk/thirdparty/simde/simde" \
  -I"$sdk/thirdparty/tomlplusplus/include" \
  tests/rex_profile_test.cpp src/profile.cpp "$sdk/cmake/rexglue_host_alloc_stub.cpp" \
  -L"$libs" -Wl,-rpath,"$libs" -lrexcodegen -lrexapp -lrexkernel -lrexppc -lrexbase -lxxhash \
  -o "$work/test"
home="$work/data/ghwor"
mkdir -p "$home/assets" "$home/userdata/0000000000000000/41560883/00000002/shared-pack"
for mode in create reopen; do
    for user in 1 2; do
        "$work/test" "$home" "$user" "$mode"
    done
done
