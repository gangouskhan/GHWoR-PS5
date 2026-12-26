#!/usr/bin/env bash
# Run the same two guest lookups used by the game against synthetic note slots.
set -euo pipefail
cd "$(dirname "$0")/.."
sdk="$PWD/dependencies/runtime"
libs="$PWD/dependencies/rexglue-sdk/out/linux-amd64"
gen="$PWD/build/port/generated/default"
work=$(mktemp -d "$PWD/build/ps5-song-test.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
python3 - "$gen" > "$work/lookups.inc" <<'PY'
import json, sys
from pathlib import Path
gen = Path(sys.argv[1])
units = json.loads((gen/'codegen.partition.json').read_text())['assignments']
for symbol in ['82190FF0', '821918C0']:
    text = (gen / f'ghwor_recomp.{units[symbol]}.cpp').read_text()
    start = text.index(f'DEFINE_REX_FUNC(sub_{symbol}) {{')
    print(text[start:text.index('\n}', start)+2])
PY
clang++ -std=c++23 -O1 -msse4.1 -fno-char8_t -DNDEBUG -DREX_PHYSICAL_OFFSET_IN_CODE=1 \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$work" -I"$sdk/include" -Ibuild/codegen/include -I"$gen" -Ibuild/port/src \
    -I"$sdk/thirdparty/simde" -I"$sdk/thirdparty/simde/simde" -I"$sdk/thirdparty/tomlplusplus/include" \
    src/ps5_song.cpp build/port/src/guest_qb.cpp tests/ps5_song_test.cpp \
    -L"$libs" -Wl,-rpath,"$libs" -lrexppc -lrexbase -o "$work/test"
"$work/test"
