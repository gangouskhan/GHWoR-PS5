# USB guitar input

## Wired Xbox 360 Xplorer test

Connect the wired RedOctane Xplorer (`1430:4748`) directly before opening the app. The game uses the first XUSB interface and presents the guitar to ReXGlue as an Xbox 360 alternate guitar (subtype 7). The physical strum bar and D-pad up and down share input signals. Press **Start** to pause and **Back** or tilt the neck for Star Power. Guide and the auxiliary roll readings have no gameplay assignment.

The 20-byte report begins with `00 14`. The button word starts at byte 2. Whammy and tilt are signed little-endian values at bytes 10 and 12. Both axes go to the game at full precision. Whammy rests at −32768. The tilt meter shows zero for a negative reading and reaches 100% at +32767. The app ignores the short startup messages.

A PS5 diagnostic capture confirmed all five frets, strums, chords, whammy, movement and menu buttons. The new decoder was checked against the saved samples. In-game performance still needs a console test.

## PlayStation guitars

Use the PlayStation model of the guitar with its paired receiver or, for a wired instrument, a data cable. Start in PS5 mode. If switching to PS4 mode, reconnect the receiver so the console sees its new product ID.

The decoder recognizes the following reports. Tests use synthetic input and an [idle RIFFMASTER packet recorded on a PS5](https://github.com/Swordpdf/PS5SX2/issues/103). Console USB access, pairing, timing, and physical instruments still need hardware testing.

| Instrument | PS5 VID:PID | PS4 VID:PID |
| --- | --- | --- |
| PDP / Turtle Beach RIFFMASTER | `0e6f:0249` | `0e6f:024a` |
| CRKD Gibson SG, wired | `3651:1600` | `3651:1500` |
| CRKD Gibson SG, receiver | `3651:5600` | `3651:5500` |
| CRKD Gibson SG 2026, wired | `3651:8600` | `3651:8500` |
| CRKD Gibson SG 2026, receiver | `3651:8610` | `3651:8510` |
| RedOctane Games Kramer | `3958:5600` | `3958:5500` |
| Mad Catz Stratocaster | — | `0738:8261` |
| PDP Jaguar | — | `0e6f:0173` |

### CRKD Gibson SG 20th Anniversary

CRKD lists a [Black 20th Anniversary PlayStation edition](https://crkd.gg/products/gibson-sg-black-anniversary-edition). The PS5 port recognizes both sets of SG IDs above, including the [2026 USB IDs](https://lists.openwall.net/linux-kernel/2026/12/01/198). The model name alone does not confirm the ID or prove the guitar works in a song. Use a data cable or the matching receiver and check [Fret Test](diagnostic.md) before playing.

### Other connections

The Stratocaster and Jaguar normally connect by Bluetooth. The decoder can read their reports if supplied, but a USB reader alone cannot pair or read a Bluetooth guitar. Other Xbox devices, keyboard emulation, six-fret guitars, and other device IDs use different protocols.

## Controls

| Instrument input | GHWoR guitar input |
| --- | --- |
| Green, red, yellow, blue, orange, either bank | A, B, Y, X, left shoulder |
| Strum bar | D-pad up or down |
| D-pad | Same directions, including diagonals |
| Options | Start |
| Share / Create | Back, for Star Power |
| P1 default R3 on RIFFMASTER or touchpad click on CRKD-style reports | Back, for Star Power |
| Whammy | Right stick X, −32768 at rest and +32767 fully pressed |
| Neck tilt | Right stick Y, 0 level and +32767 at or above raw 167 |

Solo and upper frets combine into one chord. Each fret still needs a strum where the game expects one. A remapped P1 follows whatever button the guitar sends. The system button, joystick and pickup switch do not generate gameplay input.

## ReXGlue integration

The `rexhid-guitar` module registers the `guitar` driver. With `hid.drivers = "guitar,prospero"`, ReXGlue enumerates the guitar before the DualSense at startup when both already have samples. The driver presents up to four separate USB guitars as subtype 6 for PlayStation or subtype 7 for Xplorer, each with its own whammy rest value. It uses the bus and device address to keep two identical receivers separate. The game decides how many players can join each mode. GHWoR therefore keeps physical strum inputs even when its ordinary controller layout uses automatic strumming.

At startup, opened receivers get up to 24 ms for their first report before player assignment. The driver then reads USB on a worker thread, sleeping 1 ms between batches while connected. It preserves brief presses for at least 17 ms to cover a 60 Hz game read and records rising edges for ReXGlue’s menu handling. An opposite strum cancels the previous direction immediately. Disconnecting clears held controls and pending presses. Reconnecting assigns a fresh device ID.

The bridge test links a scripted USB reader in place of the console transport. With the patched SDK and generated version header available, run it on the host from the project root.

```sh
g++ -std=c++23 -pthread -Iinclude -Idependencies/runtime/include -Ibuild/ps5/rex/include \
    src/guitar.cpp src/rex_guitar.cpp tests/rex_guitar_test.cpp -o /tmp/gh-rex-test
/tmp/gh-rex-test
```

## Report format and checks

For PlayStation guitars, `decode_guitar` accepts one 64-byte HID input report with report ID `01` at offset 0. For the two Bluetooth models it also accepts a 78-byte report with the same prefix. Unknown IDs, unexpected lengths and other report types return false and clear the output state.

| Zero-based byte | PS5 | PS4 |
| --- | --- | --- |
| D-pad in low nibble | 8 | 5 |
| Share, Options, R3 | 9 | 6 |
| Touchpad click | 10 | 7 |
| Whammy and tilt | 41, 42 | 44, 45 |
| Upper and solo fret banks | 43, 44 | 46, 47 |

The implementation uses the dedicated fret masks because the face buttons combine both banks and RIFFMASTER shares the L3 flag with joystick click. See PlasticBand’s [PS5](https://github.com/TheNathannator/PlasticBand/blob/main/Docs/Instruments/5-Fret%20Guitar/Rock%20Band/PS5.md) and [PS4](https://github.com/TheNathannator/PlasticBand/blob/main/Docs/Instruments/5-Fret%20Guitar/Rock%20Band/PS4.md) reports. The [Linux Sony HID driver](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-sony.c) documents the Bluetooth length and axis offsets. The [2026 Gibson SG and Kramer patch](https://lists.openwall.net/linux-kernel/2026/12/01/198) identifies the newer models.

Button bits match [ReXGlue’s PadState](https://github.com/ElGuslml/rexglue-sdk/blob/31c6649f311f77e6ab456992d7ecaaac42e32109/include/rex/hid/pad.h). Scaling follows [the release’s guitar calibration](https://github.com/ElGuslml/rexglue-sdk/blob/31c6649f311f77e6ab456992d7ecaaac42e32109/src/hid/sdl3/sdl3_input_driver.cpp), including the tilt margin. Tests compare all 256 values of each axis to the corresponding floating-point formulas.

For a hardware check, verify that an idle guitar has no held notes or strums, then try each bank, a chord across banks, both strum directions, Options, Share and P1. Move the bar through its full travel while holding a fret. Check that tilt reaches full scale and returns toward zero when level. Finally disconnect while holding a fret and verify the transport releases it.
