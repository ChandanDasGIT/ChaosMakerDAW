#include "testkit.h"
#include "common/trackEffectsPanel/plugins/pitchMonitor/pitchanalysis.h"
#include "common/session/tracklist.h"
#include "common/trackEffectsPanel/plugins/mixFx/mixfxspec.h"
#include "instruments/guitar/electric/guitarsuite.h"
#include "instruments/guitar/electric/pedalregistry.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>

namespace {

std::shared_ptr<AudioData> sung(double hz, double seconds, const char* path)
{
    auto audio = std::make_shared<AudioData>();
    audio->path = path;
    audio->sampleRate = 48000;
    audio->frames = std::int64_t(seconds * 48000);
    audio->channels = {std::vector<float>(std::size_t(audio->frames))};
    for (std::size_t i = 0; i < audio->channels[0].size(); ++i) {
        const double t = double(i) / 48000.0;
        audio->channels[0][i] = float(0.2 * (std::sin(2 * std::numbers::pi * hz * t) + 0.4 * std::sin(4 * std::numbers::pi * hz * t)));
    }
    return audio;
}

// The median MIDI number of the voiced points between two beats (120 BPM, 48 kHz).
double midiBetween(const std::vector<pitchanalysis::Point>& points, double from, double to)
{
    std::vector<double> m;
    for (const auto& p : points)
        if (p.sample >= std::int64_t(from * 24000) && p.sample < std::int64_t(to * 24000) && p.midi > 0.0f) m.push_back(p.midi);
    if (m.empty()) return 0.0;
    std::sort(m.begin(), m.end());
    return m[m.size() / 2];
}

} // namespace

TEST(pitchanalysis, a_tracks_takes_become_one_line_in_song_time)
{
    TrackList tracks;                                           // 120 BPM, 48 kHz: a beat is 24000 samples
    const int vocal = tracks.addVocalTrack();
    CHECK(tracks.attachTake(vocal, 48000, sung(220.0, 1.0, "a3.wav"), false));     // beats 2..4, A3
    CHECK(tracks.attachTake(vocal, 240000, sung(261.63, 0.5, "c4.wav"), false));   // beats 10..11, C4

    const auto segments = pitchanalysis::collect(tracks, vocal);
    CHECK(segments.size() == 2);
    CHECK(segments.size() == 2 && segments[0].start == 48000 && segments[0].mono.size() == 48000);
    CHECK(segments.size() == 2 && segments[1].start == 240000);

    const auto points = pitchanalysis::analyse(segments, tracks.project().tempo().sampleRate());
    CHECK(!points.empty());
    for (std::size_t i = 1; i < points.size(); ++i) CHECK(points[i].sample >= points[i - 1].sample);
    CHECK_NEAR(midiBetween(points, 2.2, 3.8), 57.0, 0.05);
    CHECK_NEAR(midiBetween(points, 10.2, 10.8), 60.0, 0.05);
    CHECK(midiBetween(points, 4.2, 9.8) == 0.0);                // nothing between the takes
    // A gap point ends each take, so the line is not drawn across the silence.
    int gaps = 0;
    for (const auto& p : points) if (p.midi == 0.0f && p.sample > 93600 && p.sample < 98400) ++gaps;
    CHECK(gaps >= 1);

    // A clip's own monitor sees only that clip.
    const int second = tracks.project().findTrack(vocal)->audioClips[1].id;
    const auto own = pitchanalysis::collect(tracks, Project::clipEffectsId(second));
    CHECK(own.size() == 1 && own[0].start == 240000);

    // Trimming the take changes what is analysed.
    const int first = tracks.project().findTrack(vocal)->audioClips[0].id;
    CHECK(tracks.trimClipStartAtBeat(vocal, first, 3.0));
    const auto trimmed = pitchanalysis::collect(tracks, vocal);
    CHECK(trimmed.size() == 2 && trimmed[0].start == 72000 && trimmed[0].mono.size() == 24000);

    std::atomic<bool> cancel{true};
    CHECK(pitchanalysis::analyse(segments, 48000.0, &cancel).empty());
    CHECK(pitchanalysis::collect(tracks, -42).empty());
}

