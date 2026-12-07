#include "common/trackEffectsPanel/plugins/pitchMonitor/pitchline.h"

#include "common/session/project.h"
#include "common/trackEffectsPanel/plugins/pitchMonitor/pitchtracker.h"
#include "common/transport/tempomap.h"

#include <algorithm>
#include <cmath>

namespace pitchline {

int ownerTrack(const Project& project, int effectsId)
{
    int track = -1;
    if (project.clipOfEffects(effectsId, &track)) return track;
    return project.findTrack(effectsId) ? effectsId : -1;
}

bool beforeMonitor(const Project& project, int monitorId, int ownerId, std::string_view type)
{
    if (type == mixfx::PitchMonitor) return false;
    const auto* state = project.effects(ownerId);
    if (!state) return false;
    const bool own = ownerId == monitorId;
    if (!own) {
        int track = -1;
        if (!project.clipOfEffects(ownerId, &track) || track != monitorId) return false;
    }
    for (const auto& slot : state->effects) {
        if (own && slot.type == mixfx::PitchMonitor) return false;
        if (slot.type == type) return true;
    }
    return false;
}

Key keyOf(const std::optional<mixfx::Settings>& settings)
{
    const auto* spec = mixfx::find(mixfx::PitchMonitor);
    if (!settings || !spec) return {};
    return {int(mixfx::value(*spec, *settings, "key")), musickey::Scale(int(mixfx::value(*spec, *settings, "scale")))};
}

Reading reading(std::optional<double> pitch, const Key& key)
{
    if (!pitch) return {};
    const auto nearest = musickey::nearest(*pitch, key.tonic, key.scale);
    return {true, *pitch, nearest.note, nearest.cents};
}

std::optional<double> pitchOf(const PitchMonitor::Reading& r)
{
    return r.hz > 0.0f ? std::optional<double>(pitch::midiOf(r.hz)) : std::nullopt;
}

bool readingOver(bool shown, bool sinceVoicedKnown, std::int64_t sinceVoicedMs)
{
    return shown && (!sinceVoicedKnown || sinceVoicedMs > HoldMs);
}

Line Line::from(const std::vector<pitchanalysis::Point>& analysed)
{
    Line line;
    line.points.reserve(analysed.size());
    for (const auto& p : analysed) {
        line.points.push_back({p.sample, p.midi});
        if (p.midi <= 0.0f) continue;
        const int n = int(std::lround(p.midi));
        if (line.lowest > line.highest) line.lowest = line.highest = n;
        line.lowest = std::min(line.lowest, n);
        line.highest = std::max(line.highest, n);
    }
    return line;
}

bool LiveLine::add(const PitchMonitor::Reading& r)
{
    if (!r.playing) return false;
    bool changed = false;
    if (!m_points.empty() && r.songSample < m_points.back().sample - std::int64_t(48000)) changed = clear();   // a new pass
    const auto pitch = pitchOf(r);
    const float midi = pitch ? float(*pitch) : 0.0f;
    if (midi == 0.0f && (m_points.empty() || m_points.back().midi == 0.0f)) return changed;
    if (m_points.size() >= MaxPoints) return changed;
    m_points.push_back({r.songSample, midi});
    return true;
}

bool LiveLine::clear()
{
    if (m_points.empty()) return false;
    m_points.clear();
    return true;
}

bool LiveLine::coveredBy(const Line& line) const
{
    if (m_points.empty()) return false;
    const auto from = m_points.front().sample, to = m_points.back().sample;
    return std::any_of(line.points.begin(), line.points.end(),
                       [from, to](const Point& p) { return p.midi > 0.0f && p.sample >= from && p.sample <= to; });
}

std::vector<double> drawn(const std::vector<Point>& points, const TempoMap& tempo, double fromBeat, double toBeat,
                          int maxPoints, const Key& key)
{
    std::vector<double> out;
    if (points.empty() || !(toBeat > fromBeat)) return out;
    const std::int64_t from = tempo.sampleAt(std::max(0.0, fromBeat)), to = tempo.sampleAt(toBeat);
    auto first = std::lower_bound(points.begin(), points.end(), from, [](const Point& p, std::int64_t s) { return p.sample < s; });
    if (first != points.begin()) --first;
    auto last = std::upper_bound(first, points.end(), to, [](std::int64_t s, const Point& p) { return s < p.sample; });
    if (last != points.end()) ++last;
    const auto count = std::distance(first, last);
    const auto step = std::max<std::ptrdiff_t>(1, count / std::max(1, maxPoints));
    out.reserve(std::size_t(count / step + 8) * 3);
    for (auto it = first; it < last; ++it) {
        const bool gap = it->midi <= 0.0f;
        if (!gap && step > 1 && std::distance(first, it) % step != 0) continue;
        out.push_back(tempo.beatAt(it->sample));
        out.push_back(double(it->midi));
        out.push_back(gap ? 0.0 : musickey::nearest(it->midi, key.tonic, key.scale).cents);
    }
    return out;
}

} // namespace pitchline
