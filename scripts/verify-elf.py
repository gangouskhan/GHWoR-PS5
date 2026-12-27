#!/usr/bin/env python3
"""Verify the PS5 ELF, SDK imports and generated function map before shipping."""
from pathlib import Path
import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.getenv("PS5_PAYLOAD_SDK", Path.home() / ".cache/ghwor-ps5/v0.50/ps5-payload-sdk"))


def require(condition, message):
    if not condition:
        raise ValueError(message)


def tool(*args):
    return subprocess.check_output(args, text=True, env=dict(os.environ, LC_ALL="C"))


def load_segments(path):
    data = path.read_bytes()
    require(data[:8] == b"\x7fELF\x02\x01\x01\x09", "Expected little-endian ELF64, FreeBSD ABI")
    kind, machine, _, entry, offset = struct.unpack_from("<HHIQQ", data, 16)
    require((kind, machine) == (3, 62), "Expected x86-64 PIE")
    size, count = struct.unpack_from("<HH", data, 54)
    segments = []
    for i in range(count):
        ptype, flags, pos, start, _, length, memsz, align = struct.unpack_from(
            "<IIQQQQQQ", data, offset + size * i)
        if ptype != 1:
            continue
        require(align >= 0x4000 and not (start | pos) % 0x4000, "Bad PS5 load alignment")
        require(0 < length <= memsz and pos + length <= len(data), "Bad segment size")
        segments.append((start, start + length, flags, data[pos:pos + length]))
    require(any(a <= entry < b and f & 1 for a, b, f, _ in segments), "Entry point is not executable")
    return segments


def dynamic_symbols(path, undefined):
    result = set()
    for line in tool("readelf", "-W", "--dyn-syms", path).splitlines():
        cols = line.split()
        if len(cols) == 8 and cols[4] in (("GLOBAL",) if undefined else ("WEAK", "GLOBAL")):
            if (cols[6] == "UND") == undefined:
                result.add(cols[7])
    return result


def verify_imports(path):
    needed = re.findall(r"\(NEEDED\).*?\[(.*?)\]", tool("readelf", "-Wd", path))
    require({"libSceVideoOut.sprx", "libScePad.sprx"} <= set(needed), "Missing console libraries")
    provided = set()
    for name in needed:
        require(re.fullmatch(r"lib[A-Za-z0-9_]+\.sprx", name), f"Unexpected dependency {name}")
        provided.update(dynamic_symbols(SDK / "target/lib" / name.replace(".sprx", ".so"), False))
    imports = dynamic_symbols(path, True)
    missing = imports - provided
    require(not missing, f"No SDK provider for {sorted(missing)}")
    print(f"{path.name.removesuffix('.partial')} has {len(imports)} required imports from {len(needed)} PS5 libraries")


def verify_cpu_startup(path, symbols):
    # Check the actual linked code. A host archive can bypass -march on the app.
    builtins = {"__cpu_indicator_init", "__udivti3", "__udivmodti4", "__divti3"}
    wanted = (builtins | {"__emutls_get_address"}) & symbols.keys()
    require("__cpu_indicator_init" in wanted, "CPU startup routine missing")
    code = tool("llvm-objdump", "-d", "--disassemble-symbols=" + ",".join(sorted(wanted)), path)
    require("<__cpu_indicator_init>:" in code and re.search(r"\bcpuid\b", code),
            "Could not inspect CPU detection")
    # 0x62 starts EVEX in 64-bit code. Mask instructions may instead use VEX.
    for line in code.splitlines():
        if re.match(r"^\s*[0-9a-f]+:\s+62\s", line) or re.search(r"%k[0-7]\b|%zmm\d+\b", line):
            raise ValueError(f"AVX-512 in startup runtime at {line.strip()}")
    # SDK thread-local storage can use BMI. Only the baseline builtins forbid all VEX.
    for name in builtins & wanted:
        body = code.partition(f"<{name}>:")[2].partition("\n\n")[0]
        require(body.strip() and not re.search(r"^\s*[0-9a-f]+:\s+c[45]\s", body, re.M),
                f"Expected baseline x86-64-v2 code for {name}")

    extraction = path.with_suffix(".archives.tsv").read_text()
    require("libclang_rt.builtins" not in extraction, "Unexpected host compiler runtime")
    providers = {symbol: Path(archive).name for _, archive, symbol in
                 (row.split("\t", 2) for row in extraction.splitlines()[1:])}
    for name in ("__cpu_model", "__divti3", "__udivti3", "__udivmodti4"):
        require(providers.get(name, "").startswith("libgh_ps5_builtins.a("),
                f"Missing PS5 compiler runtime provider for {name}")
    require(providers.get("__emutls_get_address") == "libc.a(emutls.o)",
            "Expected thread-local storage from the PS5 SDK")


