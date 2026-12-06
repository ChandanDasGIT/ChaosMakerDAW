#pragma once

#include <array>
#include <span>
#include <string>

// Chord shapes for the Chords track's guitars: one note per string, as a guitarist's left hand
// would hold them. Pure C++, allocation-free: the chord player calls it on the audio thread.
namespace chords::guitar {

constexpr int Strings = 6;
constexpr std::array<int, Strings> OpenKeys{40, 45, 50, 55, 59, 64};   // E2 A2 D3 G3 B3 E4

struct Shape {
    std::array<int, Strings> frets{-1, -1, -1, -1, -1, -1};   // -1: the string is not played
    int count = 0;                                              // strings played
    bool valid() const noexcept { return count > 0; }
    int key(int string) const noexcept;                         // -1 for a string not played
    int lowest() const noexcept;                                // the lowest string played, -1 for none
    int highest() const noexcept;
    bool operator==(const Shape&) const = default;
};

// The shape for a chord: `tones` are its pitch classes (root first, at most four), `bass` the
// pitch class at the bottom (the root, or a slash chord's bass). The zone sets where the hand is:
//   Low (0)     the five lower strings in open position: no high E, a darker sound
//   Middle (1)  open position, as most songs are strummed (x32010 for C, 320003 for G)
//   High (2)    the top four strings further up the neck (frets 5 to 12)
// Played strings are next to each other, at least three; the lowest note is the bass (High may
// put another chord tone at the bottom); every tone sounds, except a four-note chord's fifth;
// the left hand needs at most four fingers (a barre counts as one) over at most four frets.
// With `previous` valid, the shape nearest to it wins among the good ones (voice leading).
// An invalid shape if no shape fits.
Shape shapeFor(std::span<const int> tones, int bass, int zone, const Shape& previous) noexcept;

// "x32010" (fret numbers past 9 in brackets: "x(10)(12)").
std::string tab(const Shape& shape);

} // namespace chords::guitar
