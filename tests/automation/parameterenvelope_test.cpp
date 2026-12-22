#include "testkit.h"
#include "common/dsp/panlaw.h"
#include "common/engine/audioengine.h"
#include "common/engine/snapshotbuilder.h"
#include "common/persistence/effectchainjson.h"
#include "common/persistence/projectdocument.h"
#include "common/session/tracklist.h"

#include <cmath>
#include <limits>

using automation::ParameterId;
using persistence::ProjectDocument;
using persistence::ProjectFileContent;

namespace {
const ParameterId pan = automation::pan();
const ParameterId ratio{"compressor", "ratio"};
const ParameterId threshold{"compressor", "threshold"};

// 120 BPM at 48 kHz: a beat is 24000 samples.
struct Fixture {
    TrackList list;
    int track = 0, effect = 0;
    Fixture()
    {
        list.project().tempo().set(120.0, 4, 4, 48000.0);
        track = list.project().addTrack(TrackKind::Audio, "Vox").id;
        effect = list.addTrackEffect(track, "compressor");
    }
    const Track& at(int id) { return *list.project().findTrack(id); }
    const automation::VolumeEnvelope* line(const ParameterId& id) { return at(track).envelopeLine(id); }
};
}

TEST(parameterenvelope, pan_and_every_mixing_effect_slider_can_have_one_and_nothing_else)
{
    std::size_t count = 0;
    for (const auto& spec : mixfx::all()) {
        const bool offered = spec.type != mixfx::Denoise && spec.type != mixfx::PitchMonitor;
        std::size_t sliders = 0;
        for (const auto& control : spec.controls) {
            const bool slider = control.kind == mixfx::ControlKind::Slider;
            sliders += slider;
            CHECK(automation::findParameter({std::string(spec.type), std::string(control.id)}).has_value() == (offered && slider));
        }
        CHECK(automation::parametersOf(spec.type).size() == (offered ? sliders : 0));
        count += automation::parametersOf(spec.type).size();
    }
    CHECK(count == 49);
    CHECK(automation::parametersOf("eq").empty() && automation::parametersOf("").empty());
    CHECK(automation::findParameter(pan).has_value());
    CHECK(!automation::findParameter({}) && !automation::findParameter({"compressor", "nope"}));
}

TEST(parameterenvelope, levels_run_evenly_over_the_sliders_range)
{
    const auto p = *automation::findParameter(ratio);
    CHECK_NEAR(automation::valueForLevel(p, 0.0), 1.0, 1e-9);
    CHECK_NEAR(automation::valueForLevel(p, 0.5), 10.5, 1e-9);
    CHECK_NEAR(automation::valueForLevel(p, 2.0), 20.0, 1e-9);
    CHECK_NEAR(automation::levelForValue(p, 4.0), 3.0 / 19.0, 1e-9);
    CHECK(automation::levelForValue(p, 99.0) == 1.0 && automation::levelForValue(p, std::nan("")) == 0.0);
    CHECK(automation::valueForLevel(p, std::nan("")) == p.min);
    CHECK_NEAR(automation::valueForLevel(*automation::findParameter(pan), 0.5), 0.0, 1e-12);
}

TEST(parameterenvelope, showing_one_starts_it_where_the_control_stands_and_is_not_an_undo_step)
{
    Fixture f;
    CHECK(f.list.project().setTrackPan(f.track, 0.5f));
    CHECK(f.list.setEnvelopeShown(f.track, true, pan).changed);
    CHECK(f.list.setEnvelopeShown(f.track, true, ratio).changed);   // never set: at its default, 4:1
    CHECK(!f.list.canUndo());
    CHECK(f.line(pan)->points().size() == 1);
    CHECK_NEAR(f.line(pan)->points()[0].level, 0.75, 1e-6);
    CHECK_NEAR(f.line(ratio)->points()[0].level, 3.0 / 19.0, 1e-6);
    CHECK(f.line(pan)->shown() && !f.at(f.track).volumeEnvelope.shown());
    CHECK(f.list.setEnvelopeShown(f.track, true, pan).accepted && !f.list.setEnvelopeShown(f.track, true, pan).changed);
    CHECK(!f.list.setEnvelopeShown(f.track, true, {"delay", "mix"}).accepted);   // no delay on the track
    CHECK(!f.list.setEnvelopeShown(f.track, true, {"compressor", "nope"}).accepted);
    CHECK(f.list.setEnvelopeShown(f.track, false, pan).changed && f.line(pan)->active());
}

