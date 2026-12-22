#pragma once
#include "common/core/audiodata.h"
#include "common/midi/midievent.h"
#include "common/processor/processor.h"
#include "common/transport/tempomap.h"
#include "common/engine/trackmeters.h"
#include "timeline/parameterenvelope.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

struct ClipRender {
    const AudioData* audio = nullptr;
    std::int64_t start = 0;                               // on the timeline
    std::int64_t length = 0;
    std::int64_t sourceOffset = 0;                        // into the file
    // Fades (restMap G8), in samples, already including the automatic crossfade where clips
    // overlap; fadeIn + fadeOut never exceeds length.
    std::int64_t fadeIn = 0;
    std::int64_t fadeOut = 0;
    float gain = 1.0f;
    bool effectsPrinted = true;
    // Clip effects (restMap R2), in order; empty for a plain clip. They run on this clip's audio
    // only, before the track's effects; their tails stop at the clip's end.
    std::vector<Processor*> chain{};
    // Delay compensation (restMap G13): the clip's effects' delay. The snapshot moves start
    // earlier by everything the clip goes through (its effects, and the track's when it plays
    // through them), so it is heard in time; its effects run on this long after its end so
    // their delayed output is not cut off.
    std::int64_t tail = 0;

    // The fade gain at a sample position on the timeline: equal-power (quarter sine), so two
    // clips crossfading over the same span keep an even loudness. 1 outside the fades.
    float fadeGainAt(std::int64_t position) const noexcept {
        const std::int64_t into = position - start;
        double gain = 1.0;
        if (fadeIn > 0 && into < fadeIn)
            gain *= std::sin(1.5707963267948966 * std::clamp(double(into) / double(fadeIn), 0.0, 1.0));
        const std::int64_t left = start + length - position;
        if (fadeOut > 0 && left < fadeOut)
            gain *= std::sin(1.5707963267948966 * std::clamp(double(left) / double(fadeOut), 0.0, 1.0));
        return float(gain);
    }
};

struct NoteRender {
    std::int64_t on = 0;
    std::int64_t off = 0;
    std::uint8_t key = 60;
    std::uint8_t velocity = 100;

    bool operator==(const NoteRender&) const = default;
};

// An effect control's envelope: which processor of the chain, which of its controls.
struct ControlLine {
    std::size_t processor = 0;
    int control = 0;
    automation::Parameter parameter;
    automation::VolumeEnvelope line;
    // How much later what this processor handles is heard: the delay of it and those after it.
    std::int64_t ahead = 0;
};

struct TrackRender {
    std::shared_ptr<TrackMeters> meters;
    int trackId = 0;
    float gain = 1.0f;
    float panLeft = 1.0f, panRight = 1.0f;                // pan law per channel, times gain
    automation::VolumeEnvelope envelope;                  // restMap G6: times gain; inactive = no effect
    automation::VolumeEnvelope pan;                       // levels 0 left .. 1 right; active: instead of panLeft / panRight
    bool muted = false, soloed = false;
    std::vector<ClipRender> clips;                        // sorted by start
    std::vector<NoteRender> notes;                        // sorted by on
    std::vector<NoteRender> noteOffs;                     // sorted by off
    std::vector<Processor*> chain;                        // instrument first, then inserts
    const Parameter* volumeDb = nullptr;
    const Parameter* mute = nullptr;
    const Parameter* solo = nullptr;
    int inputChannel = -1;                                // -1: none
    bool armed = false;
    bool monitoring = false;
    std::vector<Processor*> monitorChain;
    std::vector<ControlLine> chainLines, monitorLines;    // for chain and for monitorChain, active ones only
    // Folder tracks: busIn is a folder's own bus (what its tracks play into, its input instead
    // of clips); busOut the bus this track plays into (-1: the master). Indexes into buses.
    int busIn = -1;
    int busOut = -1;
    // Sidechain keys: keyOut, where this track leaves its sound for others' detectors
    // (-1: nobody listens); chainKeys, per chain processor, the key it hears (-1: none; shorter
    // than chain means none for the rest). Indexes into keys.
    int keyOut = -1;
    std::vector<int> chainKeys;
};

// One folder's mix for a block, two channels. Written only by the audio thread.
using BusAudio = std::array<std::array<float, 1024>, 2>;

// Flat, finished, read-only once it has been published. The keepAlive lists are why the audio thread
// never destroys anything: the last owner of an old clip or plugin is an old snapshot, freed on the UI thread.
struct EngineSnapshot {
    bool multiMonitor = false;
    std::int64_t playbackEnd = -1; // Negative: no automatic endpoint, including an empty arrangement.
    std::shared_ptr<TrackMeters> monitorMeters;
    Processor* inputStage = nullptr;                    // optional per-track trim and EQ
    std::vector<TrackRender> tracks;                    // a folder's tracks come before it
    std::vector<std::unique_ptr<BusAudio>> buses;
    std::vector<std::unique_ptr<BusAudio>> keys;
    std::vector<Processor*> masterChain;                // the old live guitar monitor chain
    // The master track's effects (restMap G9): run on the summed mix of all tracks, before the
    // master fader and before the metronome click is added.
    std::vector<Processor*> masterEffects;
    float masterGain = 1.0f;
    bool masterMuted = false;
    TempoMap tempo;
    std::vector<std::shared_ptr<const AudioData>> keepAudio;
    std::vector<std::shared_ptr<Processor>> keepProcessors;
};
