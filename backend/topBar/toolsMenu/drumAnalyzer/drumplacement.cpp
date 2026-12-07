#include "topBar/toolsMenu/drumAnalyzer/drumplacement.h"

#include "common/session/project.h"
#include "instruments/common/instrumentcatalog.h"
#include "instruments/drums/groovePanel/drumgroove.h"

#include <algorithm>
#include <cmath>

namespace analysis {

namespace {

int rowOf(int key) noexcept { return key == KickKey ? 0 : key == SnareKey ? 1 : 2; }

bool hasGrid(const DrumAnalysis* r) noexcept { return r && r->pattern.gridQuarters > 0.0; }

std::string trimmed(std::string s)
{
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

} // namespace

std::vector<PreviewCell> previewCells(const DrumAnalysis* result)
{
    std::vector<PreviewCell> cells;
    if (!hasGrid(result)) return cells;
    const auto& p = result->pattern;
    const int columns = previewColumns(result);
    for (const auto& n : p.notes) {
        const int column = int(std::lround(n.startBeat / p.gridQuarters));
        if (column >= columns) break;
        cells.push_back({rowOf(n.note), column, n.velocity});
    }
    return cells;
}

int previewColumns(const DrumAnalysis* result) noexcept
{
    if (!hasGrid(result)) return 0;
    return int(std::lround(PreviewBars * result->pattern.barQuarters() / result->pattern.gridQuarters));
}

int columnsPerBeat(const DrumAnalysis* result) noexcept
{
    if (!hasGrid(result)) return 4;
    return std::max(1, int(std::lround(1.0 / result->pattern.gridQuarters)));
}

DrumSummary drumSummary(const DrumAnalysis* result) noexcept
{
    if (!result) return {};
    const auto& p = result->pattern;
    return {p.bpm, p.numerator, p.denominator, p.bars, p.kicks, p.snares, p.hats};
}

std::vector<Target> drumTargets(const Project* project)
{
    std::vector<Target> list{{NewDrumsTarget, "New Drums track"}, {NewElectronicDrumsTarget, "New Electronic Drums track"}};
    if (!project) return list;
    for (const auto& track : project->tracks())
        if (instrumentcatalog::isDrumKit(track->type)) list.push_back({track->id, track->name});
    return list;
}

DrumClipPlan drumClipPlan(const DrumAnalysis* result, const Project& project, std::int64_t analysedStart, int target)
{
    DrumClipPlan plan;
    if (!result) { plan.error = std::string(AnalyseFirst); return plan; }
    const auto& p = result->pattern;
    if (p.notes.empty() || p.bars <= 0) { plan.error = "No drum hits were found."; return plan; }
    if (target == NewDrumsTarget) plan.newTrackType = "Drums";
    else if (target == NewElectronicDrumsTarget) plan.newTrackType = "Electronic Drums";
    else {
        const auto* track = project.findTrack(target);
        if (!track || !instrumentcatalog::isDrumKit(track->type)) { plan.error = "Choose a drum track."; return plan; }
    }
    const auto& tempo = project.tempo();
    const double scale = p.secondsPerQuarter * tempo.bpm() / 60.0;
    const double barBeats = p.barQuarters() * scale;
    double start = tempo.beatAt(analysedStart + std::int64_t(std::llround(p.firstBarSeconds * tempo.sampleRate())));
    double cut = 0.0;
    if (start < 0.0) {
        cut = std::ceil(-start / barBeats - 1e-9) * barBeats;
        start += cut;
    }
    for (const auto& n : p.notes) {
        MidiNote m = n;
        m.startBeat = n.startBeat * scale - cut;
        m.lengthBeats = n.lengthBeats * scale;
        m.selected = false;
        if (m.startBeat < -1e-9) continue;
        m.startBeat = std::max(0.0, m.startBeat);
        m.id = int(plan.notes.size()) + 1;
        plan.notes.push_back(m);
    }
    plan.start = start;
    plan.length = p.bars * barBeats - cut;
    if (plan.notes.empty() || plan.length <= 0.0) plan.error = "No drum hits lie after the song's start.";
    return plan;
}

GroovePlan groovePlan(const DrumAnalysis* result, std::string_view name)
{
    if (!result) return {std::nullopt, std::string(AnalyseFirst)};
    const auto clean = drumgroove::cleanName(name);
    if (!clean)
        return {std::nullopt, "Give the groove a name (up to " + std::to_string(drumgroove::MaxNameLength) + " characters, no slashes)."};
    const auto& p = result->pattern;
    if (!drumgroove::validMeter(p.numerator, p.denominator)) return {std::nullopt, "This time signature cannot be a groove."};
    drumgroove::Groove groove;
    groove.name = *clean;
    groove.numerator = p.numerator;
    groove.denominator = p.denominator;
    groove.bars = std::clamp(std::min(PreviewBars, p.bars), 1, drumgroove::MaxBars);
    groove.notes = typicalBars(p, groove.bars);
    if (groove.notes.empty()) return {std::nullopt, "No drum hits were found."};
    return {std::move(groove), {}};
}

std::string grooveSavedText(const std::string& name)
{
    return "Saved the groove “" + name + "”: it is in the drum pages' grooves.";
}

std::string suggestedGrooveName(std::string label)
{
    static constexpr std::string_view Suffix = " groove";
    auto name = trimmed(std::move(label));
    if (name.empty()) name = "Analysed";
    std::size_t cut = std::min(name.size(), drumgroove::MaxNameLength - Suffix.size());
    while (cut > 0 && cut < name.size() && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut;   // whole UTF-8 characters
    name = trimmed(name.substr(0, cut)) + std::string(Suffix);
    std::replace(name.begin(), name.end(), '/', ' ');
    std::replace(name.begin(), name.end(), '\\', ' ');
    return name;
}

} // namespace analysis
