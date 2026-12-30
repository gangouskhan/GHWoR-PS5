# Building GHWoR for PS5

The regular build uses previously generated code and never opens a disc, archive or installed game folder. On the PS5, Disc Setup scans only `/data/ghwor/isos/`. The game stores its settings, installed assets, saves, logs and shader caches under `/data/ghwor/`. No file manager service is required. Run from the project root.

```sh
JOBS=6 ./scripts/build.sh
(cd dist && sha256sum -c GHWoR-PS5-Guitar-Reconnect-v1.1.2-rc1.zip.sha256)
(cd deploy/data/homebrew/PPSA98683 && sha256sum -c --quiet SHA256SUMS)
```

## Developer setup on a fresh checkout

The player package for this build is `dist/GHWoR-PS5-Guitar-Reconnect-v1.1.2-rc1.zip`. The first source build needs the original 2.2.0 source tree and either existing ReXGlue output under `build/port/generated/default` or a matching developer-supplied `default.xex` to generate it. The code generator checks the 10,006,528-byte executable against CRC32 `62201F03`. Run the following once if you need to generate the title code.

```sh
export GH_SOURCE="/path/to/GHWoR-Ultimate-Edition-2.2.0"
export PS5_RADV="/path/to/libvulkan_radeon.ps5.a"
export PS5_ZLIB="/path/to/ps5/libz.a"
./scripts/bootstrap.sh codegen
./scripts/stage.py "$GH_SOURCE"
./scripts/codegen.py /path/to/default.xex
./scripts/build.sh
```

Linux requirements include Git, Clang/LLVM with lld, a C++23 host standard library, CMake 3.25 or newer, Ninja, make, Python 3.11 or newer, GNU binutils, patch, curl, wget, unzip, rsvg-convert, glslc, spirv-val, rsync, the FFmpeg development packages for libavcodec, libavformat and libavutil, and the development libraries for the host ReXGlue and SDL build. The first release used Clang 23 and CMake 4.4.4. The bootstrap fetches open-source tools and dependencies only. Generated title code, libraries and local disc files are ignored by Git.

