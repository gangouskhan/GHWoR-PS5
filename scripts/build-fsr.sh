#!/usr/bin/env bash
# Build and validate AMD FSR 1 ahead of time. No shader compiler on the console.
set -euo pipefail
cd "$(dirname "$0")/.."
dest="${1:-build/fsr}"
mkdir -p "$dest"
amd=dependencies/NativeXRenderer/thirdparty/fsr1
for pass in easu rcas; do
    glslc --target-env=vulkan1.0 -O -D"${pass^^}"=1 -I"$amd" shaders/ps5_fsr.frag -o "$dest/$pass.spv"
    spirv-val --target-env vulkan1.0 "$dest/$pass.spv"
done
python3 - "$dest" <<'PY'
from pathlib import Path
import struct, sys
root = Path(sys.argv[1])
out = root/'gh_fsr_spirv.h'
body = '#pragma once\n#include <cstdint>\nnamespace gh::fsr {\n'
for name in ['easu','rcas']:
    blob=(root/(name+'.spv')).read_bytes()
    body += 'inline constexpr uint32_t '+name+'[] = {\n'
    body += ''.join(f'0x{w:08x},' for w, in struct.iter_unpack('<I',blob))+'\n};\n'
body += '}\n'
if not out.exists() or out.read_text()!=body:
    out.write_text(body)
PY
