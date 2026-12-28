# GHWoR for PS5

This homebrew adaptation adds PS5 startup, disc setup, song and character imports, input, display, audio and build tooling. The port code is offered under GPL version 3, with upstream permissions and terms retained for the respective projects. The original game, its recompiled executable and its assets remain separate from the source license. The [v1.1.0 Xplorer test source](https://github.com/gangouskhan/GHWoR-PS5/tree/codex/xplorer-support) includes BUILDING.md with the build instructions. The [port repository](https://github.com/gangouskhan/GHWoR-PS5) also hosts stable releases. The player package contains native recompiled title code. It omits the original disc executable, game assets and song packs. Use your own discs. Keep installed data and saves private.

Includes code from GHWoR: Ultimate Edition, Copyright (c) 2026 Gustavo Garcia and the GHWoR: Ultimate Edition contributors (see AUTHORS.md): https://github.com/ElGuslml/GHWoR-Ultimate-Edition

Includes code from GXNova Launcher, Copyright (c) 2026 Gustavo Garcia and the GXNova Launcher contributors: https://github.com/ElGuslml/GXNovaLauncher

Includes code from NativeXRenderer, Copyright (c) 2026 Gustavo Garcia and the NativeXRenderer contributors: https://github.com/ElGuslml/NativeXRenderer

The executable uses [ReXGlue](https://github.com/ElGuslml/rexglue-sdk) and its [Prospero port](https://github.com/renan-marcel/rexglue-sdk-ps5), the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) and [platform library](https://github.com/mihawk-99/PS5_PayloadSDK), [Mesa RADV](https://github.com/mihawk-99/PS5_Mesa) and zlib. The PS5 port uses NativeXRenderer declarations for optional feature queries. The Xenos Vulkan driver handles rendering.

The Vulkan upscaler uses [AMD FidelityFX Super Resolution 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR), Copyright (c) 2021 Advanced Micro Devices, Inc. The build compiles the AMD headers supplied with NativeXRenderer. The player package includes the MIT license in `licenses/amd-fsr1/LICENSE.txt`.

The CPU detection and 128-bit division routines come from [LLVM compiler-rt](https://github.com/llvm/llvm-project/tree/0d261d1ca552c95a8f007e061c787ac7132fbcbc/compiler-rt/lib/builtins). The port builds these unmodified sources for PS5 under Apache-2.0 WITH LLVM-exception. The player package includes the license in `licenses/compiler-rt/LICENSE.TXT`. The source package includes it in `third_party/compiler-rt/LICENSE.TXT`.

See the included licenses and third-party notices. The upstream notices also cover some desktop dependencies absent from the PS5 build.

The native startup code and clean-room runtime module are from [PS5 Native App Boilerplate](https://github.com/drakmor/ps5-native-app-boilerplate/tree/dd44bbdc75437332ed22e3ba95126733419ef25a), Copyright (C) 2026 BlackBearReloaded, licensed under GPL-3.0-or-later. The program builds the runtime from the same revision. See the [runtime source](https://github.com/drakmor/ps5-native-app-boilerplate/tree/dd44bbdc75437332ed22e3ba95126733419ef25a/tooling/native) and the included licenses.

## Wired Xplorer test

The 27 December 2026 test build adds the wired RedOctane Xbox 360 Xplorer to USB discovery, input decoding, Fret Test and the ReXGlue driver. Thanks to the PS5 hardware tester for confirming the controls and to [PlasticBand](https://github.com/TheNathannator/PlasticBand) for documenting guitar reports.

## Changes for the PS5 release

PS5 port by [gangouskhan](https://github.com/gangouskhan/GHWoR-PS5), 26–27 December 2026. The patches in the matching source archive identify each changed file and the exact edits. They apply to staged copies. The original project retains its copyright notices.

- GHWoR: Ultimate Edition 2.2.0 — `src/startup.cpp`, `src/ghwor_app.h`, `src/lighting_job.cpp`, `src/clonehero_songs.cpp`, `src/clonehero_audio.cpp`, `src/clonehero_audio.h`, `src/qb_script.cpp`, `src/clonehero_scores.cpp`, `src/player_choices.cpp`, `src/thread_waits.cpp` and `src/song_clock.cpp` provide the points of integration for console startup, portability, per-user progress and timing.
- GXNova Launcher — `include/gh/iso.h` and `src/iso.cpp` adapt its ISO reader. The build patches staged copies of `audio_file.cpp`, `texts.cpp` and `gxnova_mode.h`. The tracklist build script `scripts/stage_tracks.py` adapts `song_import.cpp`, `gh_formats.cpp`, `qb_script.cpp` and `dlc_index.cpp` for the console.
- The port also uses GXNova’s hair, cloth and stage routines. The staging scripts `stage_characters.py` and `stage_midi.py` select parts of `character_import.cpp`, `xenos_tex.cpp` and `clonehero_import.cpp` for the console.
- The ReXGlue, Linux build and platform patches adapt module linking, filesystem and memory handling, graphics, clocks and thread startup. The PS5 app uses Xenos Vulkan, with a separate FSR 1 presentation pass.

## Older disc formats and audio

- The [Onyx Music Game Toolkit](https://github.com/mtolly/onyx/tree/20261111) by Michael Tolly (onyxite) and contributors supplies [Onyx ArkTool](https://github.com/mtolly/onyx/tree/20261111/haskell/packages/onyx-arktool), by xorloser and onyxite, under GPL v3. This port uses its archive reader. Onyx also helped check the retail GH II catalog and mix settings.
- [vgmstream](https://github.com/vgmstream/vgmstream/tree/d9875b1fff307e4759dfb85e49e3d5e6fb196f7c) provides the bank reader and audio interface. This build selects only FMOD banks and disables the descriptor duplication optimization in a staged copy of `base/streamfile_stdio.c`. Its copyright and license notices are in `licenses/vgmstream/COPYING` in the native ZIP.
- The private disc decoder uses [FFmpeg 7.1.2](https://ffmpeg.org/releases/ffmpeg-7.1.2.tar.xz), built with WAV and XMA support. Its LGPL v2.1 terms are in `licenses/import-ffmpeg/COPYING.LGPLv2.1`. The source archive contains the configuration and link steps.
- Thanks to [TheNathannator’s chart format reference](https://thenathannator.github.io/GuitarGame_ChartFormats/Implementation-Specific/Guitar-Hero-1-and-2/MIDI-Tracks/Guitar/), [Onyx’s Neversoft import documentation and code](https://github.com/mtolly/onyx/blob/033b4be7a26c967de28119cc5ebfb0733d4e112d/haskell/packages/onyx-lib/src/Onyx/Import/Neversoft.hs), [SightRead](https://github.com/GenericMadScientist/SightRead) and [CHOpt](https://github.com/GenericMadScientist/CHOpt) for chart format and gameplay references.
