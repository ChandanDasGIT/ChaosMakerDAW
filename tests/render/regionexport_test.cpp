#include "testkit.h"
#include "exportDialog/exportdialog.h"
#include "common/audiofile/wavreader.h"
#include "common/core/audiodata.h"
#include "common/engine/snapshotbuilder.h"
#include "common/session/project.h"

#include <filesystem>
#include <unistd.h>
#include <memory>

namespace {

// One audio track with a clip of a steady level over the first 8 beats (4 s at 120).
std::shared_ptr<const AudioData> song(Project& project)
{
    project.tempo().set(120.0, 4, 4, 48000.0);
    auto& track = project.addTrack(TrackKind::Audio, "Track 1");
    AudioClip clip;
    clip.length = 4 * 48000;
    clip.poolId = "a";
    project.addAudioClip(track.id, clip);
    auto data = std::make_shared<AudioData>();
    data->sampleRate = 48000;
    data->frames = 4 * 48000;
    data->channels = {std::vector<float>(std::size_t(data->frames), 0.25f), std::vector<float>(std::size_t(data->frames), 0.25f)};
    return data;
}

std::vector<int> ids(const Project& project)
{
    std::vector<int> out;
    for (const auto& r : project.markers().regions) out.push_back(r.id);
    return out;
}

} // namespace

TEST(regionexport, the_range_choices_follow_what_the_project_has)
{
    using exportdialog::Range;
    CHECK((exportdialog::rangeNames(false, false) == std::vector<std::string>{"Whole song"}));
    CHECK((exportdialog::rangeNames(true, true) == std::vector<std::string>{"Whole song", "Time selection", "Regions"}));
    CHECK((exportdialog::rangeNames(false, true) == std::vector<std::string>{"Whole song", "Regions"}));
    CHECK(exportdialog::rangeAt(1, false, true) == Range::Regions && exportdialog::rangeAt(1, true, true) == Range::Selection);
    CHECK(exportdialog::rangeAt(2, true, true) == Range::Regions && exportdialog::rangeAt(5, true, true) == Range::Song);
    CHECK(exportdialog::defaultRange(true) == 1 && exportdialog::defaultRange(false) == 0);
    CHECK(exportdialog::queueText(1, 5) == "Region 2 of 5" && exportdialog::queueText(0, 1).empty());
    CHECK(exportdialog::queueProgress(1, 4, 0.5) == 0.375 && exportdialog::queueProgress(3, 4, 1.0) == 1.0);
    CHECK(exportdialog::cannotStartMessage(Range::Regions, false) == "Tick at least one region to export.");
    CHECK(exportdialog::cannotStartMessage(Range::Song, true) == exportdialog::cannotStartMessage(true));
}

TEST(regionexport, each_ticked_region_becomes_a_file_named_after_it)
{
    Project project;
    song(project);
    auto list = project.markers();
    const auto intro = markers::addRegion(list, 0, 2);
    const auto verse = markers::addRegion(list, 2, 6);
    const auto again = markers::addRegion(list, 6, 8);
    const auto skipped = markers::addRegion(list, 1, 3);
    markers::rename(list, *intro, "Intro");
    markers::rename(list, *verse, "Verse/A");
    markers::rename(list, *again, "Intro");
    project.setMarkers(list);
    const auto jobs = exportdialog::jobs(project, exportdialog::Range::Regions, 0, 0, {*intro, *verse, *again, 999},
                                         "/music/song.wav", 0.0, 120.0);
    CHECK(jobs.size() == 3);
    if (jobs.size() != 3) return;
    CHECK(jobs[0].path == "/music/song - Intro.wav");
    CHECK(jobs[1].path == "/music/song - Verse-A.wav");
    CHECK(jobs[2].path == "/music/song - Intro (2).wav");
    CHECK(jobs[0].render.start == 0 && jobs[0].render.length == 48000);
    CHECK(jobs[1].render.start == 48000 && jobs[1].render.length == 2 * 48000);
    const auto bare = exportdialog::jobs(project, exportdialog::Range::Regions, 0, 0, {*skipped}, "/music/take", 0.0, 120.0);
    CHECK(bare.size() == 1 && bare[0].path == "/music/take - Region 4");
    CHECK(exportdialog::jobs(project, exportdialog::Range::Regions, 0, 0, {}, "/music/song.wav", 0.0, 120.0).empty());
    const auto whole = exportdialog::jobs(project, exportdialog::Range::Song, 3, 5, {*intro}, "/music/song.wav", 1.0, 120.0);
    CHECK(whole.size() == 1 && whole[0].path == "/music/song.wav" && whole[0].render.start == 0 && whole[0].render.length == 4 * 48000);
    const auto part = exportdialog::jobs(project, exportdialog::Range::Selection, 3, 5, {}, "/music/song.wav", 0.0, 120.0);
    CHECK(part.size() == 1 && part[0].render.start == 72000 && part[0].render.length == 48000);
}

TEST(regionexport, the_queue_writes_every_file)
{
    Project project;
    const auto audio = song(project);
    auto list = project.markers();
    markers::addRegion(list, 0, 2);
    markers::addRegion(list, 4, 8);
    project.setMarkers(list);
    const auto folder = std::filesystem::temp_directory_path() / ("chaosmaker-regionexport-" + std::to_string(::getpid()));
    std::filesystem::create_directories(folder);
    const auto jobs = exportdialog::jobs(project, exportdialog::Range::Regions, 0, 0, ids(project), (folder / "mix.wav").string(), 0.0, 120.0);
    CHECK(jobs.size() == 2);
    std::vector<std::unique_ptr<EngineSnapshot>> snapshots;
    for (std::size_t i = 0; i < jobs.size(); ++i)
        snapshots.push_back(SnapshotBuilder::buildPlaybackSnapshot(
            project, [audio](const std::string& id) { return id == "a" ? audio : nullptr; }, nullptr, true));
    exportdialog::FileOptions file;
    file.format = "wav32f";
    std::vector<int> started;
    double last = 0.0;
    const auto result = exportdialog::exportQueue(std::move(snapshots), jobs, file, [&](int i) { started.push_back(i); },
                                                  [&](double p) { last = p; }, [] { return false; });
    CHECK(result.ok && result.message == "Exported 2 regions.");
    CHECK((started == std::vector<int>{0, 1}) && last > 0.5);              // into the second file
    const auto first = audiofile::readWav((folder / "mix - Region 1.wav").string());
    const auto second = audiofile::readWav((folder / "mix - Region 2.wav").string());
    CHECK(first.audio && first.audio->frames == 48000);
    CHECK(second.audio && second.audio->frames == 2 * 48000);
    if (second.audio) CHECK(std::abs(second.audio->channels[0][1000]) > 0.1f);   // the clip plays there
    CHECK(!exportdialog::exportQueue({}, jobs, file, {}, [](double) {}, [] { return false; }).ok);
    std::filesystem::remove_all(folder);
}