TEST(parameterenvelope, edits_undo_and_leave_the_other_lines_alone)
{
    Fixture f;
    f.list.setEnvelopeShown(f.track, true, pan);
    f.list.setEnvelopeShown(f.track, true, ratio);
    CHECK(f.list.addEnvelopePointAtBeat(f.track, 4.0, 1.0, pan) == 1);
    CHECK(f.list.moveEnvelopePointAtBeat(f.track, 1, 5.0, 0.25, false, pan).changed);
    CHECK(f.list.moveEnvelopePointAtBeat(f.track, 1, 6.0, 0.5, true, pan).changed);   // one drag
    CHECK(f.line(pan)->points()[1].position == 144000);
    CHECK(f.line(ratio)->points().size() == 1 && f.at(f.track).volumeEnvelope.points().empty());
    CHECK(f.list.envelopePointBeats(f.track, pan).size() == 2);
    CHECK_NEAR(f.list.envelopeLevelAtBeat(f.track, 3.0, pan), 0.5, 1e-6);
    f.list.undo();
    CHECK(f.line(pan)->points()[1].position == 96000 && f.line(pan)->points()[1].level == 1.0);
    // A drag on another parameter's point with the same index is its own step.
    CHECK(f.list.moveEnvelopePointAtBeat(f.track, 0, 1.0, 0.25, false, pan).changed);
    const auto steps = f.list.project().stepCount();
    CHECK(f.list.moveEnvelopePointAtBeat(f.track, 0, 1.0, 0.25, true, ratio).changed);
    CHECK(f.list.project().stepCount() == steps + 1);
    f.list.undo(); f.list.undo();
    CHECK(f.list.setEnvelopePointShape(f.track, 0, automation::CurveShape::Hold, pan).changed);
    CHECK(f.list.setEnvelopeBypassed(f.track, true, pan).changed && !f.line(pan)->active() && f.line(ratio)->active());
    f.list.undo();
    CHECK(f.line(pan)->active());
    CHECK(f.list.removeEnvelopePoint(f.track, 1, pan).changed && f.line(pan)->points().size() == 1);
    f.list.undo();
    CHECK(f.line(pan)->points().size() == 2);
    CHECK(f.list.setEnvelopeHeight(f.track, 100.0, pan).changed);
    CHECK(f.at(f.track).parameterEnvelopes[0].height == 100.0f && f.at(f.track).envelopeHeight == 64.0f);
    CHECK(f.list.addEnvelopePointAtBeat(f.track, 1.0, 0.5, threshold) == -1);   // never shown
    CHECK(!f.list.setEnvelopeOverClips(f.track, true, threshold).accepted);
    // With no points left the line sits at the control.
    CHECK(f.list.removeEnvelopePoint(f.track, 0, ratio).changed);
    CHECK_NEAR(f.list.envelopeLevelAtBeat(f.track, 9.0, ratio), 3.0 / 19.0, 1e-6);
    CHECK_NEAR(f.list.envelopeCurve(f.track, 0.0, 1.0, 1, ratio).front().level, 3.0 / 19.0, 1e-6);
}

