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
| No unique HID input | The configuration lacks a single eligible guitar input endpoint. |
| Input open error 13 | The application does not have permission to read the endpoint. |
| USB input denied | The guitar was detected. Save `/data/ghwor/logs/boot.log` before the next launch to see which reads the system refused. |
| Receiving via USB FS or USBD | The Xplorer is sending valid input through the indicated reader. |
| Waiting for input | The endpoint opened. Check pairing and guitar power. |
| Receiving | The decoder recognized a report. Check both strum directions, frets, whammy and tilt. |
| Input timed out or disconnected | The reader closed the handle. Discovery resumes in about a second. |

## How it works

The reader opens `/dev/ugenB.A` or its numbered equivalent `/dev/usb/B.A.0` read-only and requests the cached device
descriptor. For a recognized guitar it reads the active configuration through
[the SDK's USB ioctls](https://github.com/ps5-payload-dev/sdk/blob/master/include/freebsd/dev/usb/usb_ioctl.h).
For the Xplorer, the app selects interface 0, alternate 0, class `ff/5d/01`, XUSB subtype 7 and interrupt IN `81`. The 32-byte endpoint delivers 20-byte input reports. Other interfaces are ignored. The app tries the nonblocking endpoint reader that worked during the PS5 diagnostic first.

If the Xplorer input node is unavailable, both Fret Test and gameplay can use the following readers automatically.

1. **USB FS** requests an interrupt transfer through a handle for the identified guitar. [FreeBSD libusb](https://github.com/freebsd/freebsd-src/blob/releng/11.4/lib/libusb/libusb20_ugen20.c#L360-L380), [xpad-ps5](https://github.com/Alexandre78500/xpad-ps5/blob/main/src/main.c) and [PS5SX2](https://github.com/Swordpdf/PS5SX2/blob/main/ps5/coreorbis/orbis-shims/ProsperoUsbPad.cpp) use a read/write device handle for this API. Only interrupt input is requested.
2. **USBD** uses the optional system USB library if the firmware exposes the needed functions. Only the matching bus, address and Xplorer ID are eligible. The app requests interface 0 and uses a bounded interrupt read. A busy interface is left alone.

A successful controller read is required before the app reports a connected guitar. The app never changes device permissions or detaches a driver. No external reader or network service is needed.

The `[Fret Test]` lines in `/data/ghwor/logs/boot.log` include the bus and address, endpoint, `direct`, `usb_fs` and `usbd` results. A value of `active` means a reader opened. The following `receiving` line confirms valid reports. A number in parentheses identifies the result of a failed operation. The same details appear beside `[guitar` in the game log.

For PlayStation guitars, it selects a non-boot HID interrupt IN endpoint from the
[USB configuration and interface descriptors](https://www.usb.org/document-library/usb-20-specification),
then opens only that endpoint under `/dev/usb/B.A.E` for nonblocking reads.
There is no driver detachment, change to permissions, or device output.

The choice of descriptor operations follows
[the FreeBSD ugen implementation](https://github.com/freebsd/freebsd-src/blob/releng/11.4/sys/dev/usb/usb_generic.c)
and [PS5 USB observations](https://github.com/hebiii994/ps5-solobridge#readme).
A [RIFFMASTER log from PS5SX2](https://github.com/Swordpdf/PS5SX2/issues/103)
shows a 64-byte report on a PS5 with firmware 13.60 and also documents
that some processes cannot read the endpoint.

Poll regularly and consume each valid report in order. A temporary lack of
data leaves the last state held. An unplug, read failure or two seconds with
no valid reports clears the connection. The caller should release any held
inputs when `connected()` becomes false. The timeout assumes the receiver
keeps sending reports at rest.

## Verification

The reader was cross-compiled and linked as a test ELF using the public
PS5 payload SDK v0.50. Host tests exercise synthetic descriptors, including
composite devices, truncated data and ambiguous endpoints. The transport has
also been exercised with simulated I/O. Physical receiver access, button
behavior and timing still need confirmation on a PS5.
