#include "testkit.h"
#include "common/engine/audioengine.h"
#include "common/processor/processor.h"
#include "instruments/common/testsynth.h"
#include "common/trackEffectsPanel/plugins/mixFx/mixfxfactory.h"

#include <cmath>
#include <vector>

namespace {

class MidiRecordingProcessor : public Processor {
public:
    std::string typeId() const override { return "midi_recorder"; }
    void prepare(double, int) override {}
    void reset() noexcept override {
        wasReset = true;
    }
    void process(ProcessContext& context) noexcept override {
        processCalls++;
        lastBeat = context.beat;
        if (context.midi) {
            for (const auto& ev : context.midi->events()) {
                events.push_back({context.samplePosition, ev});
            }
        }
    }

    struct Recorded {
        std::int64_t blockPosition = 0;
        MidiEvent event;
    };

    bool wasReset = false;
    int processCalls = 0;
    double lastBeat = 0.0;
    std::vector<Recorded> events;
};

void renderEngine(AudioEngine& engine, int frames)
{
    float left[1024]{}, right[1024]{};
    float* out[]{left, right};
    AudioIO io{{nullptr, 0, 0}, {out, 2, frames}, nullptr, frames};
    engine.renderBlock(io);
}

} // namespace

TEST(audioengine_midi, note_events_exact_offsets_and_multiblock_spanning)
{
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);

        auto rec = std::make_shared<MidiRecordingProcessor>();

        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->playbackEnd = 1000;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);

        TrackRender track;
        track.trackId = 1;
        track.chain.push_back(rec.get());

        // Note 1: on = 20, off = 80 (both within block 0 [0, 128))
        // Note 2: on = 50, off = 200 (on in block 0 [0, 128), off in block 1 [128, 256))
        // Note 3: Note off at 150, Note 4 Note on at 150 (same offset in block 1 [128, 256))
        track.notes = {
            NoteRender{20, 80, 60, 100},
            NoteRender{50, 200, 64, 110},
            NoteRender{150, 220, 67, 90}
        };
        track.noteOffs = {
            NoteRender{20, 80, 60, 100},
            NoteRender{150, 220, 67, 90},
            NoteRender{50, 200, 64, 110}
        };

        // Note A ending at 150, Note 3 starting at 150:
        // Add note A: on = 10, off = 150, key = 65
        track.notes.push_back(NoteRender{10, 150, 65, 95});
        track.noteOffs.push_back(NoteRender{10, 150, 65, 95});

        std::sort(track.notes.begin(), track.notes.end(), [](const NoteRender& a, const NoteRender& b) {
            return a.on < b.on;
        });
        std::sort(track.noteOffs.begin(), track.noteOffs.end(), [](const NoteRender& a, const NoteRender& b) {
            return a.off < b.off;
        });

        snapshot->tracks.push_back(track);
        snapshot->keepProcessors.push_back(rec);

        engine.publishPlayback(std::move(snapshot));

        // When stopped: rendering produces no midi events
        renderEngine(engine, 128);
        CHECK(rec->events.empty());
        CHECK(rec->processCalls == 0);

        // Start playback
        CHECK(engine.post({EngineCommand::Type::Play}));

        // Block 0: frames [0, 128)
        renderEngine(engine, 128);
        CHECK(engine.position() == 128);

        // In Block 0, we expect:
        // on=10 (key 65, offset 10)
        // on=20 (key 60, offset 20)
        // on=50 (key 64, offset 50)
        // off=80 (key 60, offset 80)
        CHECK(rec->events.size() == 4);
        CHECK(rec->events[0].event.offset == 10);
        CHECK(rec->events[0].event.status == 0x90);
        CHECK(rec->events[0].event.data1 == 65);
        CHECK(rec->events[0].event.data2 == 95);

        CHECK(rec->events[1].event.offset == 20);
        CHECK(rec->events[1].event.status == 0x90);
        CHECK(rec->events[1].event.data1 == 60);

        CHECK(rec->events[2].event.offset == 50);
        CHECK(rec->events[2].event.status == 0x90);
        CHECK(rec->events[2].event.data1 == 64);

        CHECK(rec->events[3].event.offset == 80);
        CHECK(rec->events[3].event.status == 0x80);
        CHECK(rec->events[3].event.data1 == 60);

        // Block 1: frames [128, 256)
        renderEngine(engine, 128);
        CHECK(engine.position() == 256);

        // In Block 1:
        // At sample 150 (offset = 150 - 128 = 22):
        // Note-off for key 65 (off=150)
        // Note-on for key 67 (on=150)
        // Note-off must come BEFORE Note-on at identical offset!
        // Also off=200 (key 64, offset = 200 - 128 = 72)
        // Also off=220 (key 67, offset = 220 - 128 = 92)
        // Total events so far: 4 from block 0 + 4 from block 1 = 8
        CHECK(rec->events.size() == 8);

        // Event 4: Note-off for key 65 at offset 22
        CHECK(rec->events[4].blockPosition == 128);
        CHECK(rec->events[4].event.offset == 22);
        CHECK(rec->events[4].event.status == 0x80);
        CHECK(rec->events[4].event.data1 == 65);

        // Event 5: Note-on for key 67 at offset 22
        CHECK(rec->events[5].blockPosition == 128);
        CHECK(rec->events[5].event.offset == 22);
        CHECK(rec->events[5].event.status == 0x90);
        CHECK(rec->events[5].event.data1 == 67);

        // Event 6: Note-off for key 64 at offset 72
        CHECK(rec->events[6].blockPosition == 128);
        CHECK(rec->events[6].event.offset == 72);
        CHECK(rec->events[6].event.status == 0x80);
        CHECK(rec->events[6].event.data1 == 64);

        // Event 7: Note-off for key 67 at offset 92
        CHECK(rec->events[7].blockPosition == 128);
        CHECK(rec->events[7].event.offset == 92);
        CHECK(rec->events[7].event.status == 0x80);
        CHECK(rec->events[7].event.data1 == 67);

        engine.stop();
    }
}

