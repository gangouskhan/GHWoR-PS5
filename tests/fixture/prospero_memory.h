#pragma once
// Keep the host toolchain and ABI, but compile the PS5 guest memory branches.
#include <rex/platform.h>
#undef REX_PLATFORM_PROSPERO
#define REX_PLATFORM_PROSPERO 1
