#include "pianoRoll/stepgrid.h"
#include "pianoRoll/pianorollgrid.h"
#include "common/midi/notenames.h"
#include "common/session/project.h"

#include <algorithm>
#include <cmath>

namespace stepgrid {
namespace {

constexpr double SizeBeats[]{0.5, 0.25, 0.125};
constexpr double Tolerance = 1e-9;

bool startsIn(const MidiNote& n, int step, double stepBeats)
{
    const double from = step * stepBeats;
    return n.startBeat >= from - Tolerance && n.startBeat < from + stepBeats - Tolerance;
}

} // namespace

const std::vector<std::string>& sizeNames()
{
    static const std::vector<std::string> names{"1/8", "1/16", "1/32"};
    return names;
}

double sizeBeats(int sizeIndex)
{
    return sizeIndex >= 0 && sizeIndex < int(std::size(SizeBeats)) ? SizeBeats[sizeIndex] : SizeBeats[DefaultSize];
}

int stepCount(double lengthBeats, double stepBeats)
{
    if (!std::isfinite(lengthBeats) || !(stepBeats > 0)) return 1;
    return int(std::clamp(std::ceil(lengthBeats / stepBeats - Tolerance), 1.0, double(MaxSteps)));
}

bool startsBeat(int step, double stepBeats)
{
    const double at = step * stepBeats;
    return std::abs(at - std::round(at)) < Tolerance;
}

std::vector<Row> rows(const Track& track, const std::vector<MidiNote>& notes)
{
    std::vector<Row> out;
    for (int note = 127; note >= 0; --note)
        if (auto name = rowName(track, note); !name.empty()) out.push_back({note, std::move(name)});
    if (!out.empty()) return out;

    int low = 48, high = 48 + 23;                        // C3 to B4, so a click never moves the rows
    if (!notes.empty()) {
        const auto [lo, hi] = std::minmax_element(notes.begin(), notes.end(),
                                                  [](const MidiNote& a, const MidiNote& b) { return a.note < b.note; });
        low = std::min(low, lo->note - lo->note % 12);
        high = std::max(high, hi->note);
    }
    high = std::min({high, low + 47, 127});
    for (int note = high; note >= low; --note) out.push_back({note, notenames::name(note)});
    return out;
}

std::vector<Cell> cells(const std::vector<Row>& rows, const std::vector<MidiNote>& notes, double stepBeats, int steps)
{
    std::vector<Cell> out;
    if (!(stepBeats > 0)) return out;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        std::vector<int> loudest(std::size_t(std::max(steps, 0)), -1);
        for (const auto& n : notes) {
            if (n.note != rows[r].note || n.startBeat < -Tolerance) continue;
            const int step = int(std::floor(n.startBeat / stepBeats + Tolerance));
            if (step >= 0 && step < steps) loudest[std::size_t(step)] = std::max(loudest[std::size_t(step)], n.velocity);
        }
        for (int s = 0; s < steps; ++s)
            if (loudest[std::size_t(s)] >= 0) out.push_back({r, s, loudest[std::size_t(s)]});
    }
    return out;
}

std::vector<MidiNote> toggled(std::vector<MidiNote> notes, int note, int step, double stepBeats, int velocity)
{
    if (note < 0 || note > 127 || step < 0 || !(stepBeats > 0)) return notes;
    const auto on = [&](const MidiNote& n) { return n.note == note && startsIn(n, step, stepBeats); };
    if (std::any_of(notes.begin(), notes.end(), on)) {
        notes.erase(std::remove_if(notes.begin(), notes.end(), on), notes.end());
        return notes;
    }
    MidiNote added;
    added.note = note;
    added.startBeat = step * stepBeats;
    added.lengthBeats = stepBeats;
    added.velocity = std::clamp(velocity, 1, 127);
    notes.push_back(added);
    return notes;
}

std::optional<std::vector<MidiNote>> toggledRow(const Track& track, const std::vector<MidiNote>& notes, int row,
                                                int step, double stepBeats, int velocity)
{
    const auto list = rows(track, notes);
    if (row < 0 || row >= int(list.size()) || step < 0 || !(stepBeats > 0)) return std::nullopt;
    return toggled(notes, list[std::size_t(row)].note, step, stepBeats, velocity);
}

} // namespace stepgrid
