#!/usr/bin/env bash
# With no arguments use synthetic IDs. Optionally pass per-game library.txt files.
set -euo pipefail
cd "$(dirname "$0")/.."
sdk="$PWD/dependencies/rexglue-sdk"
libs="$sdk/out/linux-amd64"
gen="$PWD/build/port/generated/default"
work=$(mktemp -d "$PWD/build/legacy-scores.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
python3 - "$gen" > "$work/song_tags.inc" <<'PY'
import json, sys
from pathlib import Path
gen = Path(sys.argv[1])
units = json.loads((gen / "codegen.partition.json").read_text())["assignments"]
# Empty tag, lookup, insert, set. Keep the generated calls to the actual hooks.
for symbol in ("822B0C40", "822A96D0", "822A9878", "822A9938"):
    text = (gen / f"ghwor_recomp.{units[symbol]}.cpp").read_text()
    start = text.index(f"DEFINE_REX_FUNC(sub_{symbol}) {{")
    print(text[start:text.index("\n}", start) + 2])
PY
clang++ -std=c++23 -O1 -msse4.1 -fno-char8_t -DREX_PHYSICAL_OFFSET_IN_CODE=0 \
    -Iinclude -I"$work" -I"$gen" -Ibuild/port/src \
    -I"$sdk/src" -I"$sdk/include" -Ibuild/codegen/include \
    -I"$sdk/thirdparty/simde" -I"$sdk/thirdparty/simde/simde" -I"$sdk/thirdparty/tomlplusplus/include" \
    tests/legacy_scores_test.cpp src/profile.cpp build/port/src/{guest_qb,clonehero_scores}.cpp \
    "$sdk/cmake/rexglue_host_alloc_stub.cpp" -L"$libs" -Wl,-rpath,"$libs" \
    -lrexcodegen -lrexapp -lrexkernel -lrexppc -lrexbase -lxxhash -o "$work/test"
home="$work/data/ghwor"
mkdir -p "$home/assets"
for mode in create improve remove restore; do
    for user in 1 2; do
        if ! "$work/test" "$home" "$user" "$mode" "$@" > "$work/runtime.log" 2>&1; then
            tail -n 20 "$work/runtime.log" >&2
            exit 1
        fi
        grep '^Player [12] passed ' "$work/runtime.log"
    done
done
