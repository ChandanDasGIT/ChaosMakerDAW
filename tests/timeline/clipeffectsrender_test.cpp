#include "testkit.h"
#include "common/engine/snapshotbuilder.h"
#include "common/recording/takerecorder.h"
#include "common/session/tracklist.h"
#include "exportDialog/songrender.h"
#include "timeline/clipeffectsrender.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;

struct Folder {
    fs::path path;
    explicit Folder(const char* name) : path(fs::temp_directory_path() / ("chaosmaker-clipfx-" + std::to_string(getpid()) + "-" + name))
    {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~Folder() { fs::remove_all(path); }
    int files() const { return int(std::distance(fs::directory_iterator(path), fs::directory_iterator())); }
};

// A stereo sound that is different everywhere: bursts of a rising tone.
std::shared_ptr<AudioData> sound(std::int64_t frames, double rate)
{
    auto audio = std::make_shared<AudioData>();
    audio->sampleRate = rate;
    audio->frames = frames;
    audio->channels.assign(2, std::vector<float>(std::size_t(frames)));
    for (std::int64_t i = 0; i < frames; ++i) {
        const double t = double(i) / rate, level = std::fmod(t, 0.25) < 0.12 ? 0.6 : 0.05;
        audio->channels[0][std::size_t(i)] = float(level * std::sin(6.28318 * (200 + 300 * t) * t));
        audio->channels[1][std::size_t(i)] = float(0.7 * level * std::sin(6.28318 * (310 + 100 * t) * t));
    }
    audio->buildWaveform();
    return audio;
}

std::vector<std::vector<float>> play(const TrackList& tracks, std::int64_t length)
{
    std::unordered_map<int, SnapshotBuilder::TrackEffects> effects;
    for (const auto& track : tracks.project().tracks())
        for (const auto& clip : track->audioClips) {
            if (!clip.fx.hasEffects()) continue;
            auto& fx = effects[Project::clipEffectsId(clip.id)];
            fx.playbackEq = std::make_shared<TenBandEq>();
            fx.playbackEq->prepare(48000, 512);
            fx.playbackChaosEq = std::make_shared<ChaosEq>();
            fx.playbackChaosEq->prepare(48000, 512);
            std::vector<std::string> types;
            for (const auto& slot : clip.fx.effects) types.push_back(slot.type);
            SnapshotBuilder::ensureMixEffects(fx, types, 48000, 512);
        }
    SnapshotBuilder::syncTrackEq(tracks.project(), effects);
    songrender::Options o;
    o.length = length;
    return songrender::render(SnapshotBuilder::buildPlaybackSnapshot(tracks.project(),
        [&](const std::string& id) { return tracks.audioFor(id); }, effects), o);
}

double loudest(const std::vector<std::vector<float>>& a)
{
    double peak = 0;
    for (const auto& c : a) for (float v : c) peak = std::max(peak, double(std::abs(v)));
    return peak;
}

double difference(const std::vector<std::vector<float>>& a, const std::vector<std::vector<float>>& b,
                  std::size_t from = 0, std::size_t to = SIZE_MAX)
{
    double worst = 0;
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t i = from; i < std::min(to, a[c].size()); ++i) worst = std::max(worst, double(std::abs(a[c][i] - b[c][i])));
    return worst;
}

struct Song {
    TrackList tracks;
    int track = 0, clip = 0;
    explicit Song(double rate = 48000)
    {
        tracks.setSampleRate(48000);
        track = tracks.addAudioTrack();
        tracks.audio()["take.wav"] = sound(std::int64_t(rate * 2), rate);
        tracks.mediaPaths().insert("take.wav");
        clip = tracks.addAudioClip(track, "take.wav", 9000, 48000, 7000);   // trimmed both sides
    }
    const AudioClip& now() const { return *tracks.findClip(track, clip); }
    void effect(const char* type) { CHECK(tracks.addTrackEffect(Project::clipEffectsId(clip), type) > 0); }
};
}

