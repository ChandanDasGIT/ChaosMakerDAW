#include "testkit.h"
#include "common/engine/audioengine.h"
#include "common/engine/snapshotbuilder.h"
#include "common/persistence/projectdocument.h"
#include "common/session/tracklist.h"
#include "common/session/trackorder.h"
#include "common/trackEffectsPanel/plugins/mixFx/mixfxfactory.h"

#include <cmath>
#include <memory>
#include <vector>

namespace {

std::vector<int> ids(const std::vector<TrackList::KeyChoice>& choices)
{
    std::vector<int> out;
    for (const auto& c : choices) out.push_back(c.id);
    return out;
}

// Runs an effect over a steady signal with a steady key (nullptr: no key) and returns the level
// of the last sample.
float run(MixEffect& effect, float level, const float* keyLevel)
{
    constexpr int frames = 256;
    std::vector<float> left(frames), right(frames), keyLeft(frames), keyRight(frames);
    float* audio[]{left.data(), right.data()};
    float* key[]{keyLeft.data(), keyRight.data()};
    AudioView keyView{key, 2, frames};
    for (int block = 0; block < 200; ++block) {             // about a second
        for (int i = 0; i < frames; ++i) {
            const float sign = (i & 1) ? -1.0f : 1.0f;
            left[std::size_t(i)] = right[std::size_t(i)] = sign * level;
            keyLeft[std::size_t(i)] = keyRight[std::size_t(i)] = keyLevel ? sign * *keyLevel : 0.0f;
        }
        ProcessContext context;
        context.audio = {audio, 2, frames};
        context.sampleRate = 48000.0;
        context.key = keyLevel ? &keyView : nullptr;
        effect.process(context);
    }
    return std::abs(left.back());
}

// Leaves the level of the key it hears (0 without one) in every sample: an effect's ears.
class KeyProbe : public Processor {
public:
    std::string typeId() const override { return "probe"; }
    void prepare(double, int) override {}
    void reset() noexcept override {}
    void process(ProcessContext& c) noexcept override { heard = c.key ? c.key->channel(0)[c.audio.frames - 1] : 0.0f; }
    bool keepsRunning() const noexcept override { return true; }
    float heard = -1.0f;
};

class Constant : public Processor {
public:
    explicit Constant(float value) : m_value(value) {}
    std::string typeId() const override { return "constant"; }
    void prepare(double, int) override {}
    void reset() noexcept override {}
    void process(ProcessContext& c) noexcept override
    {
        for (int ch = 0; ch < c.audio.channelCount; ++ch)
            for (int i = 0; i < c.audio.frames; ++i) c.audio.channel(ch)[i] += m_value;
    }
    bool keepsRunning() const noexcept override { return true; }

private:
    float m_value;
};

} // namespace

TEST(sidechain, the_render_order_puts_heard_tracks_and_folder_contents_first_and_finds_loops)
{
    // Rows 0..3; row 0 hears row 2; row 1 is in folder row 3.
    const auto order = trackorder::renderOrder({-1, 3, -1, -1}, {{2}, {}, {}, {}});
    CHECK(order && (*order == std::vector<std::size_t>{1, 2, 0, 3}));
    CHECK(!trackorder::renderOrder({-1, -1}, {{1}, {0}}));               // each hears the other
    CHECK(!trackorder::renderOrder({-1, 0}, {{}, {0}}));                 // a track hears its own folder
    CHECK(trackorder::renderOrder({-1, 0}, {{1}, {}}).has_value());      // a folder may hear its track
    CHECK((*trackorder::renderOrder({-1, -1, -1}, {{}, {}, {}}) == std::vector<std::size_t>{0, 1, 2}));
}

TEST(sidechain, a_keyed_compressor_and_gate_follow_the_key_not_their_input)
{
    auto compressor = mixfx::create("compressor");
    compressor->prepare(48000.0, 256);
    auto settings = mixfx::defaults("compressor");
    settings.values["threshold"] = -30; settings.values["ratio"] = 20; settings.values["knee"] = 0;
    compressor->apply(settings);
    const float quiet = 0.01f, loud = 1.0f;                               // -40 dB and 0 dB
    CHECK_NEAR(run(*compressor, 0.5f, &quiet), 0.5f, 0.01f);              // a quiet key: no ducking
    compressor->reset();
    CHECK(run(*compressor, 0.5f, &loud) < 0.05f);                         // a loud key ducks it
    compressor->reset();
    CHECK(run(*compressor, 0.01f, &loud) < 0.002f);                       // even a quiet track
    compressor->reset();
    CHECK(run(*compressor, 0.5f, nullptr) < 0.1f);                        // no key: its own level

    auto gate = mixfx::create("gate");
    gate->prepare(48000.0, 256);
    auto gating = mixfx::defaults("gate");
    gating.values["threshold"] = -30; gating.values["range"] = 60;
    gate->apply(gating);
    CHECK(run(*gate, 0.5f, &quiet) < 0.01f);                              // a quiet key closes it
    gate->reset();
    CHECK_NEAR(run(*gate, 0.001f, &loud), 0.001f, 1e-4f);                 // a loud key opens it
}

