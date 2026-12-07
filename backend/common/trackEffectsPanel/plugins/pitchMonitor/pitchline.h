#pragma once

#include "common/trackEffectsPanel/plugins/mixFx/mixfxspec.h"
#include "common/trackEffectsPanel/plugins/pitchMonitor/musickey.h"
#include "common/trackEffectsPanel/plugins/pitchMonitor/pitchanalysis.h"
#include "common/trackEffectsPanel/plugins/pitchMonitor/pitchmonitor.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

class Project;
class TempoMap;

// The pitch monitor page's rules: which effects it hears, the key it compares against, the
// reading it shows, the recorded line and the live line drawn while the song runs.
namespace pitchline {

constexpr int PollMs = 33;
constexpr int SettleMs = 250;      // a drag sends many changes: analyse after the last
constexpr int HoldMs = 250;        // a reading stays this long after the voice stops

// The track whose monitor it is (a clip's effects belong to their track); -1 when none.
int ownerTrack(const Project& project, int effectsId);
// An effect of this type on `ownerId` reaches the monitor on track `monitorId`: a clip's
// effects all do; the track's own only those before the monitor.
bool beforeMonitor(const Project& project, int monitorId, int ownerId, std::string_view type);

struct Key {
    int tonic = 0;
    musickey::Scale scale = musickey::Scale::Chromatic;
};
Key keyOf(const std::optional<mixfx::Settings>& settings);

struct Reading {
    bool has = false;
    double pitch = 0.0;
    int note = -1;
    double cents = 0.0;
    bool operator==(const Reading&) const = default;
};
Reading reading(std::optional<double> pitch, const Key& key);
std::optional<double> pitchOf(const PitchMonitor::Reading& r);     // MIDI pitch, when voiced
bool readingOver(bool shown, bool sinceVoicedKnown, std::int64_t sinceVoicedMs);

struct Point {
    std::int64_t sample = 0;
    float midi = 0.0f;   // 0: a gap
};

// The recorded line, with its lowest and highest notes (C3..C5 shown when it has none).
struct Line {
    std::vector<Point> points;
    int lowest = 1, highest = 0;
    static Line from(const std::vector<pitchanalysis::Point>& analysed);
    bool hasNotes() const { return lowest <= highest; }
    int lowestShown() const { return hasNotes() ? lowest : 48; }
    int highestShown() const { return hasNotes() ? highest : 72; }
};

// The live line: the input while the song runs, gaps kept once, a new pass when the song
// went back more than a second, at most MaxPoints.
class LiveLine {
public:
    static constexpr std::size_t MaxPoints = 60000;   // 10 minutes
    bool add(const PitchMonitor::Reading& r);         // true when the line changed
    bool clear();
    bool coveredBy(const Line& line) const;           // the recorded line now holds this take
    const std::vector<Point>& points() const { return m_points; }

private:
    std::vector<Point> m_points;
};

// A line between two beats for drawing: (beat, midi, cents off the key) per point, thinned to
// about maxPoints but keeping every gap, with one point beyond each side.
std::vector<double> drawn(const std::vector<Point>& points, const TempoMap& tempo, double fromBeat, double toBeat,
                          int maxPoints, const Key& key);

} // namespace pitchline
