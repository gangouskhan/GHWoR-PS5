#pragma once
#include "gh/guitar.h"
#include "gh/usb.h"

namespace gh::guitar {
// Registration completes on the UI thread before the ReXGlue input thread
// starts. That thread then owns the selected reader for the whole session.
UsbGuitar* registered_usb() noexcept;
bool registered_pad() noexcept;
bool read_pad(GuitarState& sample) noexcept;
uint16_t paired_receiver() noexcept;
void usb_state(UsbGuitar& reader, GuitarState* sample) noexcept;
void release() noexcept;
}  // namespace gh::guitar