TEST(audioengine_midi, loop_wrap_and_reset_produce_all_notes_off_and_reset)
{
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);

        auto rec = std::make_shared<MidiRecordingProcessor>();

        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->playbackEnd = 1000;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);

        TrackRender track;
        track.trackId = 1;
        track.chain.push_back(rec.get());

        // Note starting at 100 and ending at 400
        track.notes = { NoteRender{100, 400, 60, 100} };
        track.noteOffs = { NoteRender{100, 400, 60, 100} };

        snapshot->tracks.push_back(track);
        snapshot->keepProcessors.push_back(rec);

        engine.publishPlayback(std::move(snapshot));

        // Set loop from 0 to 256
        CHECK(engine.post({EngineCommand::Type::SetLoop, 0, 256}));
        CHECK(engine.post({EngineCommand::Type::Play}));

        // Block 0 [0, 128)
        renderEngine(engine, 128);
        CHECK(engine.position() == 128);

        // Block 1 [128, 256)
        renderEngine(engine, 128);
        CHECK(engine.position() == 256);

        // Block 2: Loop wraps to 0. Position becomes 128.
        // It must output an all-notes-off CC (0xB0, 123, 0) at offset 0!
        renderEngine(engine, 128);
        CHECK(engine.position() == 128);

        bool foundAllNotesOff = false;
        for (const auto& r : rec->events) {
            if (r.blockPosition == 0 && (r.event.status & 0xF0) == 0xB0 && r.event.data1 == 123) {
                foundAllNotesOff = true;
                CHECK(r.event.offset == 0);
            }
        }
        CHECK(foundAllNotesOff);

        // Stop triggers reset()
        rec->wasReset = false;
        engine.stop();
        // Seek triggers reset()
        CHECK(engine.post({EngineCommand::Type::Seek, 50}));
        renderEngine(engine, 128);
        CHECK(rec->wasReset);
    }
}

TEST(audioengine_midi, pattern_rendering_produces_sound_with_exact_timing)
{
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);

        auto synth = std::make_shared<TestSynth>();
        synth->prepare(48000.0, 128);

        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->playbackEnd = 1000;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);

        TrackRender track;
        track.trackId = 1;
        track.chain.push_back(synth.get());

        // Note starts at sample 50 and ends at 200
        track.notes = { NoteRender{50, 200, 69, 100} };
        track.noteOffs = { NoteRender{50, 200, 69, 100} };

        snapshot->tracks.push_back(track);
        snapshot->keepProcessors.push_back(synth);

        engine.publishPlayback(std::move(snapshot));
        CHECK(engine.post({EngineCommand::Type::Play}));

        float left[128]{}, right[128]{};
        float* out[]{left, right};
        AudioIO io{{nullptr, 0, 0}, {out, 2, 128}, nullptr, 128};
        engine.renderBlock(io);

        // Prior to sample 50: silence
        for (int i = 0; i < 50; ++i) {
            CHECK(left[i] == 0.0f);
            CHECK(right[i] == 0.0f);
        }

        // Voice started at sample 50 with phase 0 (sin(0) = 0).
        // By sample 52, it must have non-zero amplitude!
        bool soundDetected = false;
        for (int i = 51; i < 128; ++i) {
            if (std::abs(left[i]) > 1e-4f && std::abs(right[i]) > 1e-4f) {
                soundDetected = true;
                break;
            }
        }
        CHECK(soundDetected);
        engine.stop();
    }
}

