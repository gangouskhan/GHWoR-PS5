#!/usr/bin/env python3
"""Create the player ZIP from an allowlist in an empty directory, never from a running installation."""
import hashlib
import json
import re
import struct
import subprocess
from pathlib import Path
import shutil
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
DEPS = ROOT / "dependencies"
DIST = ROOT / "dist"
THIRD = DEPS / "runtime/thirdparty"
# RecompStore includes prereleases matching GHWoR-PS5-v*-native.zip.
# Use a separate filename for this manual test build.
NAME = "GHWoR-PS5-Guitar-Reconnect-v1.1.2-rc1.zip"
TITLE = "PPSA98683"
APP_DIR = Path("data/homebrew") / TITLE
ISO_DIR = Path("data/ghwor/isos")
NATIVE = ROOT / "build/native"
BINARIES = {"eboot.bin": b"\x4f\x15\x3d\x1d", "sce_module/libc.prx": b"\x54\x14\xf5\xee",
            "sce_sys/icon0.png": b"\x89PNG\r\n\x1a\n"}
ISO_MARKER = "UPLOAD ISOS HERE"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def publish(stage):
    # Update just the unpacked application. Never copy an existing data tree into a ZIP.
    deploy = ROOT / "deploy"
    for path in (deploy, deploy / "data", deploy / APP_DIR.parent,
                 deploy / ISO_DIR.parent, deploy / ISO_DIR):
        if path.is_symlink():
            raise ValueError(f"Linked output path {path}")
        path.mkdir(exist_ok=True)
    marker = deploy / ISO_DIR / ISO_MARKER
    if marker.is_symlink() or (marker.exists() and (not marker.is_file() or marker.stat().st_size)):
        raise ValueError(f"Unexpected file at {marker}")
    if not marker.exists():
        marker.touch(exist_ok=False)
    dest = deploy / APP_DIR
    if dest.is_symlink():
        raise ValueError(f"Linked application directory {dest}")
    if dest.exists():
        if (not (dest / "SHA256SUMS").is_file() or
                any((dest / p).exists() for p in ("assets", "userdata", ".install", "isos"))):
            raise ValueError(f"Move the existing installation aside before replacing {dest}")
        backup = Path(tempfile.mkdtemp(prefix="previous-package-", dir=ROOT / "build"))
        dest.rename(backup / TITLE)
    stage.rename(dest)


def collect(folder):
    def put(source, relative):
        dest = folder / relative
        dest.parent.mkdir(parents=True, exist_ok=True)
        if source.is_symlink() or not source.is_file():
            raise ValueError(f"Missing or linked release input {source}")
        if str(relative) in BINARIES:
            raw = source.read_bytes()
            if not raw.startswith(BINARIES[str(relative)]) or bytes(ROOT) in raw:
                raise ValueError(f"Incorrect native release input {source.name}")
            if relative == "eboot.bin":
                if b"[GHWoR] v1.1.2-rc1 CPU initialization complete" not in raw:
                    raise ValueError("Missing v1.1.2-rc1 CPU startup checkpoint in eboot.bin")
                if b"PS5 guest memory: registered all views in the reserved range" not in raw:
                    raise ValueError("Missing guest memory reservation fix in eboot.bin")
                if b"PS5 Vulkan pipeline workers started" not in raw:
                    raise ValueError("Missing Vulkan worker startup handling in eboot.bin")
                required = (b"/data/ghwor/isos/", b"/data/ghwor/ghwor.toml", b"/data/ghwor/userdata/cache",
                            b"userdata/profiles", b"kernel.profile_root", b".rc3-imported")
                obsolete = (b"/app0/isos", b"/download0/ghwor", b"/data/homebrew/",
                            b"/mnt/ext1/homebrew/", b".rex_write_check_")
                if not all(p in raw for p in required) or any(p in raw for p in obsolete):
                    raise ValueError("Incorrect storage layout in eboot.bin")
            if source.suffix == ".png" and struct.unpack_from(">II", raw, 16) != (512, 512):
                raise ValueError("A PS5 launcher icon must be 512 by 512")
            if b"/home/" in raw and bytes(Path.home() / "Documents") in raw:
                raise ValueError(f"Local build path in {source.name}")
        else:
            if source.stat().st_size > 2_000_000 or b"\0" in source.read_bytes():
                raise ValueError(f"Unexpected binary in release notices {source}")
        shutil.copy2(source, dest)

    param = ROOT / "app/param.json"
    meta = json.loads(param.read_text())
    if (meta["titleId"] != TITLE or meta["conceptId"] != TITLE[4:] or
            not re.fullmatch(r"UP9000-" + TITLE + r"_00-[A-Z0-9]{16}", meta["contentId"]) or
            meta["contentVersion"] != "02.002.026" or
            not meta["localizedParameters"]["en-US"]["titleName"] or
            meta["applicationCategoryType"] != 0 or meta["downloadDataSize"] != 0):
        raise ValueError("Inconsistent title identity or storage metadata")
    put(param, "sce_sys/param.json")
    for rel in BINARIES:
        put(NATIVE / Path(rel).name, rel)
    for rel in ("eboot.bin", "sce_module/libc.prx"):
        report = subprocess.check_output([NATIVE / "ps5-native-tool", "self", "--inspect",
                                          "--file", folder / rel], text=True)
        if "integrity: valid" not in report:
            raise ValueError(f"Integrity failure for {rel}")
    put(DEPS / "vgmstream/COPYING", "licenses/vgmstream/COPYING")
    put(DEPS / "import-ffmpeg/COPYING.LGPLv2.1", "licenses/import-ffmpeg/COPYING.LGPLv2.1")
    put(DEPS / "onyx-arktool/onyx-arktool.cabal", "licenses/onyx-arktool/onyx-arktool.cabal")
    put(DEPS / "native-app/LICENSE", "licenses/native-app/LICENSE")
    put(DEPS / "native-app/runtime/README.md", "licenses/native-app/runtime.md")
    put(ROOT / "third_party/compiler-rt/LICENSE.TXT", "licenses/compiler-rt/LICENSE.TXT")
    for name in ("LICENSE", "AUTHORS.md", "CONTRIBUTING.md", "ADDITIONAL-TERMS.md", "THIRD_PARTY_NOTICES.md", "NOTICES.md"):
        put(ROOT / name, name)
    for name in ("diagnostic", "guitars", "usb", "video"):
        file = Path(f"docs/{name}.md")
        put(ROOT / file, file)
    readme = (ROOT / "docs/console.md").read_text()
    for link in ("diagnostic", "guitars", "usb", "video"):
        readme = readme.replace(f"]({link}.md)", f"](docs/{link}.md)")
    (folder / "README.md").write_text(readme)
    for name in ("mesa.rst", "zlib.txt"):
        put(ROOT / "licenses" / name, f"licenses/{name}")
    put(DEPS / "NativeXRenderer/thirdparty/fsr1/LICENSE.txt", "licenses/amd-fsr1/LICENSE.txt")
    for dep in ("runtime", "GXNovaLauncher", "NativeXRenderer", "platform-sdk"):
        for name in ("LICENSE", "ADDITIONAL-TERMS.md", "THIRD_PARTY_NOTICES.md"):
            source = DEPS / dep / name
            if source.is_file():
                put(source, f"licenses/{dep}/{name}")
    for dep in ("FFmpeg", "Vulkan-Headers", "VulkanMemoryAllocator", "excrypt", "glslang",
                "imgui", "simde", "spdlog", "tomlplusplus", "xxHash"):
        base = THIRD / dep
        for license_path in base.iterdir():
            if not license_path.name.startswith(("LICENSE", "COPYING", "COPYRIGHT")):
                continue
            for f in ([license_path] if license_path.is_file() else license_path.rglob("*.txt")):
                put(f, Path("licenses") / dep / f.relative_to(base))
    put(THIRD / "libmspack/libmspack/COPYING.LIB", "licenses/libmspack/COPYING.LIB")
    put(DEPS / "platform-sdk/platform/src/regex/COPYRIGHT.musl", "licenses/platform-sdk/COPYRIGHT.musl")
    tlsf = (THIRD / "tlsf/tlsf.h").read_text().splitlines()[:39]
    (folder / "licenses/tlsf.txt").write_text("\n".join(tlsf) + "\n")
    manifest = "".join(f"{digest(p)}  {p.relative_to(folder)}\n"
                       for p in sorted(folder.rglob("*")) if p.is_file())
    (folder / "SHA256SUMS").write_text(manifest)