TEST(sidechain, a_compressor_offers_other_tracks_but_never_a_loop)
{
    TrackList list;
    const int kick = list.addAudioTrack(), bass = list.addAudioTrack(), folder = list.addFolderTrack();
    const int pad = list.addAudioTrack();
    CHECK(list.moveIntoFolder(pad, folder));
    CHECK(list.keyChoices(bass, "reverb").empty());                       // only the compressor and gate
    CHECK(list.keyChoices(bass, "compressor").front().name == "Own input");
    CHECK((ids(list.keyChoices(bass, "compressor")) == std::vector<int>{0, kick, folder, pad}));
    CHECK((ids(list.keyChoices(pad, "gate")) == std::vector<int>{0, kick, bass}));   // not its folder
    CHECK(list.setMixEffectKey(bass, "compressor", kick).changed);
    CHECK(list.mixEffect(bass, "compressor")->keyTrack == kick && list.keyChoice(bass, "compressor") == 1);
    CHECK((ids(list.keyChoices(kick, "compressor")) == std::vector<int>{0, folder, pad}));   // the bass hears it
    CHECK(!list.setMixEffectKey(kick, "compressor", bass).accepted);
    CHECK(!list.setMixEffectKey(bass, "compressor", bass).accepted);
    CHECK(!list.setMixEffectKey(bass, "reverb", kick).accepted);
    CHECK(list.setMixEffectKey(bass, "compressor", 0).changed && list.mixEffect(bass, "compressor")->keyTrack == 0);
    CHECK(list.setMixEffectKey(bass, "compressor", kick).changed);
    CHECK(list.removeTrack(kick));
    CHECK(list.keyChoice(bass, "compressor") == 0);                       // its key is gone: own input
}

TEST(sidechain, keys_are_saved_in_the_project_by_row)
{
    TrackList list;
    list.project().tempo().set(120.0, 4, 4, 48000.0);
    const int bass = list.addAudioTrack(), kick = list.addAudioTrack();
    CHECK(list.addTrackEffect(bass, "compressor") > 0);
    CHECK(list.setMixEffectKey(bass, "compressor", kick).changed);
    persistence::ProjectFileContent loaded;
    std::string error;
    const auto text = persistence::ProjectDocument::serialize(list.project(), {}, {"", ""});
    CHECK(persistence::ProjectDocument::deserialize(text, loaded, error, 48000.0));
    const auto& tracks = loaded.project.tracks();
    CHECK(tracks.size() == 2);
    if (tracks.size() == 2) CHECK(tracks[0]->mixEffect("compressor").keyTrack == tracks[1]->id);
}

TEST(sidechain, the_snapshot_renders_the_key_first_and_hands_it_to_the_effect)
{
    TrackList list;
    list.project().tempo().set(120.0, 4, 4, 48000.0);
    const int bass = list.addAudioTrack(), kick = list.addAudioTrack(), other = list.addAudioTrack();
    CHECK(list.addTrackEffect(bass, "compressor") > 0);
    AudioClip clip;                                                       // something to play, so its chain runs
    clip.length = 24000;
    clip.poolId = "take";
    clip.effectsPrinted = false;
    CHECK(list.project().addAudioClip(bass, clip) > 0);
    CHECK(list.setMixEffectKey(bass, "compressor", kick).changed);
    std::unordered_map<int, SnapshotBuilder::TrackEffects> effects;
    for (const auto& t : list.project().tracks()) effects[t->id].meters = std::make_shared<TrackMeters>();
    SnapshotBuilder::ensureMixEffects(effects[bass], {"compressor"}, 48000.0, 256);
    auto snapshot = SnapshotBuilder::buildPlaybackSnapshot(list.project(), nullptr, effects, false);
    std::vector<int> order;
    for (const auto& t : snapshot->tracks) order.push_back(t.trackId);
    CHECK((order == std::vector<int>{kick, bass, other}));
    CHECK(snapshot->keys.size() == 1);
    if (snapshot->tracks.size() != 3 || snapshot->tracks[1].chain.empty()) return;
    CHECK(snapshot->tracks[0].keyOut == 0 && snapshot->tracks[1].keyOut == -1 && snapshot->tracks[2].keyOut == -1);
    CHECK(!snapshot->tracks[1].chain.empty() && snapshot->tracks[1].chainKeys.size() == snapshot->tracks[1].chain.size());
    CHECK(snapshot->tracks[1].chainKeys.back() == 0);
}

TEST(sidechain, the_engine_hands_a_muted_keys_sound_to_the_listening_effect)
{
    for (const bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);
        auto source = std::make_shared<Constant>(0.4f);
        auto probe = std::make_shared<KeyProbe>();
        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);
        snapshot->keys.push_back(std::make_unique<BusAudio>());
        TrackRender kick, bass;
        kick.trackId = 1; kick.chain = {source.get()}; kick.keyOut = 0; kick.gain = 0.5f; kick.muted = true;
        bass.trackId = 2; bass.chain = {probe.get()}; bass.chainKeys = {0};
        snapshot->tracks = {kick, bass};
        engine.publishPlayback(std::move(snapshot));
        float left[128]{}, right[128]{};
        float* out[]{left, right};
        engine.renderBlock({{nullptr, 0, 0}, {out, 2, 128}, nullptr, 128});
        CHECK_NEAR(probe->heard, 0.4f * 0.5f * kick.panLeft, 1e-5);       // after its fader, though muted
        CHECK_NEAR(left[64], 0.0f, 1e-6);                                 // the muted key is not heard
    }
}
