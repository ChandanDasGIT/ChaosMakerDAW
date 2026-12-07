#pragma once

#include "instruments/chords/rhythmpattern.h"

#include <string_view>

// The Chords track's guitar autoplay: strums and fingerpicking on the strip's chord shape
// (guitarvoicer.h), two bars at a time, for any time signature. Built from the meter's own
// pulses (eighths; sixteenths for the finer picking) and groups, so 4/4, 3/4, 6/8 and 7/8 each
// get their own feel. Every note rings until its string is struck again or the hand changes
// chord, as on a real guitar. Allocation-free, like rhythmpattern.h.
//   1 Strum        Down-up, Calypso, Eighths, Half-time
//   2 Boom-chick   bass and strum: Boom-chick, Boom-chicka, Alternating, Train
//   3 Ballad       slow strums: Whole, Halves, Ballad, Rake
//   4 Travis       thumb alternating on the beats, fingers between: Basic, Pinch, Rolling, Swing
//   5 Arpeggio     set figures, the thumb on each group: Rising, Up and down, Folk, Wide
//   6 Classical    sixteenth-note picking: p-i-m-a, Descending, Pinch and roll, Tremolo
//   7 Rhythm       written-out strums: Folk, Pop sixteenths, Reggae, Shuffle
// Down-strokes go from the lowest string of the shape to the highest; up-strokes from the top
// string down over the top three or four strings; the strings of a strum are a few ms apart.
namespace chords {

constexpr int GuitarModes = 8;            // Off and the seven styles above

// A Kind::String step's `degree`: the string it picks in the shape.
enum StringRole {
    RoleBass = 0,                         // the shape's lowest string (the bass note)
    RoleAltBass = 1,                      // the thumb's other string (two up in a 5- or 6-string shape)
    RoleThird = 2,                        // the third string from the top of the shape
    RoleSecond = 3,                       // the second from the top
    RoleTop = 4,                          // the top string
};

// Two bars of guitar autoplay `mode` (1 .. 7) and `variation` (0 .. Variations-1). The bass area
// (Part::Bass) keeps the thumb only (strums give the bass on each group); bass with chords off
// (Part::RightHand) leaves the two lowest strings out of the strums and drops the thumb.
void buildGuitarPattern(int mode, int variation, int numerator, int denominator, Part part, Pattern& out) noexcept;

// "Off", "Strum", "Boom-chick", ... ; one line on each; the variations' names and lines.
std::string_view guitarAutoplayName(int mode) noexcept;
std::string_view guitarAutoplayDescription(int mode) noexcept;
std::string_view guitarVariationName(int mode, int variation) noexcept;
std::string_view guitarVariationDescription(int mode, int variation) noexcept;

} // namespace chords
