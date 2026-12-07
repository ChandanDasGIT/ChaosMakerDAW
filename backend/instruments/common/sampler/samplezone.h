#pragma once
#include "common/core/audiodata.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

// A zone's sample as the sampler keeps it. When every value is a 16-bit one (value * 32768 a
// whole number from -32768 to 32767, as a 16-bit file decodes) it is kept as 16-bit, half the
// memory of float, and read back as exactly the same float; anything else stays float.
struct SampleAudio {
    double sampleRate = 48000.0;
    std::int64_t frames = 0;
    std::vector<std::vector<std::int16_t>> pcm16;      // one of the two holds the channels
    std::vector<std::vector<float>> pcmFloat;

    std::size_t channelCount() const noexcept { return pcm16.empty() ? pcmFloat.size() : pcm16.size(); }
    float at(std::size_t channel, std::int64_t index) const noexcept
    {
        return pcm16.empty() ? pcmFloat[channel][std::size_t(index)]
                             : float(pcm16[channel][std::size_t(index)]) * (1.0f / 32768.0f);
    }
    std::size_t bytes() const noexcept
    {
        std::size_t n = 0;
        for (const auto& c : pcm16) n += c.size() * sizeof(std::int16_t);
        for (const auto& c : pcmFloat) n += c.size() * sizeof(float);
        return n;
    }

    static bool fits16(const std::vector<std::vector<float>>& channels) noexcept
    {
        for (const auto& c : channels)
            for (const float v : c) {
                const float scaled = v * 32768.0f;
                if (!(scaled >= -32768.0f && scaled <= 32767.0f) || scaled != std::nearbyint(scaled)
                    || (v == 0.0f && std::signbit(v)))
                    return false;
            }
        return true;
    }

    static std::shared_ptr<const SampleAudio> from(const AudioData& audio)
    {
        auto out = std::make_shared<SampleAudio>();
        out->sampleRate = audio.sampleRate;
        out->frames = audio.frames;
        for (const auto& c : audio.channels) out->frames = std::min<std::int64_t>(out->frames, std::int64_t(c.size()));
        if (audio.channels.empty()) out->frames = 0;
        if (fits16(audio.channels)) {
            out->pcm16.reserve(audio.channels.size());
            for (const auto& c : audio.channels) {
                auto& into = out->pcm16.emplace_back(std::size_t(out->frames));
                for (std::size_t i = 0; i < into.size(); ++i) into[i] = std::int16_t(std::lrint(c[i] * 32768.0f));
            }
        } else {
            out->pcmFloat.reserve(audio.channels.size());
            for (const auto& c : audio.channels) out->pcmFloat.emplace_back(c.begin(), c.begin() + out->frames);
        }
        return out;
    }
    static std::shared_ptr<const SampleAudio> from(const std::shared_ptr<const AudioData>& audio)
    {
        return audio ? from(*audio) : nullptr;
    }
};

// One region of an SFZ file.
struct SampleZone {
    using VelocityCurve = std::array<float, 128>;         // gain for each velocity, 0..1

    std::shared_ptr<const SampleAudio> audio;
    int loKey = 0, hiKey = 127, rootKey = 60;
    int loVelocity = 0, hiVelocity = 127;
    int roundRobinLength = 1, roundRobinPosition = 1;
    int group = 0, offBy = 0;                             // an open hi-hat is choked by the closed one
    bool silent = false;                                  // sample=*silence: chokes its group, sounds nothing, needs no audio
    bool releaseTrigger = false;
    bool oneShot = false;                                 // note-off is ignored: plays to the end (drums)
    bool looping = false;
    std::int64_t loopStart = 0, loopEnd = 0;
    std::int64_t offset = 0;                              // first sample frame played
    float delaySeconds = 0.0f;                            // silence before the sample starts (mic distance)
    float tuneCents = 0.0f, volumeDb = 0.0f, pan = 0.0f;
    float attack = 0.0f, decay = 0.0f, sustain = 1.0f, release = 0.05f;
    float hold = 0.0f;                                    // seconds at full level after the attack
    std::shared_ptr<const VelocityCurve> velocityCurve;   // none: gain is (velocity / 127)^2

    // A 2-pole filter on the sample (SFZ cutoff with fil_type lpf_2p, or hpf_2p when highPass);
    // 0 Hz: no filter.
    float cutoffHz = 0.0f;
    float resonanceDb = 0.0f;                             // peak at the cutoff, 0 dB = Butterworth
    bool highPass = false;

    // Voices of one key: with notePolyphony n, a new voice of this zone's group on the same
    // key fades the older ones past n (a piano string struck again). 0: no limit.
    int notePolyphony = 0;
    float offSeconds = 0.005f;                            // how long this zone takes to fade when cut (off_time)

    // The sustain pedal the classic way: while controller sustainCc is at 64 or more, a let-go
    // key keeps sounding until the pedal comes up.
    int sustainCc = 64;

    // A controller the player moves while notes sound (the loader's live controllers, e.g. the
    // sustain pedal). liveCc >= 0: the zone only starts while that controller is within
    // [liveLo, liveHi] (a string-resonance layer with the pedal down).
    int liveCc = -1, liveLo = 0, liveHi = 127;
    // releaseCc >= 0: the release lasts release + releaseCcSeconds * curve[value of releaseCc]
    // (a pedal that lengthens the release); with dynamicRelease a release already under way
    // follows the controller as it moves (half pedalling).
    using ControllerCurve = std::array<float, 128>;
    int releaseCc = -1;
    float releaseCcSeconds = 0.0f;
    std::shared_ptr<const ControllerCurve> releaseCcCurve; // none: linear
    bool dynamicRelease = false;

    // Release seconds for a controller value (0..127) of releaseCc.
    float releaseFor(int controller) const noexcept
    {
        if (releaseCc < 0) return release;
        const int v = controller < 0 ? 0 : controller > 127 ? 127 : controller;
        const float shape = releaseCcCurve ? (*releaseCcCurve)[std::size_t(v)] : float(v) / 127.0f;
        const float seconds = release + releaseCcSeconds * shape;
        return seconds > 0.0f ? seconds : 0.0f;
    }
};