TEST(parameterenvelope, removing_an_effect_takes_its_envelopes_and_one_undo_brings_both_back)
{
    Fixture f;
    const int delay = f.list.addTrackEffect(f.track, "delay");
    f.list.setEnvelopeShown(f.track, true, pan);
    f.list.setEnvelopeShown(f.track, true, ratio);
    f.list.setEnvelopeShown(f.track, true, threshold);
    CHECK(f.list.addEnvelopePointAtBeat(f.track, 2.0, 1.0, ratio) == 1);
    const auto steps = f.list.project().stepCount();
    CHECK(f.list.removeTrackEffect(f.track, delay).changed);   // no envelopes: no step, as before
    CHECK(f.list.project().stepCount() == steps);
    CHECK(f.list.removeTrackEffect(f.track, f.effect).changed);
    CHECK(f.list.project().stepCount() == steps + 1);
    CHECK(!f.line(ratio) && !f.line(threshold) && f.line(pan));
    CHECK(f.list.undo() == f.track);
    const auto& effects = f.at(f.track).effects;
    CHECK(std::count_if(effects.begin(), effects.end(), [](const auto& s) { return s.type == "compressor"; }) == 1);
    CHECK(effects.back().id == f.effect);
    CHECK(f.line(ratio) && f.line(ratio)->points().size() == 2 && f.line(threshold));
    f.list.undo();   // the point added before the removal is still undoable
    CHECK(f.line(ratio)->points().size() == 1);
    f.list.redo(); f.list.redo();
    CHECK(!f.line(ratio) && !f.at(f.track).hasParameter(ratio));
    // Added again by hand before the undo: not twice on the chain.
    CHECK(f.list.addTrackEffect(f.track, "compressor") > 0);
    f.list.undo();
    CHECK(std::count_if(effects.begin(), effects.end(), [](const auto& s) { return s.type == "compressor"; }) == 1);
    CHECK(f.line(ratio) && f.line(ratio)->points().size() == 2);
}

TEST(parameterenvelope, importing_a_chain_keeps_the_envelopes_of_effects_it_also_has)
{
    Fixture f;
    f.list.addTrackEffect(f.track, "delay");
    const ParameterId mix{"delay", "mix"};
    f.list.setEnvelopeShown(f.track, true, ratio);
    f.list.setEnvelopeShown(f.track, true, mix);
    persistence::chainjson::ImportPlan plan;
    plan.addTypes = {"compressor", "reverb"};
    CHECK(f.list.importEffectChain(f.track, plan).effects);
    CHECK(f.line(ratio) && !f.line(mix));
    CHECK(f.at(f.track).hasParameter({"reverb", "size"}));
    f.list.undo();
    CHECK(f.line(mix) && f.at(f.track).hasParameter(mix) && f.at(f.track).hasParameter({"reverb", "size"}));
}

TEST(parameterenvelope, range_edits_move_every_line_with_the_volume_and_undo_together)
{
    Fixture f;
    for (const auto& id : {ParameterId{}, pan, ratio}) {
        f.list.setEnvelopeShown(f.track, true, id);
        CHECK(f.list.addEnvelopePointAtBeat(f.track, 8.0, 1.0, id) == 1);
    }
    const auto same = [&] {
        for (const auto& id : {pan, ratio}) {
            CHECK(f.line(id)->points().size() == f.line({})->points().size());
            for (std::size_t i = 0; i < f.line({})->points().size(); ++i)
                CHECK(f.line(id)->points()[i].position == f.line({})->points()[i].position);
        }
    };
    CHECK(f.list.deleteRange(2.0, 4.0, true).changed);
    same();
    CHECK(f.line(pan)->points().back().position == 6 * 24000);
    f.list.undo();
    same();
    CHECK(f.line(pan)->points().size() == 2 && f.line(pan)->points().back().position == 8 * 24000);

    CHECK(f.list.copyRange(6.0, 8.0));
    CHECK(f.list.clipboardEnvelopes().size() == 3);
    f.list.pasteClips(f.track, 10.0);
    same();
    CHECK(f.line(ratio)->points().back().position == 12 * 24000);
    f.list.undo();
    same();

    // Onto a track without the compressor: volume and pan land, its line does not.
    const int plain = f.list.project().addTrack(TrackKind::Audio, "Plain").id;
    f.list.pasteClips(plain, 0.0);
    CHECK(f.at(plain).envelopeLine({})->points().size() == 2 && f.at(plain).envelopeLine(pan)->points().size() == 2);
    CHECK(!f.at(plain).envelopeLine(ratio));
    f.list.undo();
    CHECK(f.at(plain).envelopeLine(pan)->points().empty());
}

