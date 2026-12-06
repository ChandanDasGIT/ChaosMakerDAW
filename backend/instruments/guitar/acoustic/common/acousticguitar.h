#pragma once
#include "instruments/guitar/acoustic/common/acousticlibrary.h"
#include "instruments/guitar/acoustic/common/acousticsettings.h"
#include "common/processor/processor.h"

#include <memory>
#include <mutex>
#include <string>

class Sampler;

// A sampled acoustic guitar (the steel-string or the nylon-string one, by its library).
//
// It is silent until its library has built the zones (a few seconds the first time, at once
// for later tracks: the samples are shared), then plays them through a Sampler with the
// sustain pedal (CC 64) live. setSettings() runs on the control thread and has the zones
// rebuilt in the background; the playing sampler takes them at a block boundary. A guitar made
// with `loadNow` false stays silent and loads nothing until load(); `stringGroups` false lets
// two notes from samples of one string sound together (see Library::request).
class AcousticGuitar final : public Processor {
public:
    static constexpr int Polyphony = 32;                   // six strings, with release tails

    AcousticGuitar(std::string typeId, std::shared_ptr<acousticguitar::Library> library,
                   bool stringGroups = true, bool loadNow = true);
    ~AcousticGuitar() override;

    std::string typeId() const override { return m_typeId; }
    void prepare(double sampleRate, int maxFrames) override;
    void reset() noexcept override;
    void process(ProcessContext& context) noexcept override;

    void setSettings(const acousticguitar::Settings& settings);
    acousticguitar::Settings settings() const;
    void load();                                           // control thread; once is enough

    const Sampler& sampler() const noexcept { return *m_sampler; }
    const std::shared_ptr<acousticguitar::Library>& library() const noexcept { return m_library; }

private:
    const std::string m_typeId;
    std::shared_ptr<Sampler> m_sampler;
    std::shared_ptr<acousticguitar::Library> m_library;
    mutable std::mutex m_mutex;
    acousticguitar::Settings m_settings;
    const bool m_stringGroups;
    bool m_loading = false;                                // requested from the library (m_mutex)
};