def package():
    (ROOT / "build").mkdir(exist_ok=True)
    DIST.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as work:
        stage = Path(work) / APP_DIR
        collect(stage)
        # File-only uploads need a zero-byte entry to carry this directory.
        inbox = Path(work) / ISO_DIR
        inbox.mkdir(parents=True)
        marker = (ISO_DIR / ISO_MARKER).as_posix()
        (Path(work) / marker).touch()
        archive = Path(work) / NAME
        with ZipFile(archive, "w", compression=ZIP_DEFLATED, compresslevel=7) as z:
            z.mkdir(f"{ISO_DIR}/")
            for p in sorted((Path(work) / "data").rglob("*")):
                if p.is_file():
                    z.write(p, p.relative_to(work))
        with ZipFile(archive) as z:
            required = {f"{APP_DIR}/{name}" for name in (*BINARIES, "sce_sys/param.json", "SHA256SUMS")}
            required.update((f"{ISO_DIR}/", marker))
            if z.testzip() or not required.issubset(z.namelist()) or len(set(z.namelist())) != len(z.namelist()):
                raise ValueError("Failed ZIP verification")
            if z.namelist().count(marker) != 1 or z.getinfo(marker).file_size != 0:
                raise ValueError("Missing or nonempty ISO folder marker")
            for name in z.namelist():
                p = Path(name)
                if p.suffix.lower() in {".elf", ".iso", ".xex", ".xen", ".7z", ".sng", ".fsb", ".wav", ".ogg", ".mp3", ".mogg", ".mid", ".ark", ".hdr", ".xma"}:
                    raise ValueError(f"Game data found in archive {name}")
                if name not in (f"{ISO_DIR}/", marker) and (
                        not p.is_relative_to(APP_DIR) or {"isos", "assets", "userdata", ".install", "logs"} & set(p.parts)):
                    raise ValueError(f"Unexpected player files {name}")
                if not name.endswith("/") and hashlib.sha256(z.read(name)).hexdigest() != digest(Path(work) / name):
                    raise ValueError(f"Archive mismatch {name}")
        publish(stage)
        archive.replace(DIST / NAME)
        (DIST / f"{NAME}.sha256").write_text(f"{digest(DIST / NAME)}  {NAME}\n")
    print(f"Verified {DIST / NAME} with the empty {marker} file and no player data.")


if __name__ == "__main__":
    package()