TEST(parameterenvelope, saves_and_opens_with_the_project)
{
    Fixture f;
    f.list.setEnvelopeShown(f.track, true, pan);
    f.list.setEnvelopeShown(f.track, true, ratio);
    CHECK(f.list.addEnvelopePoint(f.track, 9'000'000'000LL, 1.0, ratio) == 1);
    f.list.setEnvelopePointShape(f.track, 0, automation::CurveShape::FastEnd, ratio);
    f.list.setEnvelopeOverClips(f.track, true, ratio);
    f.list.setEnvelopeBypassed(f.track, true, pan);
    f.list.setEnvelopeHeight(f.track, 90.0, ratio);
    const auto saved = ProjectDocument::serialize(f.list.project(), {}, {""});
    ProjectFileContent loaded;
    std::string error;
    CHECK(ProjectDocument::deserialize(saved, loaded, error, 96000.0));
    const auto& track = *loaded.project.tracks()[0];
    CHECK(track.parameterEnvelopes.size() == 2);
    CHECK(track.envelopeLine(pan)->bypassed() && track.envelopeLine(pan)->shown());
    const auto& line = *track.envelopeLine(ratio);
    CHECK(line.points()[1].position == 18'000'000'000LL && line.points()[0].shape == automation::CurveShape::FastEnd);
    CHECK(line.overClips() && track.parameterEnvelopes[1].height == 90.0f);
    CHECK(!loaded.project.canUndo());

    TrackList plain;
    plain.project().addTrack(TrackKind::Audio, "Plain");
    CHECK(ProjectDocument::serialize(plain.project(), {}, {""}).find("parameterEnvelopes") == std::string::npos);

    const auto open = [&](const std::string& list) {
        return ProjectDocument::deserialize(R"({"format":"ChaosMakerProject","version":2,"project":{"version":1,"bpm":120.0,
            "sampleRate":48000.0,"numerator":4,"denominator":4,"tracks":[{"name":"T1","type":"Audio","volume":1.0,
            "effects":["compressor"],"parameterEnvelopes":)" + list + R"(,"eq":[0,0,0,0,0,0,0,0,0,0],"clips":[]}]},"trackEffects":[""]})",
            loaded, error, 48000.0);
    };
    const std::string points = R"("points":[{"position":"0","level":0.5}])";
    CHECK(open("[]"));
    CHECK(open("[{\"effect\":\"\",\"control\":\"pan\"," + points + "}]"));
    CHECK(open("[{\"effect\":\"compressor\",\"control\":\"mix\"," + points + "}]"));
    for (const std::string& bad : {std::string("{}"), std::string("[1]"),
                                   "[{\"control\":\"pan\"," + points + "}]",
                                   "[{\"effect\":\"\",\"control\":\"\"," + points + "}]",
                                   "[{\"effect\":\"delay\",\"control\":\"mix\"," + points + "}]",
                                   "[{\"effect\":\"\",\"control\":\"pan\",\"height\":5," + points + "}]",
                                   "[{\"effect\":\"\",\"control\":\"pan\"," + points + "},{\"effect\":\"\",\"control\":\"pan\"," + points + "}]",
                                   std::string(R"([{"effect":"","control":"pan","points":[{"position":"0","level":2}]}])")}) {
        CHECK(!open(bad));
        CHECK(error == "Invalid parameter envelope.");
    }
}