TEST(clipeffectsrender, a_clip_sounds_the_same_after_its_effects_are_applied)
{
    for (const char* type : {"compressor", "saturation", "denoise", "limiter", "delay", "eq", "chaoseq"})
        for (const bool turned : {false, true}) {
            Folder folder("same");
            Song song(turned ? 44100 : 48000);
            song.effect(type);
            const int fx = Project::clipEffectsId(song.clip);
            if (std::string(type) == "eq") CHECK(song.tracks.setEqBand(fx, 5, -9.0).accepted);
            if (turned) {   // reversed, upside down and louder
                CHECK(song.tracks.applyClipTool({song.clip}, TrackList::ClipTool::Reverse).changed);
                CHECK(song.tracks.applyClipTool({song.clip}, TrackList::ClipTool::InvertPolarity).changed);
                CHECK(song.tracks.applyClipTool({song.clip}, TrackList::ClipTool::Normalise).changed);
            }
            const auto was = song.now();
            const auto before = play(song.tracks, 72000);
            const auto result = clipeffectsrender::run(song.tracks.clipEffectsJobs({song.clip}), folder.path.string());
            CHECK(result.error.empty() && result.clips.size() == 1);
            CHECK(song.tracks.finishClipEffects(result).changed);
            const auto after = play(song.tracks, 72000);
            CHECK(loudest(before) > 0.05);
            // Up to the clip's start: an effect whose filter looks ahead (saturation) is heard a
            // moment before it, which a take that starts with the clip cannot hold.
            const auto start = std::size_t(was.start);
            const double inside = difference(before, after, start), lead = difference(before, after, start - 23, start);
            if (inside > 1e-6 || lead > 0) std::printf("    %s%s: %g inside, %g just before\n", type, turned ? " (turned)" : "", inside, lead);
            CHECK(inside <= 1e-4);
            CHECK(lead <= 1e-3);
            CHECK(difference(before, after, 0, start - 23) < 1e-9);
            const auto& clip = song.now();
            CHECK(!clip.fx.hasEffects() && clip.sourceOffset == 0 && clip.start == was.start && clip.length == was.length);
            CHECK(clip.gainDb == was.gainDb && clip.reversed == was.reversed && clip.polarityInverted == was.polarityInverted);
        }
}

TEST(clipeffectsrender, applying_changes_the_sound_file_and_reopens_from_disk)
{
    Folder folder("file");
    Song song;
    song.effect("saturation");
    const auto result = clipeffectsrender::run(song.tracks.clipEffectsJobs({song.clip}), folder.path.string());
    CHECK(result.clips.size() == 1);
    const auto file = loadTakeWav(result.clips[0].audio->path);
    CHECK(file->frames == 48000 && file->channels.size() == 2 && file->sampleRate == 48000);
    CHECK(difference(file->channels, result.clips[0].audio->channels) == 0);
    CHECK(fs::path(file->path).filename() == "take-fx.wav");
    const auto again = clipeffectsrender::run(song.tracks.clipEffectsJobs({song.clip}), folder.path.string());
    CHECK(fs::path(again.clips.at(0).audio->path).filename() == "take-fx-2.wav");   // never overwrites
}

TEST(clipeffectsrender, several_clips_are_one_undo_step_that_brings_the_effects_back)
{
    Folder folder("undo");
    Song song;
    song.effect("compressor");
    const int second = song.tracks.addAudioClip(song.track, "take.wav", 100000, 20000, 0);
    const int plain = song.tracks.addAudioClip(song.track, "take.wav", 200000, 20000, 0);
    CHECK(song.tracks.addTrackEffect(Project::clipEffectsId(second), "gate") > 0);
    CHECK(song.tracks.canApplyClipEffects({song.clip, plain}) && !song.tracks.canApplyClipEffects({plain}));
    const auto jobs = song.tracks.clipEffectsJobs({song.clip, second, plain});
    CHECK(jobs.size() == 2);   // the plain one is left alone
    CHECK(song.tracks.finishClipEffects(clipeffectsrender::run(jobs, folder.path.string())).changed);
    CHECK(!song.now().fx.hasEffects() && song.tracks.findClip(song.track, plain)->poolId == "take.wav");

    CHECK(song.tracks.undo());
    CHECK(song.now().poolId == "take.wav" && song.now().sourceOffset == 7000 && song.now().fx.effects.size() == 1);
    CHECK(song.tracks.findClip(song.track, second)->fx.effects.at(0).type == "gate");
    CHECK(song.tracks.redo());
    CHECK(song.now().poolId != "take.wav" && !song.now().fx.hasEffects());
    CHECK(!song.tracks.findClip(song.track, second)->fx.hasEffects());
}

