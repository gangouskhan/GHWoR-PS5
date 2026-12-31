# Fret Test

Hold **Triangle** on the DualSense at the opening screen. Fret Test works before installing a disc and shows one guitar at a time. Hold **Options** for two seconds to leave. Fret Test writes to `/data/ghwor/logs/boot.log` and leaves registration settings alone.

**To register or report an issue**, wait until **after** Disc Setup. At the player controls prompt, press **Triangle** and follow the checks. If an input fails, hold **Options** for two seconds to finish the report. Review `/data/ghwor/logs/guitar-registration.log` before sharing. A later automatic reconnect writes to `guitar-reconnect.log`.

## Multi-platform Les Paul test

Use **P3** on the slider and **1** on the dial. Connect a USB data cable or the paired receiver, one at a time. Look for **GUITAR HERO P3** and **RECEIVING**. Check the main frets, both strum directions and whammy. Lift the neck, return it to level and point it down. Only the lift should activate tilt. Use [registration](guitars.md#multi-platform-les-paul-in-p3-mode) to check Start and Select and create the report.

## Xbox 360 wireless test

Disable OmniPad CE for this test. Connect the USB receiver, enter Fret Test and switch the guitar on. Pair it with the receiver if needed. Check for **Xbox 360 wireless** and a guitar slot number. Play each fret, strum both ways and hold a chord for several seconds. Try the whammy bar and tilt. Power off the guitar and check that held controls clear. Switch it on again and check the next strum. Use DualSense **Options** to leave. Complete [registration after Disc Setup](guitars.md#xbox-360-wireless-receiver-test) to save the preference and create a shareable log.

## Wired Xplorer test

Plug the Xplorer into a PS5 USB port before launch. Close any standalone USB diagnostic first. Check for **XPLORER XBOX 360** and **RECEIVING**. Use the five main frets. The solo bank stays dark. Strum in each direction and verify one count per press. D-pad up and down also increment the strum counters.

Whammy should read −32768 at rest. Small negative tilt readings are normal with the neck level. Raise it to move the tilt meter. **Back** lights Star Power and **Start** lights Start. Hold **Start** or DualSense **Options** for two seconds to leave. Press **Cross** on the DualSense to resume Disc Setup.

The Xplorer can receive through the direct endpoint, **USB FS** or **USBD**. If the display says **USB INPUT DENIED**, the app identified the guitar but could not read it. Hold DualSense **Options** for two seconds and keep `/data/ghwor/logs/boot.log` from that launch. The next launch replaces it. Look for `[Fret Test]` lines with the USB bus and address, the result of each attempt and the report counts. No raw button or account data is recorded in those lines.

## Try a PlayStation guitar

If USB input is unavailable, the game tile also checks for a PS5 guitar. Release Triangle, then play any fret or strum to open **PS5 button preview**. This shows ordinary controller input and leaves the saved guitar settings alone. In **PS5 buttons** mode, test the five frets, strum bar, Options and P1 or touchpad click. The separate solo bank and analog readings below require full guitar data.

1. Plug in a [supported guitar or receiver](guitars.md), select its PlayStation
   mode and power on the guitar. The top right should show the model and
   `RECEIVING`. If it stays amber, check the [USB status messages](usb.md).
2. Hold a chord on the main frets. Try a second chord on the solo bank. The
   large keys and small lamps light independently. `BUTTONS` shows the combined
   hexadecimal button mask sent to the game.
3. Strum up and down. Each new press increments its direction's counter once.
   Holding the bar does not add presses. A brief movement lights an arrow for
   at least 90 ms so a quick stroke is visible.
4. Move the whammy bar and tilt the guitar. The dials show the mapped travel.
   The footer shows the original 0–255 readings. The tilt dial reaches 100%
   before the raw reading reaches 255, following the game's calibration.
5. Press Share or the mapped P1 button for the Star Power lamp. This checks
   the button mapping. The separate tilt meter shows the motion input.
   Tap Options and the left and right directions to test their lamps.
6. Unplug and reconnect the receiver. Held inputs should clear once the
   disconnect is detected. The report and strum totals last until exit.

**Hold Options for two seconds to leave Fret Test** on the guitar or the initial user's
DualSense. A progress line appears below the prompt. When Fret Test sees no
guitar, a two-minute countdown replaces the raw readings and returns to Disc Setup.
Press Cross to scan your discs or Triangle to repeat Fret Test. Close the game
from the PS5 menu. A receiver that keeps sending valid idle reports counts as connected.

## Development checks

The host preview renders the same 1920 × 1080 panel with synthetic input.
Run it without arguments for the state and drawing checks, or use
`live`, `xplorer`, `denied`, `waiting` or `error` to write a PPM image.

```sh
clang++ -std=c++23 -O2 -Iinclude -DGH_DIAGNOSTIC_PREVIEW \
  src/diagnostic.cpp src/guitar.cpp tests/diagnostic_preview.cpp -o /tmp/fret-preview
/tmp/fret-preview /tmp/fret-test.ppm live
```

The PS5 entry point polls at most 64 USB reports per display frame. It counts
strum edges in order and shows the latest fret state. The optional exit pad
uses the [homebrew Pad sample layout](https://github.com/PulsarDesk/pulsar-embedded/blob/04acf70b7669b6ce60cabc237685da5563045410/app/src/sce.h#L95-L153)
and ignores intercepted input. The [display backend](video.md) and the
diagnostic linked with PS5 Payload SDK v0.50. A physical PS5, controller and
receiver are still needed to verify the full setup.
