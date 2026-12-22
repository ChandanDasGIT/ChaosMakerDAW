#pragma once
#include "common/core/audioview.h"
#include "common/midi/midievent.h"
#include "common/processor/parameter.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

// A control's value for one block from an envelope, in place of its own setting.
struct AutomatedValue {
    int control = 0;                                      // its index among the processor's controls
    float value = 0.0f;
};

// Everything a processor gets for one block.
struct ProcessContext {
    AudioView audio;                                      // processed in place
    MidiBuffer* midi = nullptr;
    double sampleRate = 48000.0;
    std::int64_t samplePosition = 0;
    double beat = 0.0;                                    // quarter notes from the song start
    double bpm = 120.0;
    double beatsPerBar = 4.0;                             // in quarter notes: 6/8 is 3.0
    int timeSigNumerator = 4;
    int timeSigDenominator = 4;
    bool playing = false;
    // A sidechain key: another track's sound for this processor's detector, as many
    // frames as audio; null for none. Set per processor by the engine.
    const AudioView* key = nullptr;
    std::span<const AutomatedValue> automation{};         // set per processor by the engine, like key
};

// Every effect and instrument is one of these.
class Processor {
public:
    virtual ~Processor() = default;

    virtual std::string typeId() const = 0;               // "eq", "reverb": used by save files and the registry

    // UI or worker thread, never at the same time as process(). Allocate here.
    virtual void prepare(double sampleRate, int maxFrames) = 0;

    // Audio thread: no allocation, no locks, no files.
    virtual void reset() noexcept = 0;
    virtual void process(ProcessContext& context) noexcept = 0;

    virtual bool analysisOnly() const noexcept { return false; }
    virtual void analyseInput(ProcessContext&) noexcept {}

    virtual int latencySamples() const noexcept { return 0; }

    // True while the processor makes sound on its own with no note held and the transport
    // stopped (the Chords track's latched autoplay): the engine keeps running its track. Any thread.
    virtual bool keepsRunning() const noexcept { return false; }
    // True for an instrument played by chord trigger keys (the Chords track): the typing keyboard
    // switches to its chord layout while its keys reach this one. Any thread.
    virtual bool takesChordTriggers() const noexcept { return false; }

    std::span<const std::unique_ptr<Parameter>> parameters() const { return m_parameters; }

protected:
    Parameter& addParameter(std::string id, std::string name, float min, float max, float def, std::string unit = {}) {
        m_parameters.push_back(std::make_unique<Parameter>(std::move(id), std::move(name), min, max, def, std::move(unit)));
        return *m_parameters.back();
    }

private:
    std::vector<std::unique_ptr<Parameter>> m_parameters;
};

// How the engine runs a processor. One sample that is not a number (or is infinite) would stay
// in a filter's or a reverb's memory and keep its output bad until it is reset: such samples
// become silence and the processor starts over (its tail is cut, an instrument's voices stop).
// Audio thread.
inline void processSafely(Processor& processor, ProcessContext& context) noexcept
{
    processor.process(context);
    bool bad = false;
    for (int c = 0; c < context.audio.channelCount; ++c) {
        float* samples = context.audio.channel(c);
        for (int i = 0; i < context.audio.frames; ++i) {
            const bool finite = std::isfinite(samples[i]);
            bad |= !finite;
            samples[i] = finite ? samples[i] : 0.0f;
        }
    }
    if (bad) processor.reset();
}
