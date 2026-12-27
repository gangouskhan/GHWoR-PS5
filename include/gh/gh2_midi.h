#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace launcher {
struct CustomSong;
}

namespace gh::legacy {

// Read a Guitar Hero II disc MIDI. Select co-op lead only with its matching
// audio bank. The chart's optional HOPO override is in ticks at 480 PPQN.
launcher::CustomSong gh2_chart(std::span<const uint8_t> bytes, const std::string& id);
launcher::CustomSong gh2_chart(std::span<const uint8_t> bytes, const std::string& id,
                               bool coop, unsigned hopo_ticks = 170);

}  // namespace gh::legacy
