#pragma once

#include <string_view>

struct Track;

// The meter on a track card's right edge (as in Reaper's track panel): the track's output, or
// its input while it is armed or monitoring. A folder shows its bus output.
namespace trackmeter {
inline constexpr std::string_view Input = "input";
inline constexpr std::string_view Output = "output";
// Which of the track's level pairs the meter shows: Input or Output.
std::string_view source(const Track& track) noexcept;
}
