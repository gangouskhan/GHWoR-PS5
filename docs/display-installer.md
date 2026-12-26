# Disc setup display

`gh::InstallScreen` presents installation status on the main PS5 output. It
reuses the [VideoOut backend](video.md) and draws an original disc illustration
when the display opens. Subsequent updates only redraw the status, progress
and hint areas on the CPU canvas. It needs no textures or game files.

Keep the instance on the calling thread. Check `open()`, then call
`show(title, detail, percent, hint)` when the stage or percentage changes.
Each call waits for a display flip. Pass a value from 0 to 100 for the progress
meter or a negative value for an information screen. The caller controls how
long the last message stays visible. Close the instance before the Vulkan
renderer starts so that it can take over the display.

The title uses uppercase letters. Details and hints preserve case, including
the spelling of directory names. The display wraps English text and shortens
overlong messages with an ellipsis. A title fits two lines of 30 characters,
the detail three lines of 45 and the hint two lines of 69. Unsupported
characters appear as question marks. Keep the complete text in the install log.

## Preview and tests

The host test supplies an in-memory display and synthetic messages. It checks
progress rendering, clearing between messages, long strings, error handling
and display release. The two simulated display failures are expected. The
optional paths save previews of the progress and information screens.

```sh
clang++ -std=c++23 -O2 -Iinclude tests/install_screen_test.cpp \
  src/install_screen.cpp -o /tmp/gh-screen-test
/tmp/gh-screen-test /tmp/progress.ppm /tmp/info.ppm
```

The display linked against PS5 Payload SDK v0.50. A console run is still
needed to check video output and the transition to the game renderer.