The full game and runtime targets require PS5 static builds of RADV with the VideoOut presentation backend and zlib. Set `PS5_RADV` and `PS5_ZLIB` to the PS5 archive files. The tested Mesa revision was [7b59ef27](https://github.com/mihawk-99/PS5_Mesa/commit/7b59ef27c1b09b9671bc4153c41940c3155c3af2) with zlib 1.3.2. See the [PS5 Vulkan project](https://github.com/mihawk-99/PS5_Vulkan) for the graphics backend.

The [bootstrap script](scripts/bootstrap.sh) installs [PS5 Payload SDK v0.50](https://github.com/ps5-payload-dev/sdk/releases/tag/v0.50) in a private cache at `~/.cache/ghwor-ps5/v0.50` and aligns the machine context header with the [platform library](https://github.com/mihawk-99/PS5_PayloadSDK). A custom `PS5_PAYLOAD_SDK` must include libc++, compatible headers and wrappers in a path with no spaces. The build leaves custom SDKs unchanged.

## How the port is assembled

- [stage.py](scripts/stage.py) applies the PS5 changes to a copy of the [2.2.0 source](https://github.com/ElGuslml/GHWoR-Ultimate-Edition/releases/tag/v2.2.0) under `build/port`. It retains the in-game settings and GHWoR hooks. Console-specific [thread waits](docs/waits.md) replace Windows-only waits.
- [prepare-runtime.sh](scripts/prepare-runtime.sh) combines the release's [ReXGlue revision](https://github.com/ElGuslml/rexglue-sdk/commit/31c6649f311f77e6ab456992d7ecaaac42e32109) with [Prospero platform support](https://github.com/renan-marcel/rexglue-sdk-ps5/commit/2423a30dbd208b16d97d3c10e14ba0dbdc523fc5) and [local changes](patches/runtime-ps5.patch) for static modules and graphics. The Linux code generator remains separate.
- [codegen.py](scripts/codegen.py) checks the local executable and runs the game's manifest, including its hook definitions. [CMake](cmake/Runtime.cmake) compiles the generated functions, original title code, console entry point and platform drivers into one ELF.
- [verify-elf.py](scripts/verify-elf.py) checks the PS5 ABI and load alignment, resolves required imports against the SDK stubs, and checks all 27,329 guest addresses against their linked relocations, including 304 imports and six direct function overrides. It checks the native app CRT and constructor arrays before conversion.

- [stage_tracks.py](scripts/stage_tracks.py) selects the disc converter and library indexer from GXNova. The [installer](src/installer.cpp) opens ISOs read-only, streams base files to a temporary directory, validates before publishing, and stages optional song packs separately. The [progress screen](docs/display-installer.md) hands the display to the game after installation. Supplemental export-pack corrections are omitted.
- [stage_characters.py](scripts/stage_characters.py) and [stage_midi.py](scripts/stage_midi.py) select the GXNova model, timing and note writers. The PS5 converts songs and characters independently and publishes each completed folder with a rename. It reads the GH II retail catalog through Onyx ArkTool. The early song libraries use Ultimate Edition’s existing file provider and per-profile score hooks.
- [prepare-media.sh](scripts/prepare-media.sh) verifies the Onyx sources and FFmpeg 7.1.2 archive. [build-media.sh](scripts/build-media.sh) cross-compiles a private XMA decoder for vgmstream. [Media.cmake](cmake/Media.cmake) keeps these symbols separate from the game runtime’s own FFmpeg during the PS5 link. The bank reader reopens files with buffered `fopen` because native PS5 apps reject `dup`. The Linux regression test stops on any direct `dup` call from the reader. The release checks inspect both the PS5 audio object and the linked reader. The player needs no desktop tools.
- [native-app.sh](scripts/native-app.sh) builds the application with the [public native app toolchain](https://github.com/drakmor/ps5-native-app-boilerplate/tree/dd44bbdc75437332ed22e3ba95126733419ef25a). The runtime module is rebuilt from source and checked against the upstream checksum. Only the native application is shipped.
- [package.py](scripts/package.py) builds the player ZIP in a fresh directory from an explicit file list. It checks file hashes and verifies that the only entry under `data/ghwor/isos/` is the zero-byte file `UPLOAD ISOS HERE`. This keeps the folder visible to upload tools. The unpacked application and ISO marker appear separately under `deploy/data/`. Existing local ISOs are never included in the ZIP.

## Disc Setup performance

The PS5 verifies the WoR executable and streams the base files into staging. Code generation runs on the build host. During each song or character pass, the [disc adapter](src/tracklists.cpp) keeps a read-only ISO descriptor open. Positional reads let independent files share it without sharing a seek position.

For World Tour, Metallica, Smash Hits, Van Halen, GH5 and Band Hero, [two workers](include/gh/song_jobs.h) prepare the current song's independent audio files alongside the chart and animations. The installer owns the shared animation caches, track order and Quickplay+ index. It waits for each song before updating progress, and drains pending work before removing a failed staging folder. Files larger than 64 MiB in the disc's audio bank set select serial conversion. If a worker cannot start, the importer uses the available workers or continues serially. GH II, GH III and Aerosmith retain their separate conversion path.

[Bulk output](include/gh/import_io.h) uses descriptor writes of up to 8 MiB. The [platform SDK file tests](https://github.com/mihawk-99/PS5_PayloadSDK/blob/88d6e41ec7ee7e76d871ff14cd78b5cc4c8e5989/platform/docs/PROBE.md#files) found that write size and sustained load both mattered in another native title. For measurements on this app, check `/data/ghwor/logs/boot.log` after an import. Each completed phase logs `elapsed_ms`. Base and song imports also log `bulk_bytes` and time inside the bulk writes as `write_ms`. Conversion can overlap those writes. Character conversion has its own elapsed time.

## GH II playback

[The GH II reader](src/gh2_stream.cpp) starts one decoder on the first full song bank open. The two gameplay banks share the original interleaved samples. Previews keep a separate reader. The library holds a weak reference, and closing the last gameplay reader joins the worker. The 64 blocks of 8,192 frames occupy at most 12 MiB for six channels, plus 192 KiB for the decode buffer. The worker fills up to 16 blocks ahead. A seek beyond the retained data repositions the decoder. The original synchronous reader remains available if worker creation fails.

## Tests

```sh
./scripts/build.sh check     # Standalone diagnostic
./scripts/build.sh runtime   # Runtime and diagnostic
ctest --test-dir build/tests --output-on-failure
./scripts/test-ps5-fsr.sh    # Optional offscreen test with a local Vulkan device
```

The [import I/O test](tests/import_io_test.cpp) checks bounded parallelism, serial fallback, worker failure and reuse, concurrent reads and truncation. On Linux it also injects short transfers, interruptions, a full device and a failed close.

The guitar registration test uses a simulated clock, PS5 users, standard and special controller ports and USB input. It exercises registration, cancellation, settings, reconnects, report privacy and the handoff to the ReXGlue driver. The USB tests check the 12 PS4 and PS5 USB IDs, the wired Xplorer, the shared Guitar Hero P3 ID (`12ba:0100`) and the PC/Mac receiver (`1430:474c`). They cover every saved USB method, failed device opens, unusable input, short startup timeouts and the handoff between USB and a verified PS5 instrument. The P3 tests cover the 27-byte report on several endpoint sizes, short transfers, recovery, access errors and each input method. They cannot verify real console permissions or precise input timing.

The full build runs 25 host tests covering PS5 output buffer reuse, stereo levels, frame statistics, deferred Vulkan binding and recovery after pipeline failure, graphics selection, the PS5 clock, compiler runtime, folder metadata, per-user profiles and optional RC3 save import, the ISO reader, first-run setup and index merging, the setup display, startup with and without a DualSense, the Fret Test shortcut, guitar decoding, USB descriptors and transport, video buffers, Fret Test and simultaneous receivers with hotplug. Synthetic files exercise GH II MIDI and GH III-era chart conversion, character staging, audio bank selection, split multichannel reads, concurrent GH II readers, delayed input, rewinds and seeks after EOF, missing and incomplete discs, independent upgrades, repeat launches, deduplication and recovery after a failed index update. With the Linux codegen libraries available, [the runtime integration test](scripts/test-rex-profile.sh) also creates and reopens the same save slot from four separate processes with two simulated PS5 user IDs and one shared song pack. The [imported score test](scripts/test-legacy-scores.sh) checks per-user best scores and stars across restarts, removal and reimport. It accepts optional paths to locally converted `library.txt` files. The [song test](scripts/test-ps5-song.sh) runs the two generated note lookups on synthetic slots and reproduces the RC8 failure. It checks cursor recovery, retry, a fresh chart and the end marker. The [stack test](scripts/test-ps5-stacks.sh) checks the actual platform wrapper with 16 simulated game threads and two graphics workers, including fallback and cleanup. The [memory test](scripts/test-ps5-memory.sh) runs the PS5 memory backend and guest heaps on Linux with simulated platform allocation calls. It exercises all nine views, partial allocation failures, cleanup and restart. The separate [native release check](tests/native_release.py) verifies the converted entry point, code segment, application files, file-only uploads, preservation of existing saves during updates and checksums in a temporary directory. The automated tests use synthetic disc fixtures. Keep ISO images and generated code outside the source tree.

[Notices and attribution](NOTICES.md) · [GPL v3](LICENSE) · [Additional terms](ADDITIONAL-TERMS.md) · [Authors](AUTHORS.md)