TEST(clipeffectsrender, only_the_playing_take_is_replaced_and_the_others_stay_in_place)
{
    Folder folder("takes");
    Song song;
    song.tracks.audio()["other.wav"] = sound(96000, 48000);
    song.tracks.mediaPaths().insert("other.wav");
    auto clip = song.now();
    cliptakes::set(clip, {ClipTake{}, ClipTake{"other.wav", false, -500.0, {}}}, 0);
    CHECK(song.tracks.project().editClipGroup({{song.track, clip, false, song.track}}));
    song.effect("saturation");
    // Where the other take plays from, before and after.
    CHECK(song.tracks.setActiveTake({song.clip}, 1).changed);
    const auto offset = song.now().sourceOffset;
    CHECK(song.tracks.setActiveTake({song.clip}, 0).changed);
    CHECK(song.tracks.finishClipEffects(clipeffectsrender::run(song.tracks.clipEffectsJobs({song.clip}), folder.path.string())).changed);
    CHECK(cliptakes::count(song.now()) == 2 && song.now().sourceOffset == 0);
    CHECK(song.tracks.setActiveTake({song.clip}, 1).changed);
    CHECK(song.now().poolId == "other.wav" && song.now().sourceOffset == offset);
}

TEST(clipeffectsrender, cancel_a_failure_or_a_changed_clip_changes_nothing)
{
    Folder folder("nothing");
    Song song;
    song.effect("compressor");
    const int second = song.tracks.addAudioClip(song.track, "take.wav", 100000, 48000, 0);
    CHECK(song.tracks.addTrackEffect(Project::clipEffectsId(second), "gate") > 0);
    auto jobs = song.tracks.clipEffectsJobs({song.clip, second});

    const auto cancelled = clipeffectsrender::run(jobs, folder.path.string(), [](double part) { return part < 0.7; });
    CHECK(cancelled.cancelled && cancelled.clips.empty() && folder.files() == 0);   // the first was written already
    CHECK(!song.tracks.finishClipEffects(cancelled));

    auto broken = jobs;
    broken[1].audio = nullptr;
    const auto failed = clipeffectsrender::run(broken, folder.path.string());
    CHECK(!failed.error.empty() && failed.clips.empty() && folder.files() == 0);
    auto endless = jobs;
    endless[1].clip.length = clipeffectsrender::maxFrames() + 1;
    CHECK(clipeffectsrender::run(endless, folder.path.string()).error.find("too long") != std::string::npos);
    CHECK(folder.files() == 0);

    const auto result = clipeffectsrender::run(jobs, folder.path.string());
    CHECK(song.tracks.applyClipTool({second}, TrackList::ClipTool::Reverse).changed);
    CHECK(!song.tracks.finishClipEffects(result) && song.now().fx.hasEffects() && song.now().poolId == "take.wav");
    CHECK(folder.files() == 0);   // the unused files are gone
    CHECK(clipeffectsrender::finished(result, false).find("edited or deleted") != std::string::npos);
    CHECK(clipeffectsrender::finished(result, true) == "Clip effects applied to 2 clips.");
    CHECK(clipeffectsrender::finished(cancelled, false).starts_with("Cancelled"));
    CHECK(clipeffectsrender::finished(failed, false).find("is missing") != std::string::npos);
}