namespace {

// The line of an owner as the monitor hears it.
std::vector<pitchanalysis::Point> heardLine(const TrackList& tracks, int owner, std::shared_ptr<Processor> board = nullptr)
{
    return pitchanalysis::analyse(pitchanalysis::render(pitchanalysis::collectAsHeard(tracks, owner, std::move(board))),
                                  tracks.project().tempo().sampleRate());
}

// A gate that shuts everything out (threshold at 0 dB, 80 dB down).
mixfx::Settings shut()
{
    auto gate = mixfx::defaults(mixfx::Gate);
    gate.values["threshold"] = 0.0f;
    gate.values["range"] = 80.0f;
    return gate;
}

} // namespace

TEST(pitchanalysis, without_effects_the_heard_audio_is_the_recorded_audio)
{
    TrackList tracks;
    const int vocal = tracks.addVocalTrack();
    CHECK(tracks.attachTake(vocal, 48000, sung(220.0, 1.0, "a3.wav"), false));
    CHECK(tracks.attachTake(vocal, 240000, sung(261.63, 0.5, "c4.wav"), true));   // recorded with effects
    CHECK(tracks.addTrackEffect(vocal, std::string(mixfx::PitchMonitor)) > 0);
    const auto dry = pitchanalysis::collect(tracks, vocal);
    const auto heard = pitchanalysis::render(pitchanalysis::collectAsHeard(tracks, vocal));
    CHECK(heard.size() == dry.size());
    for (std::size_t i = 0; i < heard.size() && i < dry.size(); ++i)
        CHECK(heard[i].start == dry[i].start && heard[i].mono == dry[i].mono);
}

TEST(pitchanalysis, the_line_hears_the_effects_before_the_monitor_and_not_after)
{
    TrackList tracks;
    const int vocal = tracks.addVocalTrack();
    CHECK(tracks.attachTake(vocal, 48000, sung(220.0, 1.0, "a3.wav"), false));     // beats 2..4, A3
    CHECK(tracks.addTrackEffect(vocal, std::string(mixfx::Gate)) > 0);
    CHECK(tracks.addTrackEffect(vocal, std::string(mixfx::PitchMonitor)) > 0);
    CHECK(tracks.setMixEffect(vocal, mixfx::Gate, shut()).changed);
    CHECK_NEAR(midiBetween(pitchanalysis::analyse(pitchanalysis::collect(tracks, vocal), 48000.0), 2.2, 3.8), 57.0, 0.05);
    CHECK(midiBetween(heardLine(tracks, vocal), 2.2, 3.8) == 0.0);            // the gate shuts it out

    auto bypassed = shut();
    bypassed.bypassed = true;                                                   // a bypassed effect is not heard
    CHECK(tracks.setMixEffect(vocal, mixfx::Gate, bypassed).changed);
    CHECK_NEAR(midiBetween(heardLine(tracks, vocal), 2.2, 3.8), 57.0, 0.05);

    CHECK(tracks.setMixEffect(vocal, mixfx::Gate, shut()).changed);           // after the monitor: not heard
    const auto& effects = tracks.project().findTrack(vocal)->effects;
    const int gateId = effects[0].type == mixfx::Gate ? effects[0].id : effects[1].id;
    CHECK(tracks.moveTrackEffect(vocal, gateId, 1).changed);
    CHECK(tracks.project().findTrack(vocal)->effects[1].type == mixfx::Gate);
    CHECK_NEAR(midiBetween(heardLine(tracks, vocal), 2.2, 3.8), 57.0, 0.05);
}