TEST(audioengine_midi, mute_and_solo_silence_instrument_tracks)
{
    for (bool multi : {false, true}) {
        // Case 1: Track is muted -> produces 0.0f output
        {
            AudioEngine engine{nullptr};
            engine.deviceChanged(48000.0, 128);

            auto synth = std::make_shared<TestSynth>();
            synth->prepare(48000.0, 128);

            auto snapshot = std::make_unique<EngineSnapshot>();
            snapshot->multiMonitor = multi;
            snapshot->playbackEnd = 1000;
            snapshot->tempo.set(120.0, 4, 4, 48000.0);

            TrackRender track;
            track.trackId = 1;
            track.muted = true; // MUTED
            track.chain.push_back(synth.get());
            track.notes = { NoteRender{10, 100, 69, 100} };
            track.noteOffs = { NoteRender{10, 100, 69, 100} };

            snapshot->tracks.push_back(track);
            snapshot->keepProcessors.push_back(synth);

            engine.publishPlayback(std::move(snapshot));
            CHECK(engine.post({EngineCommand::Type::Play}));

            float left[128]{}, right[128]{};
            float* out[]{left, right};
            AudioIO io{{nullptr, 0, 0}, {out, 2, 128}, nullptr, 128};
            engine.renderBlock(io);

            // Output must be completely silent because track is muted
            for (int i = 0; i < 128; ++i) {
                CHECK(left[i] == 0.0f);
                CHECK(right[i] == 0.0f);
            }
            engine.stop();
        }

        // Case 2: Another track is soloed, this track is not -> produces 0.0f output
        {
            AudioEngine engine{nullptr};
            engine.deviceChanged(48000.0, 128);

            auto synth = std::make_shared<TestSynth>();
            synth->prepare(48000.0, 128);

            auto snapshot = std::make_unique<EngineSnapshot>();
            snapshot->multiMonitor = multi;
            snapshot->playbackEnd = 1000;
            snapshot->tempo.set(120.0, 4, 4, 48000.0);

            // Track 1: Synth (not soloed)
            TrackRender track1;
            track1.trackId = 1;
            track1.soloed = false;
            track1.chain.push_back(synth.get());
            track1.notes = { NoteRender{10, 100, 69, 100} };
            track1.noteOffs = { NoteRender{10, 100, 69, 100} };

            // Track 2: Other track (soloed)
            TrackRender track2;
            track2.trackId = 2;
            track2.soloed = true;

            snapshot->tracks.push_back(track1);
            snapshot->tracks.push_back(track2);
            snapshot->keepProcessors.push_back(synth);

            engine.publishPlayback(std::move(snapshot));
            CHECK(engine.post({EngineCommand::Type::Play}));

            float left[128]{}, right[128]{};
            float* out[]{left, right};
            AudioIO io{{nullptr, 0, 0}, {out, 2, 128}, nullptr, 128};
            engine.renderBlock(io);

            // Output must be completely silent because another track is soloed
            for (int i = 0; i < 128; ++i) {
                CHECK(left[i] == 0.0f);
                CHECK(right[i] == 0.0f);
            }
            engine.stop();
        }
    }
}

TEST(audioengine_midi, live_note_audition_when_stopped)
{
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);

        auto synth = std::make_shared<TestSynth>();
        synth->prepare(48000.0, 128);

        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);

        TrackRender track;
        track.trackId = 42;
        track.chain.push_back(synth.get());
        snapshot->tracks.push_back(track);
        snapshot->keepProcessors.push_back(synth);

        engine.publishPlayback(std::move(snapshot));

        float left[128]{}, right[128]{};
        float* out[]{left, right};
        AudioIO io{{nullptr, 0, 0}, {out, 2, 128}, nullptr, 128};

        // Initially stopped: buffer should be silence
        engine.renderBlock(io);
        for (int i = 0; i < 128; ++i) {
            CHECK(left[i] == 0.0f);
            CHECK(right[i] == 0.0f);
        }

        // Post NoteFromUi Note-On: trackId=42, status=0x90, key=60, vel=100
        EngineCommand cmdOn;
        cmdOn.type = EngineCommand::Type::NoteFromUi;
        cmdOn.a = 42;
        cmdOn.b = (0x90 << 16) | (60 << 8) | 100;
        CHECK(engine.post(cmdOn));

        // Render block while stopped
        std::fill_n(left, 128, 0.0f);
        std::fill_n(right, 128, 0.0f);
        engine.renderBlock(io);

        // Audio should now be non-zero
        float maxAmp = 0.0f;
        for (int i = 0; i < 128; ++i) {
            maxAmp = std::max(maxAmp, std::abs(left[i]));
        }
        CHECK(maxAmp > 0.01f);

        // Sustaining block (no new events posted, key still held)
        std::fill_n(left, 128, 0.0f);
        std::fill_n(right, 128, 0.0f);
        engine.renderBlock(io);
        maxAmp = 0.0f;
        for (int i = 0; i < 128; ++i) {
            maxAmp = std::max(maxAmp, std::abs(left[i]));
        }
        CHECK(maxAmp > 0.01f);

        // Post NoteFromUi Note-Off
        EngineCommand cmdOff;
        cmdOff.type = EngineCommand::Type::NoteFromUi;
        cmdOff.a = 42;
        cmdOff.b = (0x80 << 16) | (60 << 8) | 0;
        CHECK(engine.post(cmdOff));

        // Render block with Note-Off: release decay starts, still audible
        std::fill_n(left, 128, 0.0f);
        std::fill_n(right, 128, 0.0f);
        engine.renderBlock(io);
        maxAmp = 0.0f;
        for (int i = 0; i < 128; ++i) {
            maxAmp = std::max(maxAmp, std::abs(left[i]));
        }
        CHECK(maxAmp > 0.0f);
    }
}

