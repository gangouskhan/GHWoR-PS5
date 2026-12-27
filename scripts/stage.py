#!/usr/bin/env python3
"""Prepare the supplied GHWoR 2.2.0 files in a private build tree. Never copy disc data."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile
import filecmp
from stage_tracks import stage_tracks
from stage_characters import stage_characters
from stage_midi import stage_midi

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "port"


def stage_files(src: Path, out: Path) -> None:
    src = src.resolve()
    if src == OUT or not (src / "ghwor_manifest.toml").is_file():
        raise SystemExit("Pass the GHWoR source directory containing ghwor_manifest.toml")
    if not (ROOT / "dependencies/runtime/include/rex/platform.h").is_file():
        raise SystemExit("First run scripts/bootstrap.sh")
    if '#define RECOMP_VERSION_STR "2.2.0"' not in (src / "res/version.h").read_text():
        raise SystemExit("These patches require GHWoR Ultimate Edition 2.2.0")
    for folder in ["src", "hooks"]:
        shutil.copytree(src / folder, out / folder)
    for file in ["launcher/game.cpp", "launcher/game.h", "launcher/dlc_disc_names.h",
                 "res/version.h", "ghwor_manifest.toml", "ghwor_functions.toml",
                 "ghwor_functions_auto.toml", "ADDITIONAL-TERMS.md", "AUTHORS.md",
                 "LICENSE", "THIRD_PARTY_NOTICES.md"]:
        (out / file).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src / file, out / file)
    launcher = ROOT / "dependencies/GXNovaLauncher"
    for file in ["src/core/texts.cpp", "modules/guitar_hero/audio_file.cpp", "include/gxnova_mode.h"]:
        shutil.copy2(launcher / file, out / "launcher")
    for patch in sorted((ROOT / "patches").glob("game-*.patch")):
        subprocess.run(["patch", "--batch", "--fuzz=0", "-p1", "-i", patch], cwd=out, check=True)
    stage_tracks(launcher, out)
    stage_characters(launcher, out)
    stage_midi(launcher, out)


def stage(src: Path) -> None:
    # Patch a fresh copy first. Preserve the timestamps of unchanged outputs
    # so an incremental build won't recompile the title or invalidate its PCH.
    OUT.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=OUT.parent) as directory:
        temp = Path(directory)
        stage_files(src, temp)
        for file in temp.rglob("*"):
            if file.is_file():
                dest = OUT / file.relative_to(temp)
                dest.parent.mkdir(exist_ok=True, parents=True)
                if not dest.is_file() or not filecmp.cmp(file, dest, shallow=False):
                    shutil.copy(file, dest)
    (OUT / "thirdparty").mkdir(exist_ok=True)
    sdk = OUT / "thirdparty/rexglue-sdk"
    if not sdk.exists():
        sdk.symlink_to(ROOT / "dependencies/runtime", target_is_directory=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    stage(parser.parse_args().source)