namespace {
// Plays 0.25 on both sides (a clip that goes through the track's effects) in blocks of
// `block` samples; the first block starts at `from`.
struct Played { std::vector<float> l, r; };
Played play(TrackList& list, int frames, int block, std::int64_t from = 0)
{
    auto audio = std::make_shared<AudioData>();
    audio->sampleRate = 48000;
    audio->frames = 96000;
    audio->channels = {std::vector<float>(96000, 0.25f), std::vector<float>(96000, 0.25f)};
    std::string error;
    ProjectFileContent copy;
    CHECK(ProjectDocument::deserialize(ProjectDocument::serialize(list.project(), {}, {""}), copy, error, 48000.0));
    AudioClip clip;
    clip.poolId = "tone";
    clip.length = 96000;
    clip.effectsPrinted = false;
    const int id = copy.project.tracks()[0]->id;
    CHECK(copy.project.addAudioClip(id, clip) > 0);
    std::unordered_map<int, SnapshotBuilder::TrackEffects> effects;
    std::vector<std::string> types;
    for (const auto& slot : copy.project.tracks()[0]->effects) types.push_back(slot.type);
    SnapshotBuilder::ensureMixEffects(effects[id], types, 48000.0, block);
    SnapshotBuilder::syncTrackEq(copy.project, effects);
    AudioEngine engine{nullptr};
    engine.deviceChanged(48000.0, block);
    engine.publishPlayback(SnapshotBuilder::buildPlaybackSnapshot(
        copy.project, [&](const std::string&) { return std::shared_ptr<const AudioData>(audio); }, effects));
    CHECK(engine.post({EngineCommand::Type::Seek, from}));
    CHECK(engine.post({EngineCommand::Type::Play}));
    Played out{std::vector<float>(std::size_t(frames)), std::vector<float>(std::size_t(frames))};
    for (int at = 0; at < frames; at += block) {
        const int n = std::min(block, frames - at);
        float* channels[]{out.l.data() + at, out.r.data() + at};
        AudioIO io{{nullptr, 0, 0}, {channels, 2, n}, nullptr, n};
        engine.renderBlock(io);
    }
    engine.stop();
    return out;
}
}

TEST(parameterenvelope, the_pan_line_moves_the_sound_smoothly_and_bypass_gives_the_knob_back)
{
    Fixture f;
    f.list.removeTrackEffect(f.track, f.effect);
    f.list.project().setTrackPan(f.track, 1.0f);   // the knob: hard right
    const auto knob = play(f.list, 4096, 512);
    CHECK_NEAR(knob.l[2000], 0.0f, 1e-6);
    f.list.setEnvelopeShown(f.track, true, pan);
    CHECK(f.list.moveEnvelopePoint(f.track, 0, 0, 0.0, false, pan).changed);   // hard left
    CHECK(f.list.addEnvelopePoint(f.track, 4096, 1.0, pan) == 1);              // to hard right
    const auto moved = play(f.list, 4096, 512);
    CHECK_NEAR(moved.l[0], 0.25f, 1e-5);
    CHECK_NEAR(moved.r[0], 0.0f, 1e-5);
    CHECK(moved.r[4095] > 0.249f && moved.l[4095] < 0.001f);
    float step = 0.0f;
    for (std::size_t i = 1; i < moved.l.size(); ++i) {
        const auto wanted = panlaw::balance(double(i) / 2048.0 - 1.0);
        CHECK(std::abs(moved.l[i] - 0.25f * wanted.left) < 0.006f && std::abs(moved.r[i] - 0.25f * wanted.right) < 0.006f);   // straight within a block
        step = std::max({step, std::abs(moved.l[i] - moved.l[i - 1]), std::abs(moved.r[i] - moved.r[i - 1])});
    }
    CHECK(step < 0.0003f);   // no jumps between blocks
    f.list.setEnvelopeBypassed(f.track, true, pan);
    const auto bypassed = play(f.list, 4096, 512);
    CHECK(bypassed.l == knob.l && bypassed.r == knob.r);
}