TEST(audioengine_midi, hardware_midi_input_routing)
{
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);

        auto synth = std::make_shared<TestSynth>();
        synth->prepare(48000.0, 128);

        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);

        TrackRender track;
        track.trackId = 10;
        track.armed = true;
        track.chain.push_back(synth.get());
        snapshot->tracks.push_back(track);
        snapshot->keepProcessors.push_back(synth);

        engine.publishPlayback(std::move(snapshot));

        float left[128]{}, right[128]{};
        float* out[]{left, right};

        // Hardware MIDI buffer with a Note-On at offset 16 (Middle C, vel 90)
        MidiBuffer hwMidi;
        hwMidi.add(MidiEvent{16, 0x90, 60, 90});

        AudioIO io{{nullptr, 0, 0}, {out, 2, 128}, &hwMidi, 128};

        // Render block with hardware MIDI input while stopped
        engine.renderBlock(io);

        float maxAmp = 0.0f;
        for (int i = 0; i < 128; ++i) {
            maxAmp = std::max(maxAmp, std::abs(left[i]));
        }
        CHECK(maxAmp > 0.01f);

        // Next block: empty hardware MIDI buffer (note sustaining)
        hwMidi.clear();
        std::fill_n(left, 128, 0.0f);
        std::fill_n(right, 128, 0.0f);
        engine.renderBlock(io);

        maxAmp = 0.0f;
        for (int i = 0; i < 128; ++i) {
            maxAmp = std::max(maxAmp, std::abs(left[i]));
        }
        CHECK(maxAmp > 0.01f);

        // Note-off via hardware MIDI
        hwMidi.add(MidiEvent{32, 0x80, 60, 0});
        std::fill_n(left, 128, 0.0f);
        std::fill_n(right, 128, 0.0f);
        engine.renderBlock(io);

        maxAmp = 0.0f;
        for (int i = 0; i < 128; ++i) {
            maxAmp = std::max(maxAmp, std::abs(left[i]));
        }
        CHECK(maxAmp > 0.0f);
    }
}

TEST(audioengine_midi, typing_keyboard_notes_join_the_midi_input)
{
    AudioEngine engine{nullptr};
    engine.deviceChanged(48000.0, 128);
    auto armedSynth = std::make_shared<TestSynth>(), otherSynth = std::make_shared<TestSynth>();
    armedSynth->prepare(48000.0, 128);
    otherSynth->prepare(48000.0, 128);
    auto snapshot = std::make_unique<EngineSnapshot>();
    snapshot->tempo.set(120.0, 4, 4, 48000.0);
    TrackRender armed, other;
    armed.trackId = 1; armed.armed = true; armed.chain.push_back(armedSynth.get());
    other.trackId = 2; other.chain.push_back(otherSynth.get());     // neither armed nor monitored
    snapshot->tracks.push_back(armed);
    snapshot->tracks.push_back(other);
    snapshot->keepProcessors.push_back(armedSynth);
    snapshot->keepProcessors.push_back(otherSynth);
    engine.publishPlayback(std::move(snapshot));

    float left[128]{}, right[128]{};
    float* out[]{left, right};
    MidiBuffer device;                                              // a MIDI keyboard, same block
    device.add(MidiEvent{16, 0x90, 64, 90});
    AudioIO io{{nullptr, 0, 0}, {out, 2, 128}, &device, 128};
    const auto sounding = [](const TestSynth& synth, int key) {
        for (const auto& v : synth.voices()) if (v.active && v.key == key && v.state != TestSynth::Voice::State::Release) return true;
        return false;
    };

    CHECK(engine.sendKeyboardMidi(MidiEvent{0, 0x90, 60, 100}));
    engine.renderBlock(io);
    CHECK(sounding(*armedSynth, 60));                               // typed note
    CHECK(sounding(*armedSynth, 64));                               // the device's note too
    CHECK(!sounding(*otherSynth, 60));                              // routed like hardware MIDI

    device.clear();
    CHECK(engine.sendKeyboardMidi(MidiEvent{0, 0x80, 60, 0}));
    engine.renderBlock(io);
    CHECK(!sounding(*armedSynth, 60));
    CHECK(sounding(*armedSynth, 64));

    io.midiIn = nullptr;                                            // no MIDI device at all
    CHECK(engine.sendKeyboardMidi(MidiEvent{0, 0x90, 67, 100}));
    engine.renderBlock(io);
    CHECK(sounding(*armedSynth, 67));
}

