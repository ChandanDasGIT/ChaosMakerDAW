#pragma once
#include "instruments/strings/stringslibrary.h"
#include "instruments/strings/stringssettings.h"
#include "common/processor/processor.h"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

// The Strings track's instrument: a string section (VS Chamber Orchestra 2) played through one
// soft / loud pair of samplers for each articulation.
//
//   notes          a note starts in the articulation in use (the page's, or the last key
//                  switch's); every section switched on whose range covers it plays it. A note
//                  goes on in its articulation when the next one changes; note-offs, the pedal
//                  and the other controllers go to all of them.
//   key switches   C0 / D0 / E0 / F0 (when on) pick sustain / spiccato / pizzicato / tremolo
//   sustain        (Settings::sustain) a let-go held note dies away over the sustain time;
//                  the next key pressed cuts the dying notes short (SustainCutSeconds)
//                  until the page picks another; an articulation not read yet is read then, and
//                  is silent until it is there.
//   mod wheel      held notes with "mod wheel" on: CC 1 blends the soft and the loud recordings
//                  (equal power); with it off the velocity picks one of them.
//   expression     CC 11 scales the level (127 = full), for swells under held notes.
//
// It is silent until the library has built the zones. setSettings() runs on the control thread
// and has them rebuilt in the background.
class Strings final : public Processor {
public:
    static constexpr const char* TypeId = "strings";

    explicit Strings(std::shared_ptr<strings::Library> library = strings::Library::shared());
    ~Strings() override;

    std::string typeId() const override { return TypeId; }
    void prepare(double sampleRate, int maxFrames) override;
    void reset() noexcept override;
    void process(ProcessContext& context) noexcept override;

    void setSettings(const strings::Settings& settings);
    strings::Settings settings() const;

    // The articulation new notes play in (audio thread state; tests read it between blocks).
    strings::Articulation articulation() const noexcept;
    const Sampler& sampler(strings::Articulation articulation, int role) const noexcept;
    const std::shared_ptr<strings::Library>& library() const noexcept { return m_library; }

private:
    std::shared_ptr<strings::Player> m_player;
    std::shared_ptr<strings::Library> m_library;
    mutable std::mutex m_mutex;
    strings::Settings m_settings;

    // Read by the audio thread.
    std::atomic<int> m_pageArticulation{0};
    std::atomic<unsigned> m_pageGeneration{0};
    std::atomic<bool> m_modWheel{false}, m_keyswitches{true}, m_sustain{false};

    // Audio thread only.
    unsigned m_seenGeneration = 0;
    int m_switched = -1;                   // a key switch's articulation, -1 = the page's
    float m_mod = 64.0f / 127.0f, m_modTarget = 64.0f / 127.0f;
    float m_expression = 1.0f, m_expressionTarget = 1.0f;
    std::array<float, strings::ArticulationCount * 2> m_gains{};   // last block's, for ramps
    std::vector<MidiBuffer> m_midi;        // one per articulation
    std::vector<float> m_left, m_right;
    double m_sampleRate = 48000.0;
};
