#include "topBar/toolsMenu/chordAnalyzer/chordplacement.h"

#include "common/session/project.h"
#include "instruments/chords/chordplayer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace analysis {

namespace {

constexpr std::string_view ChordsType = "Chords";

std::string leftOutText(const ChordAnalysis& result)
{
    const int left = int(commonChords(result).size()) - int(chords::Settings{}.chords.size());
    if (left <= 0) return {};
    return " " + std::to_string(left) + " less played chord" + (left == 1 ? "" : "s") + " did not fit.";
}

} // namespace

std::vector<Target> chordTargets(const Project* project)
{
    std::vector<Target> list{{NewChordsTarget, "New Chords track"}};
    if (!project) return list;
    for (const auto& track : project->tracks())
        if (track->type == ChordsType) list.push_back({track->id, track->name});
    return list;
}

std::string chordTargetProblem(const ChordAnalysis* result, const Project& project, int target)
{
    if (!result) return std::string(AnalyseFirst);
    if (commonChords(*result).empty()) return "No chords were found.";
    if (target >= 0) {
        const auto* track = project.findTrack(target);
        if (!track || track->type != ChordsType) return "Choose a Chords track.";
    }
    return {};
}

std::string newChordsTrackType(int target) { return target < 0 ? std::string(ChordsType) : std::string(); }

chords::Settings chordStrips(const ChordAnalysis& result, const chords::Settings& current)
{
    const auto common = commonChords(result);
    auto settings = current;
    for (std::size_t i = 0; i < settings.chords.size(); ++i) settings.chords[i] = i < common.size() ? common[i] : std::string();
    settings.key = result.key;
    return settings;
}

ChordClipPlan chordClipPlan(const ChordAnalysis& result, const chords::Settings& strips, const Project& project,
                            std::int64_t analysedStart)
{
    const auto& tempo = project.tempo();
    const auto beatAt = [&](double seconds) {
        return tempo.beatAt(analysedStart + std::int64_t(std::llround(seconds * tempo.sampleRate())));
    };
    ChordClipPlan plan;
    double first = -1.0, last = 0.0;
    for (const auto& span : result.chords) {
        if (span.root < 0) continue;
        const auto at = std::find(strips.chords.begin(), strips.chords.end(), span.name);
        if (at == strips.chords.end()) continue;
        const double from = std::max(0.0, beatAt(span.fromSeconds)), to = beatAt(span.toSeconds);
        if (to - from < 1e-6) continue;
        if (first < 0.0) first = from;
        MidiNote note;
        note.id = int(plan.notes.size()) + 1;
        note.note = ChordPlayer::ChordKeys[std::size_t(at - strips.chords.begin())];
        note.startBeat = from - first;
        note.lengthBeats = to - from;
        note.velocity = 100;
        plan.notes.push_back(note);
        last = to;
    }
    plan.start = first;
    plan.length = last - first;
    return plan;
}

std::string chordsPlacedText(const ChordAnalysis& result, bool clip, bool hadNotes, bool clipMade, const std::string& moved)
{
    const auto leftOut = leftOutText(result);
    if (!clip) return "The chords are on the track's strips." + leftOut + moved;
    if (!hadNotes) return "The chords are on the strips; no clip could be made." + leftOut + moved;
    if (!clipMade) return "The chords are on the strips; the clip could not be made (not while recording).";
    return "The chords are on the strips, with a clip that plays them." + leftOut + moved;
}

std::string chartText(const ChordAnalysis* result)
{
    if (!result) return {};
    std::string text = "Key: " + chords::keyName(result->key);
    char buffer[64];
    if (result->hasBeat) {
        std::snprintf(buffer, sizeof buffer, "   %g BPM   %d/%d", std::round(result->bpm * 10.0) / 10.0, result->numerator,
                      result->denominator);
        text += buffer;
    }
    long line = -1;
    for (const auto& c : result->chords) {
        const long at = long(c.fromSeconds / ChartLineSeconds);
        if (at != line) {
            line = at;
            const int seconds = int(at * ChartLineSeconds);
            std::snprintf(buffer, sizeof buffer, "\n%d:%02d ", seconds / 60, seconds % 60);
            text += buffer;
        }
        text += "  " + (c.root < 0 ? std::string("-") : c.name);
    }
    return text + '\n';
}

} // namespace analysis
