#pragma once

#include "common/midi/midinote.h"
#include "instruments/chords/chordsettings.h"
#include "topBar/toolsMenu/chordAnalyzer/chordfinder.h"
#include "topBar/toolsMenu/drumAnalyzer/drumplacement.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class Project;

// What the chord analyzer makes from a result: the strips and key of a Chords track, a clip that
// presses the strips in time with the song, and the chart as text.
namespace analysis {

constexpr int NewChordsTarget = -1;
constexpr double ChartLineSeconds = 15.0;

// A new Chords track, then the project's Chords tracks.
std::vector<Target> chordTargets(const Project* project);

// Checks before anything changes: "" when the chords can go onto `target`.
std::string chordTargetProblem(const ChordAnalysis* result, const Project& project, int target);
std::string newChordsTrackType(int target);              // "" for a track the project has
inline constexpr std::string_view SelectSongClip = "Select the song's audio clip on the timeline first.";
inline constexpr std::string_view ChordsTrackNotAdded = "The Chords track could not be added.";

// The most played chords on the strips, with the key; the rest of `current` kept.
chords::Settings chordStrips(const ChordAnalysis& result, const chords::Settings& current);

// The clip: each chord's strip held for as long as the chord sounds, at its real time under
// the project's tempo now. Empty when no chord is on a strip.
struct ChordClipPlan {
    std::vector<MidiNote> notes;
    double start = 0.0, length = 0.0;
};
ChordClipPlan chordClipPlan(const ChordAnalysis& result, const chords::Settings& strips, const Project& project,
                            std::int64_t analysedStart);

// The page's message after putting the chords on a track. `clip`: whether a clip was asked for;
// `clipMade`: false when there were no notes or the track refused the clip.
std::string chordsPlacedText(const ChordAnalysis& result, bool clip, bool hadNotes, bool clipMade, const std::string& moved);
inline constexpr std::string_view NothingRead = "Nothing could be read from this clip.";

std::string chartText(const ChordAnalysis* result);

} // namespace analysis
