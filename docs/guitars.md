# Guitar input

## Registration and saved controls

After Disc Setup, press **Triangle** at the player controls prompt. Follow the five individual frets, both strum directions, a strummed green + red chord and the optional motion checks. Use one guitar throughout. The app checks each PS5 controller and one USB receiver independently. It prefers full guitar data if several sources pass together. **Cross** on the review screen saves one shared preference in `/data/ghwor/userdata/guitar.cfg`. The record includes the input method, USB model when available, and calibration. It excludes transient USB addresses and controller slots. Cancelling leaves the old file in place.

- **USB, System HID, USB FS and USBD** read the [identified guitar interface](usb.md). These methods can provide both fret banks, whammy and tilt. The wired Xplorer and Xbox 360 wireless receiver use the three USB methods that support XUSB.
- **PS5 guitar** reads the system controller service and checks for guitar data. The [public library exports](https://github.com/mihawk-99/PS5_PayloadSDK/blob/88d6e41ec7ee7e76d871ff14cd78b5cc4c8e5989/sce_stubs/libScePad.c) name the device class calls. The parser checks a [PlayStation layout documented by shadPS4](https://github.com/shadps4-emu/shadPS4/blob/main/src/core/libraries/pad/pad.h#L23-L83). The layout and availability on PS5 still need a hardware check.
- **PS5 buttons** uses ordinary controller events. The five frets map to Cross, Circle, Triangle, Square and L1. Use the strum bar for up and down, Options to pause and P1 (R3) or touchpad click for Star Power. This path combines both fret banks and has no analog whammy or tilt. After a successful registration, let **Saved guitar** count down. Press **Circle** there to use a DualSense for this session.

### Reconnecting a button-mapped guitar

The **PS5 buttons** setting remembers the local player and standard or special controller port that passed the checks. If P2 played the guitar, P1 can launch the game with both users signed in and the guitar still assigned to P2. A change in sign-in order is fine. The launch user owns that session’s scores and saves.

On the first RC2 launch the game looks for one clear preference in the old profile files and leaves them in place. V1.1.1 button mappings have no player assignment. Register those again, even with just one controller connected. Conflicting preferences also need a new registration. There is no need to copy files or delete profiles.

A saved port can wake after the countdown. Disconnecting releases held buttons. Reconnect to the same player and let go of the controls to resume. A replacement DualSense on the exact same user and port can supply identical data. Press **Circle** at **Saved guitar** to use it as a standard pad for that session.

### Xbox 360 wireless receiver test

For the [Logitech guitar in issue #3](https://github.com/gangouskhan/GHWoR-PS5/issues/3), first disable OmniPad CE and connect the Xbox 360 receiver directly. Press **Triangle** after Disc Setup. Turn on the guitar, pair it if needed and follow the checks. Confirm **Xbox 360 wireless**, strum both ways and save with **Cross** on the DualSense. Test a long sustain, switch the guitar off and back on, and check a second launch. USB FS, direct USB and USBD are eligible. This needs a real PS5 test.

The receiver IDs are `045e:0719` and `045e:0291`. The game waits for an identified guitar on any of the four radio slots. One guitar can play per receiver. Five frets, D-pad, up/down strums, Start, Back, whammy and tilt use the Xbox 360 guitar layout. The game ignores ordinary Xbox pads, drums and unclassified input. The Xbox One and Series wireless adapters use a different protocol.

If testing OmniPad CE, do a separate run with the mapper active, the pad on P1 and the guitar on P2. Pick **PS5 buttons** by completing all checks on the mapped guitar. If the mapper merges both devices on the same user and port, the game cannot distinguish them. A verified native wireless guitar takes priority over a saved button mapping for that session.

### Reader selection

Automatic registration tries the saved USB method, then the remaining methods on that model if the preferred reader fails. A PlayStation receiver that is present but has no working USB reader can use a single verified PS5 guitar. A saved native instrument can also reconnect through a recognised PlayStation-style USB guitar. Switching between those interfaces uses default axis ranges for that session. Register again to calibrate and save the new method.

The game reuses the selected reader. For each signed-in user the app checks both the standard and [special controller ports](https://github.com/boykopovar/AnyPS5/blob/main/core/libs/prx/libScePad/Export.cpp#L352-L368). A guitar on the special port leaves that user’s standard DualSense available. If the guitar is on the standard port, the game reserves that slot to avoid duplicate player input.

### Reading the registration log

Check `/data/ghwor/logs/guitar-registration.log`. Sources 0–3 are temporary standard pad slots, 4–7 are special port slots and 8 is USB. These numbers are local to each run. Look for the last passed check, selected method, save result and first gameplay input. A rejected USB read can coexist with a successful PS5 controller check. If a check stalls, hold **Options** for two seconds to write the summary. The next registration rotates the file to `guitar-registration-previous.log`. Automatic reconnects use `guitar-reconnect.log`.

Check `scope=shared`, then compare each source’s `user=launch` or `user=other` with `assigned_user` on the selection line. Native USB shows `assigned_user=USB`. For wireless, `slot` is the receiver’s own channel. Under `s1` through `s4`, `q` shows whether a status request was submitted, `link` indicates a connected controller, `type` gives its XInput subtype, `in` indicates a state packet was seen, and `err` can show a previous failed reader. Check the passed controls to confirm playable input.

The fields `frets_seen` and `solo_seen` show which colors appeared. The order is green, red, yellow, blue and orange. A dash means the reader never saw that fret. For example, `step=Press green` with `other_frets_at_step=-R---` means the reader saw a red press while waiting for green. This can help identify a mapping issue. Compare it with what the player actually pressed. The report keeps the final summary even if the device repeatedly disconnects.

The timing summary reports observed controller timestamp gaps, input polling gaps and the mean and maximum time spent polling USB during setup. These figures help identify stalls. They cannot measure total latency from a button press to the TV. No raw button stream, account or serial number is written. Review the report before sharing it.

## Multi-platform Les Paul in P3 mode

For the **CRKD Gibson Les Paul Blueberry Burst Pro (multi-platform)**, set the platform slider to **P3** and use **dial 1**. Start with a wired USB data cable. Test the paired 2.4 GHz receiver in a separate run. Save the first registration log before the second run. The app displays **Guitar Hero P3**, as other PS3-style instruments and adapters can also report `12ba:0100`. A matching ID alone does not establish compatibility.

At **Review controls**, tap Start and check **Pause**. Release Start and tap Select to check **Star button**. Please report what changed for each press. The [Les Paul receiver capture shared on CHEncore-PS5 issue 2](https://github.com/MyNameIsAwoo/CHEncore-PS5/issues/2#issuecomment-7782424148) showed Start but lacked an isolated Select press. The Select mapping follows [PlasticBand's PS3 Guitar Hero documentation](https://github.com/TheNathannator/PlasticBand/blob/main/Docs/Instruments/5-Fret%20Guitar/Guitar%20Hero/PS3.md). The wired RC2 test recorded both buttons, 2,251 valid reports through USB FS and a successful handoff to gameplay. Please test the receiver separately.

The receiver advertised a 64-byte input endpoint and delivered 27-byte reports without a report ID. The table uses zero-based offsets.

| Input | P3 decoding |
| --- | --- |
| Green, red, yellow, blue, orange | Byte 0 masks `02`, `04`, `01`, `08`, `10` in hex |
| Start, Select | Byte 1 masks `02`, `01` |
| Strum and directions | Byte 2, clockwise from up (0) through up-left (7), neutral at 8 |
| Whammy | Byte 5, 128 at rest to 255 at full travel |
| Tilt | Byte 0 mask `20` together with a positive neck lift measured by X below 512 in bytes 19–20, little-endian. Zero sensor readings are ignored. The flag alone also fired with the neck down. |

The registration log includes `valid_reports`, rejected lengths, raw whammy and accelerometer ranges, and whether the tilt flag, Start and Select appeared. `other_menu_bits` summarizes the two other low menu bits. A zero count means the USB decoder received no matching reports during setup. Check the USB reader status and any PS5 controller events in the same log. The log contains no raw packet stream.

## Older five-fret USB receivers

[PlasticBand’s report notes](https://github.com/TheNathannator/PlasticBand/blob/main/Docs/Instruments/5-Fret%20Guitar/Guitar%20Hero/PS3.md) identify the original PS3 Les Paul, World Tour, GH5 and Warriors of Rock guitars as `12ba:0100`. They share the 27-byte layout. Their receivers may report a neutral strum value of 31. Tilt on these older instruments still needs testing because R1 may represent a pedal. Try Select for Star Power.

Version 1.1.1 also recognises the [PC/Mac receiver](https://lkml.iu.edu/2011.3/06413.html) (`1430:474c`) with this layout. The experimental PC/Mac mapping treats R1 as a Star Power pedal and reads neck lift independently from the accelerometer. The receiver needs live testing on PS5. Include the guitar and receiver models in reports.

## Wired Xbox 360 Xplorer test

Connect the wired RedOctane Xplorer (`1430:4748`) directly before opening the app. The game uses the first XUSB interface and presents the guitar to ReXGlue as an Xbox 360 alternate guitar (subtype 7). The physical strum bar and D-pad up and down share input signals. Press **Start** to pause and **Back** or tilt the neck for Star Power. Guide and the auxiliary roll readings have no gameplay assignment.

The 20-byte report begins with `00 14`. The button word starts at byte 2. Whammy and tilt are signed little-endian values at bytes 10 and 12. Both axes go to the game at full precision. Whammy rests at −32768. The tilt meter shows zero for a negative reading and reaches 100% at +32767. The app ignores the short startup messages.

A PS5 diagnostic capture confirmed all five frets, strums, chords, whammy, movement and menu buttons. The new decoder was checked against the saved samples. A tester reported successful gameplay in Xplorer Test 2. Its USB method still needs confirmation in the matching gameplay log.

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
| Share / Create on USB | Back, for Star Power |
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

For PS4 and PS5 guitars, `decode_guitar` accepts one 64-byte HID input report with report ID `01` at offset 0. For the two Bluetooth models it also accepts a 78-byte report with the same prefix. Unknown IDs, unexpected lengths and other report types return false and clear the output state.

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
