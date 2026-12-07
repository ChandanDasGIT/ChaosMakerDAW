#include "instruments/drums/groovePanel/groovechoice.h"

#include "common/session/tracklist.h"
#include "common/transport/tempomap.h"

#include <algorithm>

namespace groovechoice {

Meter meterAt(const TempoMap* tempo, double playheadBeat, int engineNumerator, int engineDenominator)
{
    Meter m{engineNumerator, engineDenominator};
    if (tempo) {
        const auto& section = tempo->sectionAt(std::max(0.0, playheadBeat));
        m = {section.numerator, section.denominator};
    }
    return drumgroove::validMeter(m.numerator, m.denominator) ? m : Meter{};
}

bool matches(const drumgroove::Groove& g, const Meter& m)
{
    return g.numerator == m.numerator && g.denominator == m.denominator;
}

std::vector<drumgroove::Groove> listed(std::vector<drumgroove::Groove> all, const Meter& meter)
{
    std::stable_partition(all.begin(), all.end(), [&](const drumgroove::Groove& g) { return matches(g, meter); });
    return all;
}

double insertBeat(const TempoMap& tempo, double playheadBeat) { return tempo.barStartAt(std::max(0.0, playheadBeat)); }

std::string insertProblem(bool drumTrack, bool found, std::string_view name, int bars)
{
    if (!drumTrack) return "Pick a drum track first.";
    if (!found) return "There is no groove named \"" + std::string(name) + "\".";
    if (bars < 1 || bars > drumgroove::MaxRepeatBars)
        return "Choose 1 to " + std::to_string(drumgroove::MaxRepeatBars) + " bars.";
    return {};
}

int savableClip(const TrackList& tracks, int trackId)
{
    const int clip = tracks.selectedClipId();
    const auto* found = clip >= 0 ? tracks.findClip(trackId, clip) : nullptr;
    if (!found || !tracks.isPatternClip(*found) || tracks.clipNotes(trackId, clip).empty()) return -1;
    return clip;
}

} // namespace groovechoice
