# USB guitar input on PS5

Use the guitar's USB receiver or a supported wired mode. Turn on the guitar and
check the displayed USB status. The game reads up to four USB guitars. Fret Test reads a single guitar, so test receivers one at a time.
See [the guitar mappings](guitars.md) for the model IDs and button assignments.
Bluetooth pairing is outside this USB backend.

| Status | Meaning |
| --- | --- |
| No supported USB guitar | The receiver is absent, hidden, or has an unknown ID. Check the receiver and mode selector. |
| Discovery, directory, or config error | The application could not access a device description. The number is the system error code. |
| No unique XUSB input | The wired Xplorer does not expose the expected subtype 7 guitar interface and 32-byte endpoint. |
| Xbox 360 receiver waiting for guitar link | Turn the guitar off and on while registration is open. Pair with the receiver if needed. Check the slot and subtype in the log. |
| Xbox 360 guitar | A radio slot identified a guitar. Complete the controls test to verify input. |
| No unique HID input | The configuration lacks a single eligible guitar input endpoint. |
| `direct=13` | Direct access was denied. Check the same line for another active reader and look for `receiving` to confirm input. |
| USB input denied | The system identified a guitar but refused USB input. Try the PS5 controller checks during registration. |
| Receiving via System HID, USB FS or USBD | The guitar is sending valid input through the indicated reader. |
| Waiting for input | The endpoint opened. Check pairing and guitar power. |
| Unexpected report | Check the mode and the reported length. Guitar Hero P3 expects 27 bytes. Include the registration log with the connection type. |
| Receiving | The decoder recognized a report. Check both strum directions, frets, whammy and tilt. |
| Input timed out or disconnected | The reader closed the handle. Other eligible readers can take over. A new discovery cycle starts after about a second. |

## How it works

