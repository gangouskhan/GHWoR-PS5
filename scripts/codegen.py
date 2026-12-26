#!/usr/bin/env python3
"""Run the pinned host compiler on the user's original disc executable."""
import argparse
import binascii
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / "build/port"
REX = ROOT / "dependencies/rexglue-sdk/out/linux-amd64/rexglue"


def check_xex(path: Path):
    if not path.is_file():
        raise ValueError(f"Missing disc executable at {path}")
    size = path.stat().st_size
    if size != 10_006_528:
        raise ValueError(f"Expected 10,006,528 bytes in default.xex, found {size:,}")
    crc = binascii.crc32(path.read_bytes())
    if crc != 0x62201F03:
        raise ValueError(f"Expected default.xex CRC32 62201F03, found {crc:08X}. These hooks require the matching disc version.")
    print(f"Verified default.xex, {size:,} bytes, CRC32 {crc:08X}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xex", type=Path, help="Explicit path to a single matching default.xex")
    parser.add_argument("--check-only", action="store_true")
    args = parser.parse_args()
    source = args.xex.resolve()
    check_xex(source)
    if args.check_only:
        return
    if not REX.exists() or not (PORT / "ghwor_manifest.toml").exists():
        raise ValueError("First prepare the SDK, host tool and source as described in README.md")
    # Expose just the executable to codegen, never the user's entire library.
    inputs = PORT / "assets"
    if inputs.exists() or inputs.is_symlink():
        raise ValueError(f"Refusing to replace an existing path at {inputs}")
    inputs.mkdir()
    link = inputs / "default.xex"
    try:
        link.symlink_to(source)
        subprocess.run([REX, "codegen", "ghwor_manifest.toml", "--threads", os.getenv("JOBS", "6")],
                       cwd=PORT, check=True)
    finally:
        if link.is_symlink():
            link.unlink()
        inputs.rmdir()
    generated = PORT / "generated/default"
    for file in ["sources.cmake", "ghwor_init.h", "ghwor_init.cpp", "ghwor_register.cpp"]:
        if not (generated / file).is_file():
            raise ValueError(f"Missing generated output {file}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as e:
        sys.exit(str(e))