TEST(parameterenvelope, an_effect_line_drives_its_slider_from_the_first_sample_and_bypass_gives_the_knob_back)
{
    Fixture f;
    const ParameterId makeup{"compressor", "makeup"};
    auto settings = mixfx::defaults("compressor");
    for (const auto& [id, value] : {std::pair{"threshold", 0.0}, {"knee", 0.0}}) mixfx::withValue(*mixfx::find("compressor"), settings, id, value);
    f.list.setMixEffect(f.track, "compressor", settings);
    const auto knob = play(f.list, 24000, 512);
    CHECK_NEAR(knob.l[20000], 0.25f, 1e-4);
    f.list.setEnvelopeShown(f.track, true, makeup);
    CHECK(play(f.list, 24000, 512).l == knob.l);           // starts at the knob: nothing changes
    CHECK(f.list.moveEnvelopePoint(f.track, 0, 0, 0.5, false, makeup).changed);   // 12 dB
    const float louder = 0.25f * std::pow(10.0f, 12.0f / 20.0f);
    const auto held = play(f.list, 24000, 512);
    CHECK_NEAR(held.l[0], louder, 1e-3);                            // no glide up from the knob at the start
    CHECK_NEAR(held.l[20000], louder, 1e-3);
    // Down to 0 dB over 12000 samples: follows the line within the block and the slider's own glide.
    CHECK(f.list.addEnvelopePoint(f.track, 12000, 0.0, makeup) == 1);
    const auto falling = play(f.list, 24000, 256);
    for (int i = 4096; i < 12000; i += 500) {
        const float db = 20.0f * std::log10(falling.l[std::size_t(i)] / 0.25f), line = 12.0f * (1.0f - float(i) / 12000.0f);
        CHECK(db > line - 0.05f && db < line + 1.6f);               // 20 ms behind at 48 dB a second
    }
    CHECK_NEAR(falling.l[20000], 0.25f, 1e-3);
    // Playing from the middle starts on the line there.
    CHECK_NEAR(play(f.list, 256, 256, 6000).l[0], 0.25f * std::pow(10.0f, 6.0f / 20.0f), 1e-3);
    f.list.setEnvelopeBypassed(f.track, true, makeup);
    CHECK(play(f.list, 24000, 512).l == knob.l);
}

TEST(parameterenvelope, a_line_acts_when_the_sound_it_belongs_to_is_heard)
{
    // The limiter is 1 ms late; the clip is read early to make up for it, and so is the line.
    Fixture f;
    f.list.removeTrackEffect(f.track, f.effect);
    f.list.addTrackEffect(f.track, "compressor");
    f.list.addTrackEffect(f.track, "limiter");
    f.list.setEnvelopeShown(f.track, true, threshold);
    f.list.setEnvelopeShown(f.track, true, {"limiter", "gain"});
    std::unordered_map<int, SnapshotBuilder::TrackEffects> effects;
    SnapshotBuilder::ensureMixEffects(effects[f.track], {"compressor", "limiter"}, 48000.0, 512);
    AudioClip clip;
    clip.poolId = "tone"; clip.length = 48000; clip.effectsPrinted = false;
    f.list.project().addAudioClip(f.track, clip);
    auto audio = std::make_shared<AudioData>();
    audio->sampleRate = 48000; audio->frames = 48000; audio->channels = {std::vector<float>(48000, 0.1f)};
    const auto snapshot = SnapshotBuilder::buildPlaybackSnapshot(
        f.list.project(), [&](const std::string&) { return std::shared_ptr<const AudioData>(audio); }, effects);
    const auto& lines = snapshot->tracks[0].chainLines;
    const int late = effects[f.track].playbackMixEffects.at("limiter")->latencySamples();
    CHECK(late > 0 && lines.size() == 2);
    CHECK(lines[0].ahead == late && lines[1].ahead == late);
    CHECK(snapshot->tracks[0].chain[lines[0].processor] == effects[f.track].playbackMixEffects.at("compressor").get());
    CHECK(snapshot->tracks[0].chain[lines[1].processor] == effects[f.track].playbackMixEffects.at("limiter").get());
    CHECK(snapshot->tracks[0].monitorLines.size() == 2);            // the live sound too
}