The reader opens `/dev/ugenB.A` or its numbered equivalent `/dev/usb/B.A.0` read-only and requests the cached device
descriptor. For a recognized guitar it reads the active configuration through
[the SDK's USB ioctls](https://github.com/ps5-payload-dev/sdk/blob/master/include/freebsd/dev/usb/usb_ioctl.h).
For the Xplorer, the app selects interface 0, alternate 0, class `ff/5d/01`, XUSB subtype 7 and interrupt IN `81`. The 32-byte endpoint delivers 20-byte input reports. Other interfaces are ignored. The app tries the nonblocking endpoint reader that worked during the PS5 diagnostic first.

For PlayStation guitars the reader identifies a unique non-boot HID interrupt IN endpoint from the [active configuration](https://www.usb.org/document-library/usb-20-specification). It uses the actual interface number, endpoint and packet size. A composite receiver may have unrelated interfaces.

For [Guitar Hero P3](guitars.md#multi-platform-les-paul-in-p3-mode) (`12ba:0100`) and PC/Mac (`1430:474c`), the HID input must hold at least 27 bytes. The reader requests the endpoint capacity and checks the actual number of bytes returned. Only an exact 27-byte report is decoded. The first byte contains the frets.

### Xbox 360 wireless

The [Xbox 360 wireless protocol](https://github.com/InvoxiPlayGames/x360-research/blob/master/hardware/usb-protocols/argon.md) uses four controller interfaces on the `045e:0719` and `045e:0291` receivers. The app validates the configuration and the interrupt pairs on interfaces 0, 2, 4 and 6. It leaves audio interfaces alone. USB FS goes first by default, followed by direct USB and USBD. A saved reader has priority. An unanswered initial open can yield to another reader after 650 ms.

For pre-paired controllers the reader can send the 12-byte status request used by [SDL’s Xbox 360 wireless driver](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_xbox360w.c). It can retry once on a connection without identity. This is the only output request. If output is unavailable the app can still listen while the guitar reconnects. It sends no pairing, power, LED or vibration commands.

The app uses the link report’s [XInput subtype](https://learn.microsoft.com/en-us/windows/win32/xinput/xinput-and-controller-subtypes) to accept guitar (6), alternate guitar (7) or bass (11). The radio slot is independent of the PS5 player. One guitar is active per receiver. A disconnect or replacement clears held notes. Input arrives on changes, so an idle channel or held note has no two-second timeout. Setup and gameplay share the same open reader.

### Wired Xplorer and PlayStation readers

With no saved preference the app tries direct USB, then the compatible readers below in order. On a matching model the saved method goes first, even when it is System HID or USBD. If an open fails, the app closes the failed reader before trying another. A changed device needs a fresh scan. Xplorer skips System HID.

An open reader has 550 ms to deliver its first valid report. A silent or malformed stream advances to another reader after a 20 ms pause. After receiving input, the reader allows two seconds of silence. A complete round of failures or a disconnect allows one second before a fresh search. The retry state is specific to the USB location and model. A successful fallback retains the saved settings for the next launch.

Look for `first=`, `failed=`, `fallback=1` and the eventual `receiving` status. A method marked `tried` was attempted earlier in this cycle. An automatic reconnect that uses another method records `reader fallback` in `guitar-reconnect.log`. The numbered gameplay log also contains the version under `[PS5 build]`.

1. **System HID** is for recognised HID guitar reports. The app asks for the [driver attached to the identified interface](https://github.com/freebsd/freebsd-src/blob/releng/11.4/sys/dev/usb/usb_generic.c#L719-L765). If it names a specific `uhid` device, the app tries that node read-only, then rechecks the model and interface. It never searches unrelated HID nodes.
2. **USB FS** requests interrupt input through a device handle. See [FreeBSD libusb](https://github.com/freebsd/freebsd-src/blob/releng/11.4/lib/libusb/libusb20_ugen20.c#L360-L380) and [PS5SX2](https://github.com/Swordpdf/PS5SX2/blob/main/ps5/coreorbis/orbis-shims/ProsperoUsbPad.cpp).
3. **USBD** uses the optional system library. The reader checks the bus, address and USB ID, requests the selected interface and uses a bounded interrupt read. It leaves busy interfaces alone.

The app requires a valid report before it marks the guitar connected. It never changes device permissions or detaches a driver. If the system refuses all USB input, a PlayStation guitar may still provide inputs through the [controller service](guitars.md). No helper app or network service is required.

For a support report, use `/data/ghwor/logs/guitar-registration.log` from the post-install controls prompt. A reader marked `active` has opened. Look for `receiving` and passed checks to verify usable controls. A number in parentheses records a failed operation. The optional early Fret Test writes its USB results to `boot.log` instead.

The choice of descriptor operations follows
[the FreeBSD ugen implementation](https://github.com/freebsd/freebsd-src/blob/releng/11.4/sys/dev/usb/usb_generic.c)
and [PS5 USB observations](https://github.com/hebiii994/ps5-solobridge#readme).
A [RIFFMASTER log from PS5SX2](https://github.com/Swordpdf/PS5SX2/issues/103)
shows a 64-byte report on a PS5 with firmware 13.60 and also documents
that some processes cannot read the endpoint.

Only during manual registration, the app also checks cached USB descriptors for an unrecognised product from a known guitar vendor. A single non-boot HID input with packet capacity from 27 to 128 bytes can produce a diagnostic hint. Up to four different IDs are listed, with interface, endpoint and capacity. No input handle is opened on these devices. A hint may refer to an accessory from the same vendor and does not establish compatibility.

Poll regularly and consume each valid report in order. A temporary lack of
data leaves the last state held. An unplug or read failure clears the connection.
For continuously reporting devices, two seconds without valid input also clears it. The caller should release any held
inputs when `connected()` becomes false. The timeout assumes the receiver
keeps sending reports at rest.

## Verification

The reader was cross-compiled and linked as a test ELF using the public
PS5 payload SDK v0.50. Host tests exercise synthetic descriptors, including
composite devices, truncated data and ambiguous endpoints. The transport has
also been exercised with simulated I/O. Physical receiver access, button
behavior and timing still need confirmation on a PS5.