TEST(audioengine_midi, an_open_chords_page_takes_the_keys_without_arming)
{
    struct Chords : MidiRecordingProcessor {
        bool takesChordTriggers() const noexcept override { return true; }
    };
    AudioEngine engine{nullptr};
    engine.deviceChanged(48000.0, 128);
    auto chords = std::make_shared<Chords>();
    auto piano = std::make_shared<MidiRecordingProcessor>(), armedSynth = std::make_shared<MidiRecordingProcessor>();
    const auto publish = [&](bool arm) {
        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->tempo.set(120.0, 4, 4, 48000.0);
        TrackRender a, b, c;
        a.trackId = 1; a.chain.push_back(chords.get());
        b.trackId = 2; b.chain.push_back(piano.get());
        c.trackId = 3; c.chain.push_back(armedSynth.get()); c.armed = arm;
        snapshot->tracks = {a, b, c};
        engine.publishPlayback(std::move(snapshot));
    };
    const auto key = [&](int note) {
        for (auto* p : {static_cast<MidiRecordingProcessor*>(chords.get()), piano.get(), armedSynth.get()}) p->events.clear();
        CHECK(engine.sendKeyboardMidi(MidiEvent{0, 0x90, std::uint8_t(note), 100}));
        renderEngine(engine, 128);
    };
    const auto got = [](const MidiRecordingProcessor& p) {
        for (const auto& r : p.events) if ((r.event.status & 0xF0) == 0x90) return true;
        return false;
    };

    publish(false);
    key(60);                                                        // three tracks, none armed: nobody
    CHECK(!got(*chords) && !got(*piano) && !got(*armedSynth));
    CHECK(!engine.keysPlayChords());

    engine.setOpenPage(1, true);                                    // the Chords page opens
    key(60);
    CHECK(got(*chords) && !got(*piano) && !got(*armedSynth));
    CHECK(engine.keysPlayChords());

    publish(true);                                                  // an armed track plays along
    key(62);
    CHECK(got(*chords) && !got(*piano) && got(*armedSynth));

    engine.setOpenPage(2, false);                                   // another page closing changes nothing
    key(64);
    CHECK(got(*chords));
    engine.setOpenPage(1, false);                                   // closed: back to arming
    key(65);
    CHECK(!got(*chords) && got(*armedSynth));
    CHECK(!engine.keysPlayChords());
}

TEST(audioengine_midi, playback_stops_at_the_end_and_instruments_ring_out)
{
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);
        auto rec = std::make_shared<MidiRecordingProcessor>();
        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->playbackEnd = 1000;                           // the last clip's end
        snapshot->tempo.set(120.0, 4, 4, 48000.0);
        TrackRender track;
        track.trackId = 1;
        track.chain.push_back(rec.get());
        track.notes = {NoteRender{100, 200, 60, 100}, NoteRender{900, 1000, 64, 100}};   // the second lasts to the end
        track.noteOffs = track.notes;
        snapshot->tracks.push_back(track);
        snapshot->keepProcessors.push_back(rec);
        engine.publishPlayback(std::move(snapshot));

        CHECK(engine.post({EngineCommand::Type::Play}));
        for (int i = 0; i < 9; ++i) { renderEngine(engine, 128); if (!engine.playing()) break; }   // Play starts in the first block
        CHECK(!engine.playing());
        CHECK(engine.position() == 1000);                       // stopped exactly at the end
        // The ring-out starts in the same callback: the note still held gets its note-off at
        // the end, at once.
        bool released = false;
        for (const auto& e : rec->events)
            released |= e.blockPosition == 1000 && e.event.status == 0x80 && e.event.data1 == 64 && e.event.offset == 0;
        CHECK(released);
        rec->wasReset = false;
        rec->events.clear();

        int calls = rec->processCalls;
        renderEngine(engine, 128);                              // still processed while stopped
        CHECK(engine.position() == 1000);
        CHECK(rec->processCalls > calls);
        CHECK(!rec->wasReset);                                  // the ring is not cut
        CHECK(rec->events.empty());                             // the note-off came once

        for (int i = 0; i < 48000 * 2 / 128 + 2; ++i) renderEngine(engine, 128);
        calls = rec->processCalls;
        renderEngine(engine, 128);
        CHECK(rec->processCalls == calls);                      // two seconds later: done
        CHECK(engine.position() == 1000);

        // Stop during a ring-out ends it at once.
        CHECK(engine.post({EngineCommand::Type::Seek, 0}));
        CHECK(engine.post({EngineCommand::Type::Play}));
        for (int i = 0; i < 9; ++i) { renderEngine(engine, 128); if (!engine.playing()) break; }
        CHECK(!engine.playing());
        CHECK(engine.post({EngineCommand::Type::Stop}));
        renderEngine(engine, 128);
        calls = rec->processCalls;
        renderEngine(engine, 128);
        CHECK(rec->processCalls == calls);
    }
}