TEST(pitchanalysis, clip_effects_are_heard_and_takes_recorded_with_effects_skip_the_tracks)
{
    TrackList tracks;
    const int vocal = tracks.addVocalTrack();
    CHECK(tracks.attachTake(vocal, 48000, sung(220.0, 1.0, "a3.wav"), false));     // beats 2..4
    CHECK(tracks.attachTake(vocal, 240000, sung(261.63, 0.5, "c4.wav"), false));   // beats 10..11
    const int first = tracks.project().findTrack(vocal)->audioClips[0].id;
    const int firstFx = Project::clipEffectsId(first);
    CHECK(tracks.addTrackEffect(firstFx, std::string(mixfx::Gate)) > 0);
    CHECK(tracks.setMixEffect(firstFx, mixfx::Gate, shut()).changed);
    // The track's monitor hears the first take through its gate, the second as recorded.
    auto line = heardLine(tracks, vocal);
    CHECK(midiBetween(line, 2.2, 3.8) == 0.0);
    CHECK_NEAR(midiBetween(line, 10.2, 10.8), 60.0, 0.05);
    // So does the clip's own monitor, placed after the gate; before it, it hears the take.
    CHECK(tracks.addTrackEffect(firstFx, std::string(mixfx::PitchMonitor)) > 0);
    CHECK(midiBetween(heardLine(tracks, firstFx), 2.2, 3.8) == 0.0);
    const int monitorId = tracks.project().findTrack(vocal)->audioClips[0].fx.effects[1].id;
    CHECK(tracks.moveTrackEffect(firstFx, monitorId, 0).changed);
    CHECK_NEAR(midiBetween(heardLine(tracks, firstFx), 2.2, 3.8), 57.0, 0.05);

    // A take recorded with the track's effects does not go through them again.
    TrackList other;
    const int v = other.addVocalTrack();
    CHECK(other.attachTake(v, 48000, sung(220.0, 1.0, "dry.wav"), false));
    CHECK(other.attachTake(v, 240000, sung(261.63, 0.5, "printed.wav"), true));
    CHECK(other.addTrackEffect(v, std::string(mixfx::Gate)) > 0);
    CHECK(other.setMixEffect(v, mixfx::Gate, shut()).changed);
    line = heardLine(other, v);
    CHECK(midiBetween(line, 2.2, 3.8) == 0.0);
    CHECK_NEAR(midiBetween(line, 10.2, 10.8), 60.0, 0.05);

    std::atomic<bool> cancel{true};
    CHECK(pitchanalysis::render(pitchanalysis::collectAsHeard(other, v), &cancel).empty());
}

TEST(pitchanalysis, a_pitch_pedal_on_the_pedalboard_moves_the_line)
{
    TrackList tracks;
    const int guitar = tracks.addInstrumentTrackOfType("Electric Guitar");
    CHECK(tracks.attachTake(guitar, 48000, sung(220.0, 1.0, "a3.wav"), false));
    CHECK(tracks.addTrackEffect(guitar, std::string(mixfx::PitchMonitor)) > 0);
    CHECK(tracks.project().findTrack(guitar)->effects.front().type == "guitarsuite");
    auto slot = std::make_shared<PedalSlot>();
    slot->id = 1;
    slot->type = "pedal.pitchshift";
    slot->processor = PedalRegistry::create("pedal.pitchshift");
    CHECK(slot->processor != nullptr);
    if (!slot->processor) return;
    for (const auto& p : slot->processor->parameters()) {
        if (p->id == "semitones") p->set(7.0f);
        if (p->id == "mix") p->set(1.0f);
    }
    auto board = std::make_shared<GuitarSuite>(std::vector<std::shared_ptr<PedalSlot>>{slot});
    CHECK_NEAR(midiBetween(heardLine(tracks, guitar, board), 2.4, 3.8), 64.0, 0.3);   // a fifth up
    CHECK_NEAR(midiBetween(heardLine(tracks, guitar), 2.2, 3.8), 57.0, 0.05);         // no board given: as recorded
}
