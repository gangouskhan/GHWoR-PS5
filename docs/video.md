# PS5 display

## Game output and timing

The launcher and the game use different display paths. Disc Setup releases its 1080p VideoOut buffers before the Xenos Vulkan renderer starts. In the game, the 1280 × 720 picture goes through either the original bilinear filter or [AMD FSR 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR). The PS5 ports of [Prototype](https://github.com/ChaosTheory1075/proto-ps5) and [Saints Row](https://github.com/ChaosTheory1075/sr-ps5) also offer FSR 1. The port scales each axis by 2× at 1440p, or by 1.5× at 1080p. No extra frames are generated.

The first pass uses AMD's edge-adaptive spatial upsampling (EASU) on the completed frame. The second pass applies robust contrast-adaptive sharpening (RCAS) with denoising at one stop below maximum. It runs in the existing swapchain draw. The two passes use the same command buffer and the same submission fence. Three RGBA8 scratch images require about 42 MiB at 1440p or 24 MiB at 1080p before alignment. Unusual output rectangles and failed FSR allocations retain the standard filter.

When display following is enabled, the guest timer uses the nominal rate of the selected Vulkan display mode if it matches the game rate or a small whole multiple within 0.5%. For example, 59.94 Hz and 119.88 Hz both yield a 59.94 Hz timer for the 60 FPS target. The timer does not measure individual TV refreshes. The song clock still uses elapsed time, and calibration remains unchanged.

## Frame pacing during songs

The shader cache survives upgrades. During gameplay, a cache miss sends the real graphics pipeline to the existing Vulkan workers while the command processor continues recording the frame. Repeated draws share the pending pipeline. The processor finishes any queued work and joins the workers before replaying the commands, so the first draw uses the finished shader. A failed creation suppresses only draws that need the failed pipeline and allows a retry. With workers unavailable or asynchronous compilation disabled, the game compiles synchronously. The menu keeps its previous loading behaviour.

The PS5 timer keeps the same display rate and guest clock. Within the configured wake-up margin the last 250 microseconds use the CPU pause instruction to reduce the risk of the scheduler delaying a vertical blank. This adds no extra frame of buffering.

### Reading the song report

Finish a song, return to results and check the newest `/data/ghwor/logs/ghwor_*.log`. For comparisons, keep the same graphics preset, difficulty, venue and controller. Play twice to distinguish first-use compilation from repeated play. Keep the cache in place.

- `[PS5 frames]` gives skipped presentations, first uses and intervals over 25 ms between successful Vulkan presents. A compile completing during a gap may have contributed to the delay.
- `[PS5 pipelines]` counts jobs given to the queue, batches, creation failures and time the processor spent finishing outstanding work at submission. Parallel compile times can overlap.
- `[PS5 pacing]` reports the lowest and latest queue 1% lows. Every 60 intervals it averages the slowest six of the last 600 intervals, then converts that time to FPS. It requires a complete window and discards any partial window on pause. It measures CPU submission timing. Display flips and TV latency require separate measurements.
- `[frames] the song:` counts game updates that spanned multiple vertical blanks.

## Local GPU test

From the source tree, run `scripts/test-ps5-fsr.sh` after bootstrap with the Vulkan loader installed. It compiles both production shaders, validates SPIR-V, exercises the failed allocation path, renders a synthetic 720p pattern and checks the output on each buffered image. An AMD Ryzen Z1 Extreme using RADV measured 1.48 ms per 1440p image and 1.18 ms per 1080p image over 120 offscreen frames per mode in one local run. These figures exclude the game and the TV. A PS5 test of the same graphics path in Rhythm mode confirmed 1280 × 720 to 2560 × 1440 and a 59.94 Hz timer. One song produced 14,082 queued images with no intervals over 25 ms or skipped shader frames. This sample describes submission timing on one console. It cannot predict TV latency or every venue's performance.

## Disc Setup and Fret Test

`gh::Video` presents a software framebuffer through the homebrew SDK's VideoOut
and SystemService stubs. The interface is for the CPU-drawn UI. It supplies no
Vulkan device, shader translation or Xenos emulation.

Use one instance on the display thread. After `open()` succeeds, draw into
`pixels()` as 1920 × 1080 tightly packed `0xffRRGGBB` words. The canvas persists
across frames. Call `present()` once per frame, and stop drawing and close the
display if it returns a nonzero error code. The destructor also calls `close()`.

## How a frame reaches the screen

The compositor can refuse linear scanout, as described in
[SharpProspero's display implementation](https://github.com/SvenGDK/SharpProspero/blob/5dfdb4b0b166e83dc9ae275001afb695f12c7174/src/SharpProspero/Graphics/DisplayDevice.cs#L92-L102).
The backend registers two 1080p mode-0 buffers through VideoOut v2, following
the [SDL PS5 backend](https://github.com/ps5-payload-dev/SDL/blob/ee4c47dc0d617b3bc8f35108f9956baf228a1322/src/video/ps5/SDL_ps5video.c)
and [John Törnblom's display sample](https://github.com/john-tornblom/ps5-payload-hbldr/blob/63c16fa03661ed403018959427b021cdb20d58d0/test.c).
Each buffer covers 15 × 9 full 128-pixel tiles, rounded up to a 10 MiB stride
for 2 MiB alignment. The separate CPU canvas takes about 7.9 MiB.

The display copy combines the red/blue swap and the
[mode-0 tile permutation](https://github.com/PulsarDesk/pulsar-embedded/blob/04acf70b7669b6ce60cabc237685da5563045410/app/src/tile.h).
It writes 4 × 8 groups with SSSE3 and streaming stores. The frame is ready for
reuse only after VideoOut reports its submitted tag, as in the
[Pulsar display code](https://github.com/PulsarDesk/pulsar-embedded/blob/04acf70b7669b6ce60cabc237685da5563045410/app/src/display.c)
and [homebrew ABI declarations](https://github.com/PulsarDesk/pulsar-embedded/blob/04acf70b7669b6ce60cabc237685da5563045410/app/src/sce.h).
Events reduce polling. If the queue is unavailable, the code polls with short
sleeps. A 500 ms timeout blocks further submissions until the display is closed.

## Verification

The host test uses simulated console calls with the production display code.
It checks every pixel of a 1080p frame, buffer rotation, partial startup
failures, stale events, missing queues, timeouts and cleanup.

```sh
clang++ -std=c++17 -O2 -Iinclude src/video_ps5.cpp tests/video_test.cpp -o /tmp/gh-video-test
/tmp/gh-video-test
```

The backend was also cross-linked with PS5 Payload SDK v0.50.
On a console, check the fret colours, vertical and
horizontal alignment across the screen, smooth updates, and a clean return
on exit. A hardware run is required to verify actual display timing and the
VideoOut ABI on the target firmware.