TEST(audioengine_midi, a_processor_that_keeps_running_is_processed_while_stopped)
{
    // The Chords track's latched autoplay plays with no key held and the transport stopped:
    // its processor says so (keepsRunning) and the engine keeps calling it, in both mixing paths.
    struct Runner : MidiRecordingProcessor {
        bool running = false;
        bool keepsRunning() const noexcept override { return running; }
    };
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);
        auto runner = std::make_shared<Runner>();
        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);
        TrackRender track;
        track.trackId = 1;
        track.chain.push_back(runner.get());
        snapshot->tracks.push_back(track);
        snapshot->keepProcessors.push_back(runner);
        engine.publishPlayback(std::move(snapshot));

        for (int i = 0; i < 4; ++i) renderEngine(engine, 128);
        CHECK(runner->processCalls == 0);                           // stopped, nothing held: idle
        runner->running = true;
        for (int i = 0; i < 4; ++i) renderEngine(engine, 128);
        CHECK(runner->processCalls >= 4);
        const int calls = runner->processCalls;
        runner->running = false;
        for (int i = 0; i < 4; ++i) renderEngine(engine, 128);
        CHECK(runner->processCalls == calls);                       // idle again
    }
}

namespace {
std::shared_ptr<const AudioData> constantAudio(int frames)
{
    auto data = std::make_shared<AudioData>();
    data->sampleRate = 48000;
    data->frames = frames;
    data->channels = {std::vector<float>(frames, 0.5f), std::vector<float>(frames, 0.5f)};
    return data;
}

// One audio track playing a constant 0.5 clip under the given envelope; returns 512 rendered
// left-channel samples (the track at the fader's 1.0, centre pan).
std::vector<float> renderWithEnvelope(bool multi, const automation::VolumeEnvelope& envelope, bool play = true)
{
    AudioEngine engine{nullptr};
    engine.deviceChanged(48000.0, 512);
    auto audio = constantAudio(48000);
    auto snapshot = std::make_unique<EngineSnapshot>();
    snapshot->multiMonitor = multi;
    snapshot->tempo.set(120.0, 4, 4, 48000.0);
    TrackRender track;
    track.trackId = 1;
    track.clips.push_back({audio.get(), 0, 48000, 0, 0, 0, 1.0f, true});
    track.envelope = envelope;
    snapshot->tracks.push_back(std::move(track));
    snapshot->keepAudio.push_back(audio);
    engine.publishPlayback(std::move(snapshot));
    if (play) CHECK(engine.post({EngineCommand::Type::Play}));
    float left[512]{}, right[512]{};
    float* out[]{left, right};
    AudioIO io{{nullptr, 0, 0}, {out, 2, 512}, nullptr, 512};
    engine.renderBlock(io);
    engine.stop();
    return {left, left + 512};
}
} // namespace

TEST(audioengine_midi, volume_envelope_fades_the_track_and_bypass_leaves_it_alone)
{
    using automation::envelopescale::unityLevel;
    for (bool multi : {false, true}) {
        automation::VolumeEnvelope none;
        const auto plain = renderWithEnvelope(multi, none);
        CHECK_NEAR(plain[0], 0.5f, 1e-5);
        CHECK_NEAR(plain[511], 0.5f, 1e-5);

        // A fade from 0 dB at sample 0 to silence at sample 512.
        automation::VolumeEnvelope fade;
        CHECK(fade.addPoint(0, unityLevel()) == 0);
        CHECK(fade.addPoint(512, 0.0) == 1);
        const auto faded = renderWithEnvelope(multi, fade);
        CHECK_NEAR(faded[0], 0.5f, 1e-5);
        for (int i = 1; i < 512; ++i) {
            CHECK(faded[i] <= faded[i - 1] + 1e-7f);   // only goes down
            CHECK_NEAR(faded[i], float(0.5 * fade.gainAt(i)), 1e-5);   // the drawn line's scale
        }
        CHECK(faded[500] < 0.001f);

        fade.setBypassed(true);
        const auto bypassed = renderWithEnvelope(multi, fade);
        for (int i = 0; i < 512; ++i) CHECK_NEAR(bypassed[i], plain[i], 1e-6);

        // A boost: +6 dB everywhere doubles the level (0.5 -> about 1.0).
        automation::VolumeEnvelope boost;
        boost.addPoint(0, 1.0);
        const auto boosted = renderWithEnvelope(multi, boost);
        CHECK_NEAR(boosted[100], float(0.5 * std::pow(10.0, 6.0 / 20.0)), 1e-4);
    }
}

