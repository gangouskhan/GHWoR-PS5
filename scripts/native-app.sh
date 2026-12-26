#!/usr/bin/env bash
# Build and inspect a native homebrew app with the public template's toolchain.
set -euo pipefail
cd "$(dirname "$0")/.."
sdk=${PS5_PAYLOAD_SDK:-"$HOME/.cache/ghwor-ps5/v0.50/ps5-payload-sdk"}
work=build/native
tool=$work/ps5-native-tool
input=build/ps5/GHWoR.elf
scripts/verify-elf.py "$input" --game
(cd "$work" && sha256sum --quiet -c ../../dependencies/native-app/runtime/libc.prx.sha256)
"$tool" link --in "$input" --out "$work/eboot.elf" --stub-dir "$sdk/target/lib" \
    --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf
"$tool" self --sign --in "$work/eboot.elf" --out "$work/eboot.bin" --magic 0x1D3D154F
"$tool" self --inspect --file "$work/eboot.bin"
rsvg-convert app/icon.svg -o "$work/icon0.png"
bash dependencies/native-app/tools/validate-assets.sh "$work"
