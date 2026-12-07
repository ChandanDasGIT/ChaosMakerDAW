#pragma once

#include "instruments/synth/synthsettings.h"

#include <string>
#include <string_view>

namespace synth {
// What the page shows for a choice id ("lowpass24" -> "Low-pass 12 dB"; a division's index -> its name).
std::string choiceTitle(std::string_view key, std::string_view id);
std::string_view kindName(ControlKind kind);
inline bool toggleOn(double value) noexcept { return value >= 0.5; }   // a Toggle control's stored value   // "number", "integer", "toggle", "choice"

// The text a synth control shows for its value, by the control's kind: "percent", "hz", "time",
// "seconds", "octave", "semitones", "cents", "octaves", "db"; any other kind shows the plain number.
std::string valueText(std::string_view kind, double value);
}
