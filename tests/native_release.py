#!/usr/bin/env python3
"""Check the native console release in isolation, without any console or user files."""
from pathlib import Path
import hashlib
import json
import re
import shutil
import struct
import subprocess
import tempfile
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "build/native"
TITLE = "PPSA98683"
ARCHIVE = ROOT / "dist/GHWoR-PS5-Wireless-Guitar-v1.1.2-rc2.zip"


def entry_and_code(path):
    data = path.read_bytes()
    entry, offset = struct.unpack_from("<QQ", data, 24)
    size, count = struct.unpack_from("<HH", data, 54)
    for index in range(count):
        kind, flags, at, start, _, length = struct.unpack_from("<IIQQQQ", data, offset + size * index)
        if kind == 1 and flags & 1 and start <= entry < start + length:
            return entry, start, hashlib.sha256(data[at:at+length]).hexdigest()
    raise AssertionError("Application has no executable entry")


def check_update(z, root, home):
    # Exercise an app-only transfer while player files already exist on the device.
    for name in ("isos/backup.iso", "userdata/legacy/gh2/library.txt", "userdata/legacy/gh3/library.txt",
                 "userdata/Mods/enabled.txt", "userdata/Mods/imported-gh3/mod.toml",
                 "userdata/profiles/12345678/clonehero/scores.txt", "userdata/B13EBABEBABEBABE/41560883/00000001/save",
                 "userdata/profiles/12345678/B13EBABEBABEBABE/41560883/00000001/save",
                 "userdata/profiles/12345678/guitar.cfg", "userdata/guitar.cfg", "userdata/.guitar-offered",
                 "logs/guitar-registration.log", "logs/guitar-reconnect.log",
                 "userdata/profiles/12345678/graphics.txt", "userdata/profiles/12345678/.rc3-imported", "userdata/profiles/11111111/ghwor_options.toml",
                 "userdata/0000000000000000/41560883/00000002/pack/songs.txt",
                 "ghwor.toml", "ghwor_options.toml", "assets/installed", "logs/boot.log"):
        p = home / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(f"fixture {name}")

    def snapshot():
        return {p.relative_to(home): (p.stat().st_ino, p.stat().st_mtime_ns, p.read_bytes())
                for p in home.rglob("*") if p.is_file()}

    before = snapshot()
    source = Path("data/homebrew") / TITLE
    for location in ("data/homebrew", "mnt/ext1/homebrew"):
        title = root / location / TITLE
        title.mkdir(parents=True, exist_ok=True)
        (title / "eboot.bin").write_bytes(b"previous version")
        for clean in (False, True):
            if clean:
                # Move just the previous app aside for a clean reinstall.
                title.rename(title.with_name("previous-app"))
            for member in z.infolist():
                path = Path(member.filename)
                if member.is_dir() or not path.is_relative_to(source):
                    continue
                dest = title / path.relative_to(source)
                dest.parent.mkdir(parents=True, exist_ok=True)
                with z.open(member) as src, dest.open("wb") as out:
                    shutil.copyfileobj(src, out)
            assert (title / "eboot.bin").is_file()
            assert before == snapshot()
            assert not (root / "mnt/ext1/data").exists()
            subprocess.run(["sha256sum", "--quiet", "-c", "SHA256SUMS"], cwd=title, check=True)


