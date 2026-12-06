#pragma once
#include "instruments/common/sampler/samplervoice.h"
#include "instruments/common/sampler/zonemap.h"
#include "common/processor/processor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

// A sample player: turns notes into voices that play the matching zones.
//
// prepare(), setPolyphony() and setZones() allocate and run off the audio thread, never while
// process() or render() runs. stageZones() and collectRetired() run on any other thread, also
// while audio plays. Everything else runs on the audio thread without allocating.
//
//   MIDI           process() plays note-on / note-off at their frame in the block; CC 123 (all
//                  notes off) releases every note, CC 120 (all sound off) silences at once.
//                  The output is added to the buffer: left and right into channels 0 and 1,
//                  their average into a mono buffer.
//   round robins   each key counts its presses; the count picks the round-robin zone
//   release zones  play on note-off, at the velocity of the note-on, and are not cut by it
//   one-shot zones ignore note-off and play to their end (drums)
//   choke groups   a starting zone fades out every voice whose zone has offBy == its group
//                  (a closed hi-hat stops the open one); group 0 chokes nothing. A silent zone
//                  only chokes: it starts no voice. A cut voice fades in its zone's off time.
//   note polyphony a zone with notePolyphony n fades the older voices of its key and group
//                  past n when it starts (a piano string struck again)
//   controllers    CC values are kept as they arrive (0 at first). A zone with a live
//                  controller starts only while that controller is in its range; a zone whose
//                  release depends on a controller releases for its value then, and follows
//                  it while releasing when dynamicRelease (half pedalling).
//   sustain pedal  while a zone's sustainCc is at 64 or more, letting its key go keeps it
//                  sounding; the pedal coming up releases it. CC 123 releases those too.
//   new zones      stageZones() hands a new set to a live sampler: the audio thread takes it at
//                  the start of its next block and fades out what still sounds (a few ms).
//                  The old set is kept until no voice plays from it; collectRetired() frees it
//                  on the calling thread. The audio thread never allocates or frees.
//   polyphony      at most `polyphony` voices sound unfaded; one more fades out the oldest.
//                  The pool holds twice that, so fading voices finish without a click.
class Sampler final : public Processor {
public:
    static constexpr int maxZonesPerNote = 32;             // layers (mics, release) one note may start

    Sampler();

    std::string typeId() const override { return "sampler"; }
    void prepare(double sampleRate, int maxFrames) override;
    void reset() noexcept override;                        // silences at once, clears the counters
    void process(ProcessContext& context) noexcept override;

    void setPolyphony(int polyphony);                      // default 64; stops every voice

    ~Sampler() override;

    // Stops every voice, then replaces the zones. Returns how many zones were dropped.
    int setZones(std::vector<SampleZone> zones);

    // Builds the zones here and gives them to the audio thread for its next block. Returns how
    // many zones were dropped. A set staged before that one is taken replaces it.
    int stageZones(std::vector<SampleZone> zones);
    // Frees zone sets the audio thread no longer uses; returns how many. stageZones() calls it.
    int collectRetired();
    bool zonesPending() const noexcept { return m_pending.load(std::memory_order_acquire) != nullptr; }

    void noteOn(int key, int velocity) noexcept;           // velocity 0 is a note-off
    void noteOff(int key) noexcept;
    // Every voice dying away after its key was let go (and not held by the pedal) fades out
    // over `seconds`: a new note cuts the old notes' long tails short.
    void fadeReleased(float seconds) noexcept;
    // Above 0: every note-on does fadeReleased(seconds) first, at its own moment in the block.
    void setNoteOnFadesReleased(float seconds) noexcept { m_noteOnFade = seconds; }
    // The pitch wheel (0xE0) bends every voice by up to this many semitones either way; 0
    // ignores the wheel (the default). Any thread.
    void setBendRange(float semitones) noexcept { m_bendRange.store(std::max(semitones, 0.0f), std::memory_order_relaxed); }
    float bendRange() const noexcept { return m_bendRange.load(std::memory_order_relaxed); }
    float bend() const noexcept { return m_bend; }                 // -1 .. 1, the wheel's last position
    void allNotesOff() noexcept;                           // releases every held note, pedal or not
    void controlChange(int controller, int value) noexcept;
    int controller(int number) const noexcept { return number >= 0 && number < 128 ? m_cc[std::size_t(number)] : 0; }
    void allSoundOff() noexcept;                           // silences at once, keeps the counters

    // Adds `frames` frames of every voice to left and right.
    void render(float* left, float* right, int frames) noexcept;

    int activeVoices() const noexcept;
    std::span<const SamplerVoice> voices() const noexcept { return m_voices; }
    const ZoneMap& zones() const noexcept { return *m_active; }   // read it while no audio runs

private:
    void handle(const MidiEvent& event) noexcept;
    void renderInto(const AudioView& audio, int start, int end) noexcept;
    SamplerVoice* freeVoice() noexcept;
    void limitPolyphony() noexcept;
    void startZones(int key, int velocity, std::span<const int> zones) noexcept;
    void releaseVoice(SamplerVoice& voice) noexcept;      // its zone's release for the controllers now
    void takeStagedZones() noexcept;                       // audio thread, block start
    int collectRetiredLocked();

    // Every zone set lives here until it is retired; only non-audio threads touch the list.
    std::mutex m_ownedMutex;
    std::vector<std::unique_ptr<ZoneMap>> m_owned;
    const ZoneMap* m_active = nullptr;                     // what the audio thread plays
    const ZoneMap* m_retiring = nullptr;                   // the set before, while voices still use it
    std::atomic<ZoneMap*> m_pending{nullptr};              // staged, not taken yet
    std::atomic<ZoneMap*> m_retired{nullptr};              // done, for collectRetired()
    double m_sampleRate = 48000.0;
    int m_polyphony = 64;
    float m_noteOnFade = 0.0f;
    std::atomic<float> m_bendRange{0.0f};
    float m_bend = 0.0f;
    std::vector<SamplerVoice> m_voices;
    std::vector<std::uint64_t> m_started;                  // when each voice started, for stealing
    std::uint64_t m_clock = 0;
    std::array<std::uint32_t, 128> m_presses{};            // round-robin counts, note-on
    std::array<std::uint32_t, 128> m_releases{};           // round-robin counts, release zones
    std::array<int, 128> m_velocity{};                     // last note-on velocity of each key
    std::array<bool, 128> m_held{};
    std::array<int, 128> m_cc{};                           // controller values as they arrived
    std::vector<float> m_left, m_right;                    // one block of the mix, before the output
};
