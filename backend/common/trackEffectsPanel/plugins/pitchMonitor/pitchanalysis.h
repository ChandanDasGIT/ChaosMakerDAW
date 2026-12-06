#pragma once

#include "common/trackEffectsPanel/plugins/pitchMonitor/pitchtracker.h"
#include "common/transport/tempomap.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

class Processor;
class TrackList;

// The pitch of a track's (or one clip's) recorded audio over the song, for the Pitch Monitor
// page (restMap G18). collect() reads the audio on the thread that owns the TrackList (the
// clips as they play: trims, offsets, the active take, reversed clips, clip gain; no effects);
// analyse() can then run on any thread.
namespace pitchanalysis {

// One stretch of audio in song samples: the clips' spans, overlapping ones merged.
struct Segment {
    std::int64_t start = 0;
    std::vector<float> mono;
};

// One 10 ms frame at its song sample (the page turns it into beats, so a tempo change needs no
// new analysis). midi 0: no pitch there (a gap in the line).
struct Point {
    std::int64_t sample = 0;
    float midi = 0.0f;
    float clarity = 0.0f;
};

// Spans longer than this are read in pieces (TrackList::ownerAudio reads at most 10 minutes).
constexpr double MaxPieceSeconds = 300.0;

std::vector<Segment> collect(const TrackList& tracks, int effectsId);

// The audio as the Pitch Monitor hears it: each clip through its own effects, then (unless its
// effects were recorded with it) through the track's effects before the monitor. Every effect
// is a fresh copy with the owner's settings. The pedalboard lives outside the project: pass a
// copy of the track's to have it heard (none: GuitarSuite is left out). collectAsHeard() reads
// on the thread that owns the TrackList; render() works on any thread.
using Chain = std::vector<std::shared_ptr<Processor>>;
struct Part {                       // one clip's audio within one segment
    std::size_t segment = 0;
    std::int64_t offset = 0;        // from the segment's start
    std::vector<float> mono;
    std::shared_ptr<Chain> chain;   // the clip's effects; none: plays as recorded
    bool throughTrack = true;       // false: the clip's effects were recorded with it
};
struct Heard {
    std::vector<Segment> segments;  // as collect(); filled by render() when parts are given
    std::vector<Part> parts;
    Chain track;                    // the track's effects before the monitor
    TempoMap tempo;
};
Heard collectAsHeard(const TrackList& tracks, int effectsId, std::shared_ptr<Processor> guitarSuite = nullptr);
// The segments with every effect applied (delays compensated, as in playback). Empty when
// cancelled.
std::vector<Segment> render(Heard heard, const std::atomic<bool>* cancel = nullptr);
// Every segment's frames in song order, with a gap point after each segment. Empty when
// cancelled.
std::vector<Point> analyse(const std::vector<Segment>& segments, double sampleRate,
                           const std::atomic<bool>* cancel = nullptr);

} // namespace pitchanalysis
