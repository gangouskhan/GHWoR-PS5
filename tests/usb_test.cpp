#include "gh/usb.h"
#include "fixture/xplorer.h"

#include <stdio.h>
#include <string.h>

using gh::usb_detail::guitar_endpoint;
using gh::usb_detail::xplorer_endpoint;

#define CHECK(expr) do { \
  if (!(expr)) { fprintf(stderr, "USB test line %d failed: %s\n", __LINE__, #expr); return 1; } \
} while (0)

int main() {
  // Synthetic composite guitar with a microphone, a HID output and HID IN.
  const uint8_t config[] = {
      9, 2, 57, 0, 2, 1, 0, 0x80, 50,
      9, 4, 0, 0, 1, 1, 2, 0, 0,
      7, 5, 0x83, 1, 64, 0, 1,
      9, 4, 3, 0, 2, 3, 0, 0, 0,
      9, 0x21, 0x11, 1, 0, 1, 0x22, 0x80, 0,
      7, 5, 0x02, 3, 64, 0, 4,
      7, 5, 0x81, 3, 64, 0, 4,
  };
  CHECK(guitar_endpoint(nullptr, sizeof(config)) == 0);
  gh::usb_detail::InputEndpoint input;
  CHECK(guitar_endpoint(config, sizeof(config), &input) == 1);
  CHECK(input.interface_id == 3 && input.index == 1 && input.address == 0x81 && input.packet == 64);
  uint8_t data[sizeof(config)];
  for (size_t length = 0; length < sizeof(config); ++length) {
    memcpy(data, config, sizeof(data));
    CHECK(guitar_endpoint(data, length) == 0);
    data[2] = static_cast<uint8_t>(length);
    CHECK(guitar_endpoint(data, length) == 0);
  }

  struct Edit { size_t offset; uint8_t value; };
  constexpr Edit edits[] = {
      {0, 0}, {1, 1}, {9, 255}, {25, 8}, {28, 1},  // malformed or alternate
      {29, 0}, {30, 8}, {31, 1}, {32, 2},          // empty, storage, boot, mouse
      {34, 0}, {34, 1}, {43, 6}, {45, 0x82},       // short or duplicate IN
      {50, 9}, {52, 0}, {52, 0x80}, {52, 0x91},    // control, OUT or reserved
      {53, 2}, {54, 63}, {54, 129}, {55, 1},       // bulk or wrong packet size
  };
  for (const Edit edit : edits) {
    memcpy(data, config, sizeof(data));
    data[edit.offset] = edit.value;
    CHECK(guitar_endpoint(data, sizeof(data)) == 0);
  }
  memcpy(data, config, sizeof(data));
  data[52] = 0x8f;
  data[54] = 128;
  CHECK(guitar_endpoint(data, sizeof(data)) == 15);
  CHECK(!xplorer_endpoint(config, sizeof(config)));
  CHECK(!guitar_endpoint(xplorer_config, sizeof(xplorer_config)));
  CHECK(xplorer_endpoint(xplorer_config, sizeof(xplorer_config)) == 1);
  for (size_t n = 0; n < sizeof(xplorer_config); ++n)
    CHECK(!xplorer_endpoint(xplorer_config, n));
  constexpr Edit malformed[] = {
      {4, 0}, {5, 0}, {9, 1}, {11, 1}, {12, 1}, {13, 1}, {14, 3}, {15, 0}, {16, 3},
      {18, 4}, {19, 0x22}, {20, 0}, {21, 2}, {22, 1}, {35, 6}, {37, 0x83}, {38, 2},
      {39, 16}, {40, 1}, {41, 0}, {44, 0x81}, {44, 3}, {51, 0}, {102, 12},
  };
  for (const auto edit : malformed) {
    uint8_t bad[sizeof(xplorer_config)];
    memcpy(bad, xplorer_config, sizeof(bad));
    bad[edit.offset] = edit.value;
    CHECK(!xplorer_endpoint(bad, sizeof(bad)));
  }
  puts("USB guitar descriptor tests passed");
}
