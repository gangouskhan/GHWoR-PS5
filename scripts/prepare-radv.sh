#!/usr/bin/env bash
# Keep Mesa's C11 threads private to Mesa. The SDK also exports C11 threads
# and it need not have the same mutex layout. Rename definitions *and* uses.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
llvm-nm --defined-only --extern-only "${1:?Path to PS5 RADV archive}" |
  awk '$2=="T" && $3 ~ /^(mtx_|cnd_|thrd_|tss_|call_once$)/ {print $3, "gh_mesa_"$3}' >build/radv-names
if [[ -s build/radv-names ]]; then
    llvm-objcopy --redefine-syms=build/radv-names "$1" build/radv.a
else
    cp "$1" build/radv.a
fi
