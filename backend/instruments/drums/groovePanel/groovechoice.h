#pragma once

#include "instruments/drums/groovePanel/drumgroove.h"

#include <string>
#include <string_view>
#include <vector>

class TempoMap;
class TrackList;

// The groove panel's rules: the meter grooves are matched to, the order they are listed in,
// where an insert goes, which clip can become a groove, and the panel's messages.
namespace groovechoice {

inline constexpr std::string_view FolderName = "grooves";

struct Meter {
    int numerator = 4, denominator = 4;
    double barBeats() const { return numerator * 4.0 / denominator; }
    std::string text() const { return std::to_string(numerator) + "/" + std::to_string(denominator); }
};
// The meter at the playhead (`tempo` null: the engine's), 4/4 when it is not one grooves use.
Meter meterAt(const TempoMap* tempo, double playheadBeat, int engineNumerator, int engineDenominator);

// The project's meter first, then the store's order (factory, then user).
std::vector<drumgroove::Groove> listed(std::vector<drumgroove::Groove> all, const Meter& meter);
bool matches(const drumgroove::Groove& groove, const Meter& meter);

double insertBeat(const TempoMap& tempo, double playheadBeat);   // the start of the playhead's bar
std::string insertProblem(bool drumTrack, bool found, std::string_view name, int bars);   // "" when fine

// The selected clip when it is a pattern clip with notes on this track, else -1.
int savableClip(const TrackList& tracks, int trackId);

inline constexpr std::string_view NotAdded = "The groove could not be added (is the track recording?).";
inline constexpr std::string_view SelectClip = "Select a drum clip with notes on this track first.";

} // namespace groovechoice