def verify_guest(path, segments):
    symbols = {}
    for entry in tool("llvm-nm", "--defined-only", path).splitlines():
        parts = entry.split(maxsplit=2)
        if len(parts) == 3 and re.fullmatch(r"[0-9a-fA-F]+", parts[0]):
            symbols[parts[2]] = int(parts[0], 16)
    verify_cpu_startup(path, symbols)
    # PS5 reports SYSTEM_ILLEGAL_FUNCTION_CALL on the first XMA reopen
    # if vgmstream uses its descriptor duplication optimization.
    bank = tool("llvm-objdump", "-d", "--disassemble-symbols=stdio_open", path)
    require("<stdio_open>:" in bank and not re.search(r"<dup[23]?(?:@[^>]*)?>", bank),
            "Disc bank reopen must use independent buffered file handles")
    print("Verified the linked audio reader does not call dup on reopen")
    # The PS5 native CRT calls exit() on return. The shell closes this title.
    entry = tool("llvm-objdump", "-d", "--disassemble-symbols=main", path)
    require("<main>:" in entry and not re.search(r"\bretq?\s*$", entry, re.M),
            "Native main can return to the CRT exit path")
    metadata = next((s for s in symbols if "11posix_lstatE" in s), None)
    require(metadata and "<__wrap_lstat>" in tool(
        "llvm-objdump", "-d", "--disassemble-symbols=" + metadata, path),
        "libc++ directory checks must use the PS5 data folder handler")
    print("Verified native main stays active and libc++ uses the PS5 folder handler")
    # The PS5 reservation already has an address. RC6 tried hardcoded bases
    # without first asking the allocator where it placed the guest range.
    init = "_ZN3rex6kernel17GuestAddressSpace10InitializeEv"
    require(init in symbols, "Missing guest memory initializer")
    code = tool("llvm-objdump", "-d", "--disassemble-symbols=" + init, path)
    allocation = code.find("23CreateFileMappingHandle")
    lookup = code.find("11MapFileView")
    first_view = code.find("17GuestAddressSpace8MapViews")
    require(0 <= allocation < lookup < first_view and code.count("17GuestAddressSpace8MapViews") == 1,
            "Guest memory must query the PS5 reservation before mapping its views")
    print("Verified the PS5 guest memory reservation lookup in the linked title")
    for marker in (b"PS5 Vulkan pipeline workers started", b"Vulkan pipeline worker {} unavailable",
                   b"Vulkan storage worker unavailable", b"pthread_create failed ("):
        require(any(marker in data for _, _, _, data in segments),
                f"Missing thread startup handling for {marker.decode()}")
    require({"__wrap_pthread_create", "__wrap_pthread_join", "__wrap_pthread_detach",
             "ps5_thread_stacks"} <= symbols.keys(), "Missing PS5 stack management")
    frequency = "_ZN3rex5Clock20GetHostTickFrequencyEv"
    hook = "sub_82180BA0"
    require({frequency, hook, "__imp__" + hook} <= symbols.keys() and
            symbols[hook] != symbols["__imp__" + hook], "Missing PS5 note cursor override")
    clock = tool("llvm-objdump", "-d", "--disassemble-symbols=" + frequency, path)
    require("0x3b9aca00" in clock and not re.search(r"\b(?:call|div)[lq]?\b", clock),
            "PS5 host ticks must use a fixed nanosecond timebase")
    update = tool("llvm-objdump", "-d", "--disassemble-symbols=" + hook, path)
    first = update.find("sub_82190FF0>")
    note = update.find("sub_821918C0>")
    original = update.find("<__imp__sub_82180BA0>")
    require(0 <= first < note < original, "Expected both note checks before player update")
    require("<sub_82180BA0>" in tool("llvm-objdump", "-d",
            "--disassemble-symbols=__imp__sub_821403C8", path), "Player update bypasses PS5 note checks")
    print("Verified the PS5 nanosecond clock and chart checks in the player update")
    required = {"_start", "kPPCImageConfig", "kPPCFuncMappings", "gh_rexgpu_xenos_vulkan",
                "radv_GetInstanceProcAddr", "wsi_CreateDisplayPlaneSurfaceKHR", "wsi_CreateSwapchainKHR",
                "gh_rexhid", "gh_rexapu", "gh_rexkernel", "__imp__XamInputGetState",
                "__start_rexguest", "__stop_rexguest", "_ZN2gh13guitar_moduleEv",
                "__preinit_array_start", "__preinit_array_end", "__init_array_start", "__init_array_end",
                "_ZN2gh19fret_test_requestedEv", "__wrap_scePadInit", "main",
                "_ZN2gh21wait_for_setup_actionEv", "__wrap_lstat",
                "__imp__XamContentCreateEx", "__imp__XamContentClose", "__imp__XamContentCreateEnumerator",
                "__imp__XamUserReadProfileSettings", "__imp__XamUserWriteProfileSettings"}
    require(required <= symbols.keys(), f"Missing symbols {required - symbols.keys()}")
    require(not any((f & 3) == 3 for _, _, f, _ in segments), "Writable code in the application")
    require("libkernel_web" not in tool("readelf", "-Wd", path), "Unexpected payload library")
    require({"sceKernelDebugOutText", "_init_env", "sceUserServiceGetInitialUser",
             "sceUserServiceGetUserName"} <= dynamic_symbols(path, True),
            "Missing native startup imports")
    for hook in ("GHWoRControllerLayoutHook", "GHWoRControllerWhammyHook", "UsbGuitar4poll",
                 "install7prepare", "InstallScreen4show", "iso10XexTitleId", "11ImportSongs",
                 "13BuildDlcIndex", "run_fret_test", "14launch_profile",
                 "15prepare_profile", "20import_rc3_requested"):
        require(any(hook in name for name in symbols), f"Missing hook {hook}")
    require(not any("prepare_fixture" in s or "GhmOfficialTable" in s or "GhvhOfficialTable" in s
                    or "GhshOfficialTable" in s or "GhwtDlcOfficialTable" in s for s in symbols),
            "Unexpected test entry point or supplementary chart data")
    start, end = symbols["__start_rexguest"], symbols["__stop_rexguest"]
    require(any(a <= start < end <= b and f & 1 for a, b, f, _ in segments),
            "Guest code is not executable")
    register = ROOT / "build/port/generated/default/ghwor_register.cpp"
    functions = re.findall(r"registrar->SetFunction\((0x[0-9A-Fa-f]+), (\w+)\);", register.read_text())
    require(len(functions) == 27329, f"Unexpected function count {len(functions)}")
    table = symbols["kPPCFuncMappings"]
    segment = next((item for item in segments if item[0] <= table < item[1]), None)
    require(segment, "No loaded mapping table")
    pos = table - segment[0]
    reloc = {}
    for line in tool("readelf", "-Wr", path).splitlines():
        if "R_X86_64_RELATIVE" in line:
            addr, _, _, value = line.split()
            reloc[int(addr, 16)] = int(value, 16)
    require(symbols["__preinit_array_end"] - symbols["__preinit_array_start"] == 8 and
            symbols["__init_array_end"] > symbols["__init_array_start"], "Missing native constructors")
    for kind in ("preinit", "init"):
        for address in range(symbols[f"__{kind}_array_start"], symbols[f"__{kind}_array_end"], 8):
            target = reloc.get(address)
            require(target is not None and any(a <= target < b and f & 1 for a, b, f, _ in segments),
                    f"Invalid {kind} entry at {address:x}")
    ctors = [reloc[p] for p in range(symbols["__init_array_start"], symbols["__init_array_end"], 8)]
    require(ctors.count(symbols["__cpu_indicator_init"]) == 1 and
            ctors[:2] == [symbols["__cpu_indicator_init"], symbols.get("_ZN12_GLOBAL__N_19cpu_readyEv")],
            "Expected CPU detection followed by its klog checkpoint before C++ initialization")
    print("Verified CPU startup code, PS5 runtime providers and constructor order")
    guest_imports = overrides = 0
    for i, (guest, name) in enumerate(functions):
        actual, = struct.unpack_from("<Q", segment[3], pos + 16 * i)
        ptr = reloc.get(table + 16 * i + 8)
        require(actual == int(guest, 16) and ptr is not None and ptr == symbols.get(name),
                f"Broken mapping at {guest} ({name})")
        if not start <= ptr < end:
            require(any(a <= ptr < b and f & 1 for a, b, f, _ in segments), f"Bad hook {name}")
            if name.startswith("__imp__"):
                guest_imports += 1
            else:
                overrides += 1
    require(struct.unpack_from("<QQ", segment[3], pos + 16 * len(functions)) == (0, 0),
            "Missing end of function map")
    require((guest_imports, overrides) == (304, 6), "Unexpected title override or guest import count")
    print(f"Verified all {len(functions):,} guest mappings including {guest_imports} imports and {overrides} overrides")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--game", action="store_true")
    parser.add_argument("--strip-to", type=Path)
    args = parser.parse_args()
    segments = load_segments(args.elf)
    if args.game:
        verify_guest(args.elf, segments)
    output = args.elf
    if args.strip_to:
        output = args.strip_to
        output.parent.mkdir(parents=True, exist_ok=True)
        temp = output.with_suffix(".elf.partial")
        subprocess.run(["llvm-strip", "--strip-all", "-o", temp, args.elf], check=True)
        require(load_segments(temp) == segments, "Stripping changed a loaded segment")
        verify_imports(temp)
        temp.replace(output)
    else:
        verify_imports(output)
    print(hashlib.sha256(output.read_bytes()).hexdigest(), output.name)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, struct.error, subprocess.CalledProcessError) as error:
        sys.exit(f"ELF verification failed. {error}")