TEST(audioengine_midi, volume_envelope_curve_shapes_sound_as_drawn)
{
    using automation::CurveShape;
    using automation::envelopescale::unityLevel;
    for (bool multi : {false, true}) {
        for (auto shape : {CurveShape::Smooth, CurveShape::FastStart, CurveShape::FastEnd, CurveShape::Hold}) {
            automation::VolumeEnvelope envelope;
            CHECK(envelope.addPoint(0, unityLevel()) == 0);
            CHECK(envelope.addPoint(400, 0.2) == 1);
            CHECK(envelope.setPointShape(0, shape));
            const auto out = renderWithEnvelope(multi, envelope);
            for (int i = 0; i < 512; ++i)
                CHECK_NEAR(out[i], float(0.5 * envelope.gainAt(i)), 1e-5);
            if (shape == CurveShape::Hold) {
                CHECK_NEAR(out[399], 0.5f, 1e-5);   // holds 0 dB up to the next point
                CHECK(out[400] < 0.05f);            // then jumps
            }
            if (shape == CurveShape::Smooth) CHECK(out[20] > 0.49f);   // eases out of the first point
            if (shape == CurveShape::FastStart) CHECK(out[100] < 0.5f * float(automation::envelopescale::gainForLevel(unityLevel() + (0.2 - unityLevel()) * 0.25)));
        }
    }
}

namespace {
class Halve final : public Processor {
public:
    std::string typeId() const override { return "test.halve"; }
    void prepare(double, int) override {}
    void reset() noexcept override {}
    void process(ProcessContext& context) noexcept override {
        for (int c = 0; c < context.audio.channelCount; ++c)
            for (int i = 0; i < context.audio.frames; ++i) context.audio.channel(c)[i] *= 0.5f;
    }
};
}

TEST(audioengine_midi, master_effects_process_the_summed_tracks_before_the_master_fader)
{
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 512);
        auto audio = constantAudio(48000);
        auto halve = std::make_shared<Halve>();
        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);
        for (int id : {1, 2}) {   // two tracks of 0.5: the mix is 1.0, halved by the master
            TrackRender track;
            track.trackId = id;
            track.clips.push_back({audio.get(), 0, 48000, 0, 0, 0, 1.0f, true});
            snapshot->tracks.push_back(std::move(track));
        }
        snapshot->masterEffects.push_back(halve.get());
        snapshot->keepProcessors.push_back(halve);
        snapshot->keepAudio.push_back(audio);
        engine.publishPlayback(std::move(snapshot));
        CHECK(engine.post({EngineCommand::Type::Play}));
        float left[512]{}, right[512]{};
        float* out[]{left, right};
        AudioIO io{{nullptr, 0, 0}, {out, 2, 512}, nullptr, 512};
        engine.renderBlock(io);
        CHECK_NEAR(left[100], 0.5f, 1e-5);
        CHECK_NEAR(right[400], 0.5f, 1e-5);
        engine.stop();
    }
}

TEST(audioengine_midi, a_clips_effects_change_only_that_clips_samples)
{
    for (bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 512);
        auto audio = constantAudio(48000);
        auto halve = std::make_shared<Halve>();
        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);
        TrackRender track;
        track.trackId = 1;
        track.clips.push_back({audio.get(), 0, 256, 0, 0, 0, 1.0f, true});      // plain: 0.5
        ClipRender effected{audio.get(), 256, 256, 256, 0, 0, 1.0f, true};
        effected.chain.push_back(halve.get());                                // halved: 0.25
        track.clips.push_back(effected);
        snapshot->tracks.push_back(std::move(track));
        snapshot->keepProcessors.push_back(halve);
        snapshot->keepAudio.push_back(audio);
        engine.publishPlayback(std::move(snapshot));
        CHECK(engine.post({EngineCommand::Type::Play}));
        float left[512]{}, right[512]{};
        float* out[]{left, right};
        AudioIO io{{nullptr, 0, 0}, {out, 2, 512}, nullptr, 512};
        engine.renderBlock(io);
        CHECK_NEAR(left[100], 0.5f, 1e-5);
        CHECK_NEAR(left[255], 0.5f, 1e-5);
        CHECK_NEAR(left[256], 0.25f, 1e-5);
        CHECK_NEAR(right[500], 0.25f, 1e-5);
        engine.stop();
    }
}