def validate():
    # A prerelease label alone does not exclude a game update from RecompStore.
    assert not ARCHIVE.match("GHWoR-PS5-v*-native.zip")
    # The app's platform library also contains local syscall symbols, so
    # inspect dependencies of the actual PS5 audio object before linking.
    refs = subprocess.check_output(["llvm-nm", "--undefined-only",
                                    ROOT / "build/ps5/gh_ps5_banks.o"], text=True)
    names = {line.split()[-1] for line in refs.splitlines() if line.strip()}
    assert {"fopen", "fclose", "fseeko", "fread"} <= names
    assert not names.intersection({"dup", "dup2", "dup3", "fdopen", "fileno"})
    audio = ROOT / "build/ps5/CMakeFiles/recomp_launcher_audio.dir/build/port/launcher/audio_file.cpp.obj"
    refs = subprocess.check_output(["llvm-nm", "--undefined-only", audio], text=True)
    assert "setvbuf" not in refs, "Keep native buffering for multichannel Vorbis reads"
    assert entry_and_code(ROOT / "build/ps5/GHWoR.elf") == entry_and_code(APP / "eboot.elf")
    with tempfile.TemporaryDirectory() as temp, ZipFile(ARCHIVE) as z:
        assert z.testzip() is None
        for member in z.infolist():
            assert ".." not in Path(member.filename).parts
            assert member.filename.startswith("data/homebrew/" + TITLE + "/") or member.filename in {
                "data/ghwor/isos/", "data/ghwor/isos/UPLOAD ISOS HERE"}
            if not member.is_dir():
                # Model a file manager that ignores directory entries.
                z.extract(member, temp)
        title = Path(temp) / "data/homebrew" / TITLE
        home = Path(temp) / "data/ghwor"
        marker = home / "isos/UPLOAD ISOS HERE"
        assert set(home.rglob("*")) == {home / "isos", marker}
        assert marker.stat().st_size == (ROOT / "deploy" / marker.relative_to(temp)).stat().st_size == 0
        param = json.loads((title / "sce_sys/param.json").read_text())
        assert param["titleId"] == TITLE and param["contentVersion"] == "02.002.027"
        assert param["downloadDataSize"] == 0
        assert not any((title / name).exists() for name in ("isos", "assets", "userdata", ".install", "logs"))
        binary = (title / "eboot.bin").read_bytes()
        assert b"[GHWoR] v1.1.1 CPU initialization complete" not in binary
        assert b"Confirm your guitar" not in binary and b"green + orange" not in binary
        assert b"[GHWoR] v1.1.2-rc2 CPU initialization complete" in binary
        assert b"[GHWoR] v1.1.2-rc2 native main reached" in binary
        assert "Guitar Hero: Warriors of Rock - Ultimate Edition (Wireless Guitar RC2)" == param["localizedParameters"]["en-US"]["titleName"]
        assert b"[PS5 build] v1.1.2-rc2 guitar input" in binary
        assert b"GHWoR PS5 v1.1.2-rc2 | %s" in binary
        assert b"Xplorer Xbox 360" in binary and b"Guitar Hero PC/Mac" in binary
        assert b"USB INPUT DENIED" in binary and b"[Fret Test] reports=" in binary
        assert b"sceUsbdInterruptTransfer" in binary and b"usb_fs=" in binary
        for label in (b"guitar-registration.log", b"guitar-registration-previous.log", b"guitar-reconnect.log",
                      b"Xbox 360 wireless", b"Xbox 360 guitar slot=", b"scope=shared", b"assigned_user=",
                      b"guitar.cfg", b"PS5 buttons", b"System HID", b"gameplay pad receiving",
                      b"Guitar Hero P3", b"P3 %04x:%04x", b"whammy_raw=", b"select_seen=",
                      b"reader fallback preferred=", b"failed=%s transfer_error=%d fallback=%d",
                      b"unrecognised HID", b"input=unopened",
                      b"Saved guitar", b"auto restore=", b"gameplay pad reconnected", b"PS5 button preview",
                      b"Connect a guitar", b"other_frets_at_step=", b"observed_max_gap_us", b"usb_poll_mean_us"):
            assert label in binary, label
        assert b"[PS5 stereo]" in binary
        assert b"[PS5 mixed audio]" in binary
        assert b"[PS5 Vorbis]" in binary and b"stream waits" in binary
        assert b"Skipped - unsupported disc" in binary
        for label in (b"Preparing characters", b"Characters already installed", b"Songs already installed",
                      b"legacy_gh2_songlist", b"legacy_gh3_songlist", b"legacy_gha_songlist",
                      b"Disc catalog incomplete.", b"No compatible Aerosmith disc tracklist",
                      b"Guitar Hero Smash Hits", b"gh4_2_songlist", b"Mario Greendale",
                      b"gen/main.hdr", b"gen/main_0.ark", b"fsb_stem", b"enabled.txt"):
            assert label in binary, label
        assert b"This disc has no supported tracklist import." not in binary
        assert b"DualSense frets from green to orange" in binary
        assert b"Direct memory thread stacks at launch" in binary
        assert b"PS5 clock resolution" in binary
        for item in (b"[PS5 FSR1] EASU + RCAS", b"[PS5 frames]", b"[PS5 pacing]", b"graphics.txt",
                     b"queue 1% low over 600 intervals", b"[PS5 pipelines]",
                     b"Hold Options for graphics", b"D-pad to choose", b"Stage 60", b"Performance", b"Original"):
            assert item in binary, item
        for name in ("easu", "rcas"):
            shader = (ROOT / f"build/fsr/{name}.spv").read_bytes()
            assert len(shader) > 1024 and shader in binary
        assert (title / "licenses/amd-fsr1/LICENSE.txt").read_bytes() == (
            ROOT / "dependencies/NativeXRenderer/thirdparty/fsr1/LICENSE.txt").read_bytes()
        for item in ("vgmstream/COPYING", "import-ffmpeg/COPYING.LGPLv2.1", "onyx-arktool/onyx-arktool.cabal"):
            assert (title / "licenses" / item).read_bytes() == (ROOT / "dependencies" / item).read_bytes()
        assert b"[PS5 chart] expired note" in binary and b"[PS5 chart] waiting for note" in binary
        assert b"204:6400=20000,12:20000=60000,608:768=1536" in binary
        assert b"PS5 Vulkan pipeline workers started" in binary
        assert b"Vulkan pipeline worker {} unavailable" in binary
        assert b"Vulkan storage worker unavailable" in binary
        assert b"PS5 guest memory: registered all views in the reserved range" in binary
        assert b"Unable to find a continuous block in the 64bit address space." not in binary
        assert b"Waiting for Cross to retry or Triangle for Fret Test" in binary
        assert b"Reading ISO folder" in binary and b"checking read-only descriptor" in binary
        assert b"Close the app and launch again to retry" not in binary
        assert (title / "licenses/compiler-rt/LICENSE.TXT").read_bytes() == (
            ROOT / "third_party/compiler-rt/LICENSE.TXT").read_bytes()
        for path in (b"isos/", b"assets", b"ghwor.toml", b"userdata/cache", b"logs/boot.log"):
            assert b"/data/ghwor/" + path in binary
        for item in (b"userdata/profiles", b"kernel.profile_root", b"kernel.profile_name", b".rc3-imported"):
            assert item in binary
        for stale in (b"/app0/isos", b"/download0/ghwor", b"/data/homebrew/",
                      b"/mnt/ext1/homebrew/", b".rex_write_check_"):
            assert stale not in binary
        for p in title.rglob("*"):
            if p.is_file():
                data = p.read_bytes()
                assert data == (ROOT / "deploy" / p.relative_to(temp)).read_bytes()
                assert not data.startswith(b"\x7fELF") and bytes(ROOT) not in data
                if b"\0" in data:
                    assert p.relative_to(title).as_posix() in {"eboot.bin", "sce_sys/icon0.png", "sce_module/libc.prx"}
        for p in (title / "eboot.bin", title / "sce_module/libc.prx"):
            report = subprocess.check_output([APP / "ps5-native-tool", "self", "--inspect", "--file", p], text=True)
            assert "integrity: valid" in report
        guide = (title / "README.md").read_text()
        for doc in (guide, (ROOT / "README.md").read_text()):
            for text in (f"/data/homebrew/{TITLE}/", f"/mnt/ext1/homebrew/{TITLE}/", "M.2", "/data/ghwor/isos/",
                         "DualSense controls", "L2", "L1", "R1", "R2", "Open bass note", "Star Power",
                         "Supported guitars", "Xplorer", "1430:4748", "RIFFMASTER", "20th Anniversary", "3651:8610", "3958:5600",
                         "Blueberry Burst", "12ba:0100", "dial 1", "Select", "1430:474c",
                         "USB FS", "USBD", "unrecognised HID", "direct=13",
                         "Quickplay+", "World Tour", "Metallica", "Smash Hits", "Van Halen", "Guitar Hero 5",
                         "Band Hero", "Guitar Hero II | 74", "Legends of Rock | 73", "Aerosmith | 42 | 154",
                         "Smash Hits | 48 | 1", "Mario Greendale",
                         "checks songs and characters separately", "Choose a rocker", "Change Rocker", "available immediately",
                         "Imported characters do not appear when you first create a profile", "player card", "20 starting rockers",
                         "Gustavo Garcia", "v1.1.0", "v1.1.2-rc2", "Connect a guitar", "Saved guitar", "Circle", "reconnect automatically",
                         "guitar-registration.log", "guitar-reconnect.log", "/data/ghwor/userdata/guitar.cfg",
                         "045e:0719", "045e:0291", "OmniPad CE", "PS5 buttons"):
                assert text in doc, text
        for line in (ROOT / "ADDITIONAL-TERMS.md").read_text().splitlines():
            if line.startswith("> Includes code"):
                assert line[2:] in (title / "NOTICES.md").read_text()
        for link in re.findall(r"\]\(([^)]+)\)", (title / "README.md").read_text()):
            if link == "https://github.com/gangouskhan/GHWoR-PS5/issues/new":
                continue
            assert (title / link).is_file(), link
        subprocess.run(["sha256sum", "--quiet", "-c", "SHA256SUMS"], cwd=title, check=True)
        subprocess.run(["sha256sum", "--quiet", "-c", ARCHIVE.name + ".sha256"], cwd=ARCHIVE.parent, check=True)
        check_update(z, Path(temp), home)
    print("Native entry, code, file-only transfer, internal and M.2 app updates, clean reinstalls and hashes verified.")


if __name__ == "__main__":
    validate()
