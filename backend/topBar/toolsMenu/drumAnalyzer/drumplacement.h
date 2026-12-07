#pragma once

#include "common/midi/midinote.h"
#include "instruments/drums/groovePanel/drumgroove.h"
#include "topBar/toolsMenu/common/analysedclip.h"
#include "topBar/toolsMenu/drumAnalyzer/drumtranscriber.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Project;


// What the drum analyzer page shows of a result and what it makes from it: the small preview
// grid, where the pattern can go, the pattern clip under the analysed audio and a groove.
namespace analysis {

constexpr int PreviewBars = 2;
constexpr int NewDrumsTarget = -1, NewElectronicDrumsTarget = -2;

struct PreviewCell {
    int row = 0;                          // 0 kick, 1 snare, 2 hi-hat
    int column = 0;
    int velocity = 0;
};
std::vector<PreviewCell> previewCells(const DrumAnalysis* result);
int previewColumns(const DrumAnalysis* result) noexcept;
int columnsPerBeat(const DrumAnalysis* result) noexcept;

// The found values, or the page's defaults without a result.
struct DrumSummary {
    double bpm = 0.0;
    int numerator = 4, denominator = 4, bars = 0, kicks = 0, snares = 0, hats = 0;
};
DrumSummary drumSummary(const DrumAnalysis* result) noexcept;

struct Target {
    int id = 0;
    std::string name;
};
// A new Drums track, a new Electronic Drums track, then the project's drum tracks.
std::vector<Target> drumTargets(const Project* project);

// The pattern as a clip on `target`, placed by the project's tempo now: the same beats when it is
// the found one, otherwise each hit at its real time. Bars before the song's start are left out.
struct DrumClipPlan {
    std::vector<MidiNote> notes;
    double start = 0.0, length = 0.0;
    std::string newTrackType;             // "" for a track the project has
    std::string error;                    // "" when it can be made
};
DrumClipPlan drumClipPlan(const DrumAnalysis* result, const Project& project, std::int64_t analysedStart, int target);
inline constexpr std::string_view SelectDrumClip = "Select an audio clip on the timeline first.";
inline constexpr std::string_view DrumTrackNotAdded = "The drum track could not be added.";
inline constexpr std::string_view DrumClipNotMade = "The clip could not be made (not while recording).";
inline constexpr std::string_view DrumClipMade = "The pattern is on the track.";
inline constexpr std::string_view NoBeatFound = "No beat could be found in this clip.";
inline constexpr std::string_view TempoOutOfRange = "That tempo is out of range.";

// The most typical bars as a groove named `name`, or why not.
struct GroovePlan {
    std::optional<drumgroove::Groove> groove;
    std::string error;
};
GroovePlan groovePlan(const DrumAnalysis* result, std::string_view name);
std::string grooveSavedText(const std::string& name);
std::string suggestedGrooveName(std::string label);

} // namespace analysis
