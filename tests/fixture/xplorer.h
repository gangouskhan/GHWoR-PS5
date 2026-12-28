#pragma once
#include <stdint.h>

// Synthetic composite based on the wired guitar's reported interfaces.
// Only interface 0 has controller input. Other interrupt inputs deliberately
// have the same packet size and must never be selected.
inline constexpr uint8_t xplorer_config[] = {
    9, 2, 111, 0, 4, 1, 0, 128, 100,
    9, 4, 0, 0, 2, 0xff, 0x5d, 1, 0,
    17, 0x21, 0x10, 1, 7, 0x24, 0x81, 20, 0, 0, 0, 0, 0, 2, 8, 0, 0,
    7, 5, 0x81, 3, 32, 0, 4, 7, 5, 2, 3, 32, 0, 8,
    9, 4, 1, 0, 4, 0xff, 0x5d, 3, 0,
    7, 5, 0x83, 3, 32, 0, 2, 7, 5, 4, 3, 32, 0, 4,
    7, 5, 0x85, 3, 32, 0, 64, 7, 5, 5, 3, 32, 0, 16,
    9, 4, 2, 0, 1, 0xff, 0x5d, 2, 0, 7, 5, 0x86, 3, 32, 0, 16,
    9, 4, 3, 0, 0, 0xff, 0xfd, 0x13, 0,
};
static_assert(sizeof(xplorer_config) == xplorer_config[2]);