TEST(audioengine_midi, clip_fades_follow_an_equal_power_curve_with_and_without_clip_effects)
{
    // restMap G8. A constant 0.5 clip, samples 0..512: fade-in 256, fade-out 128.
    constexpr double quarter = 1.5707963267948966;
    for (bool multi : {false, true})
        for (bool effected : {false, true}) {
            AudioEngine engine{nullptr};
            engine.deviceChanged(48000.0, 512);
            auto audio = constantAudio(48000);
            auto halve = std::make_shared<Halve>();
            auto snapshot = std::make_unique<EngineSnapshot>();
            snapshot->multiMonitor = multi;
            snapshot->tempo.set(120.0, 4, 4, 48000.0);
            TrackRender track;
            track.trackId = 1;
            ClipRender clip{audio.get(), 0, 512, 0, 256, 128, 1.0f, true};
            if (effected) clip.chain.push_back(halve.get());   // the fade comes before the clip effects
            track.clips.push_back(clip);
            snapshot->tracks.push_back(std::move(track));
            snapshot->keepProcessors.push_back(halve);
            snapshot->keepAudio.push_back(audio);
            engine.publishPlayback(std::move(snapshot));
            CHECK(engine.post({EngineCommand::Type::Play}));
            float left[512]{}, right[512]{};
            float* out[]{left, right};
            AudioIO io{{nullptr, 0, 0}, {out, 2, 512}, nullptr, 512};
            engine.renderBlock(io);
            const float level = effected ? 0.25f : 0.5f;
            CHECK_NEAR(left[0], 0.0f, 1e-6);
            CHECK_NEAR(left[128], float(level * std::sin(quarter * 0.5)), 1e-5);
            CHECK_NEAR(right[300], level, 1e-5);                                   // between the fades
            CHECK_NEAR(left[448], float(level * std::sin(quarter * 64.0 / 128.0)), 1e-5);
            CHECK(left[511] < 0.02f * level);
            for (int i = 1; i < 256; ++i) CHECK(left[i] >= left[i - 1]);           // only rises
            engine.stop();
        }
}

TEST(audioengine_midi, one_bad_sample_does_not_silence_the_effects_after_it)
{
    // Puts one NaN into the third block, as a broken plugin or a bad input might.
    struct OneBadSample final : Processor {
        std::string typeId() const override { return "test.bad"; }
        void prepare(double, int) override {}
        void reset() noexcept override {}
        void process(ProcessContext& context) noexcept override {
            if (++blocks == 3) context.audio.channel(0)[10] = std::nanf("");
        }
        int blocks = 0;
    };
    AudioEngine engine{nullptr};
    engine.deviceChanged(48000.0, 128);
    auto synth = std::make_shared<TestSynth>();
    auto bad = std::make_shared<OneBadSample>();
    auto reverb = mixfx::create(mixfx::Reverb);
    for (Processor* p : {static_cast<Processor*>(synth.get()), static_cast<Processor*>(bad.get()), static_cast<Processor*>(reverb.get())})
        p->prepare(48000.0, 128);
    auto snapshot = std::make_unique<EngineSnapshot>();
    snapshot->playbackEnd = 48000;
    snapshot->tempo.set(120.0, 4, 4, 48000.0);
    TrackRender track;
    track.trackId = 1;
    track.chain = {synth.get(), bad.get(), reverb.get()};
    track.notes = {NoteRender{0, 48000, 69, 100}};
    track.noteOffs = track.notes;
    snapshot->tracks.push_back(track);
    snapshot->keepProcessors = {synth, bad, reverb};
    engine.publishPlayback(std::move(snapshot));
    CHECK(engine.post({EngineCommand::Type::Play}));

    float left[128]{}, right[128]{};
    float* out[]{left, right};
    AudioIO io{{nullptr, 0, 0}, {out, 2, 128}, nullptr, 128};
    // The engine turns bad output samples into silence, so a reverb stuck on NaN shows as
    // samples of exactly 0 while the tone plays.
    int silentLate = 0;
    double lateLevel = 0.0;
    for (int block = 0; block < 40; ++block) {
        engine.renderBlock(io);
        for (int i = 0; block >= 10 && i < 128; ++i) {
            silentLate += left[i] == 0.0f;
            lateLevel = std::max(lateLevel, double(std::abs(left[i])));
        }
    }
    CHECK(silentLate == 0);
    CHECK(lateLevel > 0.01);
    engine.stop();
}
