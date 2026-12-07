#pragma once
#include <array>

// The keys that play a Chords track's strips (white keys, strip 1 first): the middle zone, the
// low and high zones by octave, the bass, and the zone keys that name the next middle press's
// zone. ChordPlayer reads them; so does the typing keyboard's chord layout.
namespace chordtriggers {

constexpr std::array<int, 8> ChordKeys{60, 62, 64, 65, 67, 69, 71, 72};
constexpr std::array<int, 8> BassKeys{36, 38, 40, 41, 43, 45, 47, 48};
constexpr std::array<int, 8> LowChordKeys{12, 14, 16, 17, 19, 21, 23, 24};
constexpr std::array<int, 8> HighChordKeys{84, 86, 88, 89, 91, 93, 95, 96};
constexpr std::array<int, 3> ZoneKeys{42, 44, 46};

} // namespace chordtriggers
