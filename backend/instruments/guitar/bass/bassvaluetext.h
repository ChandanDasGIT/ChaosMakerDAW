#pragma once

#include "instruments/guitar/bass/basssettings.h"

#include <string>
#include <string_view>

namespace bass {
std::string choiceTitle(std::string_view id);  // "slap" -> "Slap / pop"
std::string_view kindName(ControlKind kind);
inline bool toggleOn(double value) noexcept { return value >= 0.5; }   // a Toggle control's stored value   // "number", "integer", "toggle", "choice"

// The text a bass control shows for its value, by the control's kind: "percent", "seconds",
// "semitones", "db", "pluck", "blend"; any other kind shows the plain number.
std::string valueText(std::string_view kind, double value);
}
