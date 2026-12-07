#include "testkit.h"
#include "common/engine/audioengine.h"
#include "common/engine/snapshotbuilder.h"
#include "common/persistence/projectdocument.h"
#include "common/persistence/sessionstate.h"
#include "common/session/tracklist.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

// The tracks' ids in list order, and each one's folder and depth.
std::vector<int> order(const TrackList& list)
{
    std::vector<int> ids;
    for (const auto& t : list.project().tracks()) ids.push_back(t->id);
    return ids;
}
int parentOf(const TrackList& list, int id)
{
    return list.project().nesting()[std::size_t(list.indexOfTrack(id))].parentId;
}
int depthOf(const TrackList& list, int id)
{
    return list.project().nesting()[std::size_t(list.indexOfTrack(id))].depth;
}

// Adds a constant to every sample: a track that always sounds.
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

// Halves what it is given: a folder's effect.
class Half : public Processor {
public:
    std::string typeId() const override { return "half"; }
    void prepare(double, int) override {}
    void reset() noexcept override {}
    void process(ProcessContext& c) noexcept override
    {
        for (int ch = 0; ch < c.audio.channelCount; ++ch)
            for (int i = 0; i < c.audio.frames; ++i) c.audio.channel(ch)[i] *= 0.5f;
    }
};

} // namespace

TEST(trackfolders, a_folder_is_a_track_choice_and_holds_no_clips_and_records_nothing)
{
    const auto choices = TrackList::trackChoices();
    CHECK(std::any_of(choices.begin(), choices.end(), [](const auto& c) { return c.id == "Folder"; }));
    TrackList list;
    CHECK(list.canAddChoice("Folder"));
    const int folder = list.addTrackChoice("Folder");
    const auto* track = list.project().findTrack(folder);
    CHECK(track && track->isFolder() && track->type == "Folder" && track->name == "Folder 1");
    CHECK(!track->hasLiveInput() && !track->canMonitor());
    CHECK(!list.holdsClips(folder));
    CHECK(list.addClipAtBeat(folder, 0.0, 4.0) < 0);
    CHECK(!list.setRecordArmed(folder, true));
    CHECK(!list.setMonitorEnabled(folder, true));
    const int audio = list.addAudioTrack();
    CHECK(list.holdsClips(audio));
    const int clip = list.addClipAtBeat(audio, 0.0, 4.0);
    CHECK(clip >= 0);
    CHECK(!list.editClips({clip}, "move", 0, -1));                    // not dragged onto the folder
    CHECK(list.findClip(audio, clip));
}

TEST(trackfolders, tracks_move_into_and_out_of_folders_and_a_folder_moves_with_its_tracks)
{
    TrackList list;
    const int a = list.addAudioTrack();
    const int folder = list.addFolderTrack();
    const int b = list.addAudioTrack();
    const int c = list.addAudioTrack();
    CHECK(parentOf(list, b) == 0);

    // Into the folder: each goes in last.
    const auto targets = list.folderTargets(b);
    CHECK(targets.size() == 1 && targets[0].id == folder && targets[0].name == "Folder 1");
    CHECK(list.moveIntoFolder(b, folder));
    CHECK(list.moveIntoFolder(a, folder));
    CHECK((order(list) == std::vector<int>{folder, b, a, c}));
    CHECK(parentOf(list, a) == folder && parentOf(list, b) == folder && depthOf(list, a) == 1);
    CHECK(parentOf(list, c) == 0);
    CHECK(list.folderTargets(a).empty());                                // already in the only folder
    CHECK(list.folderTargets(folder).empty());                           // not into itself
    CHECK(list.project().nesting()[0].hasChildren && list.project().nesting()[0].blockEnd == 3);

    // A folder moves with its tracks.
    CHECK(list.moveTrack(folder, 3));                                    // down past c
    CHECK((order(list) == std::vector<int>{c, folder, b, a}));
    CHECK(parentOf(list, b) == folder && parentOf(list, a) == folder);
    CHECK(list.moveTrack(folder, 0));
    CHECK((order(list) == std::vector<int>{folder, b, a, c}));
    CHECK(!list.moveTrack(folder, 1) || order(list) == (std::vector<int>{folder, b, a, c}));   // not into itself

    // Plain moves: up beside the track at the row, down after it (into an open folder first).
    CHECK(list.moveTrack(c, 1));                                         // above b: in the folder
    CHECK((order(list) == std::vector<int>{folder, c, b, a}) && parentOf(list, c) == folder);
    CHECK(list.moveOutOfFolder(c));                                      // after the folder's tracks
    CHECK((order(list) == std::vector<int>{folder, b, a, c}) && parentOf(list, c) == 0);
    CHECK(!list.canMoveOutOfFolder(c) && !list.moveOutOfFolder(c));
    CHECK(list.moveTrack(c, 0));                                         // to the top
    CHECK(list.moveTrack(c, 1));                                         // down onto the open folder: its first track
    CHECK((order(list) == std::vector<int>{folder, c, b, a}) && parentOf(list, c) == folder);
    CHECK(list.moveOutOfFolder(c));

    // A closed folder: moving down onto it goes after all its tracks; they are hidden.
    CHECK(list.setFolderCollapsed(folder, true).changed);
    CHECK(list.project().nesting()[1].hidden && !list.project().nesting()[0].hidden);
    CHECK(list.moveTrack(c, 0));
    CHECK(list.moveTrack(c, 1));
    CHECK((order(list) == std::vector<int>{folder, b, a, c}) && parentOf(list, c) == 0);
    CHECK(!list.setFolderCollapsed(a, true));                            // only a folder

    // Folders inside folders.
    const int inner = list.addFolderTrack();
    CHECK(list.moveIntoFolder(inner, folder));
    CHECK(list.moveIntoFolder(c, inner));
    CHECK(depthOf(list, c) == 2 && parentOf(list, c) == inner);
    CHECK(std::none_of(list.folderTargets(folder).begin(), list.folderTargets(folder).end(),
                       [&](const auto& t) { return t.id == inner; }));   // not into its own folder
}

TEST(trackfolders, deleting_a_folder_keeps_its_tracks_and_undo_puts_them_back_in_it)
{
    TrackList list;
    const int outer = list.addFolderTrack();
    const int inner = list.addFolderTrack();
    const int a = list.addAudioTrack();
    const int b = list.addAudioTrack();
    CHECK(list.moveIntoFolder(inner, outer));
    CHECK(list.moveIntoFolder(a, inner));
    CHECK(list.moveIntoFolder(b, inner));
    CHECK(list.removeTrack(inner));
    CHECK(parentOf(list, a) == outer && parentOf(list, b) == outer);   // one level up
    CHECK(list.undo());
    CHECK(parentOf(list, a) == inner && parentOf(list, b) == inner && parentOf(list, inner) == outer);
    CHECK(list.redo());
    CHECK(parentOf(list, a) == outer && list.indexOfTrack(inner) < 0);
    CHECK(list.removeTrack(outer));
    CHECK(parentOf(list, a) == 0 && parentOf(list, b) == 0);
}

TEST(trackfolders, folders_are_saved_in_the_project_and_the_session)
{
    TrackList list;
    list.project().tempo().set(120.0, 4, 4, 48000.0);
    const int folder = list.addFolderTrack();
    const int a = list.addAudioTrack();
    const int b = list.addAudioTrack();
    CHECK(list.moveIntoFolder(a, folder));
    list.setFolderCollapsed(folder, true);

    const auto check = [](const Project& p) {
        CHECK(p.tracks().size() == 3);
        if (p.tracks().size() != 3) return;
        CHECK(p.tracks()[0]->isFolder() && p.tracks()[0]->collapsed && p.tracks()[0]->name == "Folder 1");
        const auto nest = p.nesting();
        CHECK(nest[1].parentId == p.tracks()[0]->id && nest[2].parentId == 0);
        CHECK(!p.tracks()[1]->isFolder() && !p.tracks()[2]->collapsed);
    };
    persistence::ProjectFileContent loaded;
    std::string error;
    const auto text = persistence::ProjectDocument::serialize(list.project(), {}, {"", "", ""});
    CHECK(persistence::ProjectDocument::deserialize(text, loaded, error, 48000.0));
    check(loaded.project);
    const auto session = persistence::restoreSessionState(persistence::sessionState(list.project(), {}), 48000.0);
    CHECK(session.ok);
    check(session.project);

    // A parent that is not a folder above the track is refused.
    auto bad = nlohmann::json::parse(text);
    bad["project"]["tracks"][1]["parent"] = 2;
    CHECK(!persistence::ProjectDocument::deserialize(bad.dump(), loaded, error, 48000.0) && error == "Invalid track folder.");
    (void)b;
}

TEST(trackfolders, the_snapshot_puts_tracks_before_their_folder_and_solo_passes_through_folders)
{
    Project project;
    project.tempo().set(120.0, 4, 4, 48000.0);
    auto& folder = project.addTrack(TrackKind::Folder, "Folder", "Folder");
    auto& a = project.addTrack(TrackKind::Audio, "A", "Audio");
    auto& b = project.addTrack(TrackKind::Audio, "B", "Audio");
    auto& c = project.addTrack(TrackKind::Audio, "C", "Audio");
    a.folderId = folder.id;
    b.folderId = folder.id;
    std::unordered_map<int, SnapshotBuilder::TrackEffects> effects;
    for (const auto& t : project.tracks()) effects[t->id].meters = std::make_shared<TrackMeters>();
    auto snapshot = SnapshotBuilder::buildPlaybackSnapshot(project, nullptr, effects, false);
    CHECK(snapshot->buses.size() == 1);
    std::vector<int> ids;
    for (const auto& t : snapshot->tracks) ids.push_back(t.trackId);
    CHECK((ids == std::vector<int>{a.id, b.id, folder.id, c.id}));
    CHECK(snapshot->tracks[0].busOut == 0 && snapshot->tracks[1].busOut == 0);
    CHECK(snapshot->tracks[2].busIn == 0 && snapshot->tracks[2].busOut == -1 && snapshot->tracks[3].busOut == -1);

    a.solo = true;                                                       // the folder lets it through
    snapshot = SnapshotBuilder::buildPlaybackSnapshot(project, nullptr, effects, false);
    CHECK(snapshot->tracks[0].soloed && !snapshot->tracks[1].soloed && snapshot->tracks[2].soloed && !snapshot->tracks[3].soloed);
    a.solo = false;
    folder.solo = true;                                                  // a soloed folder plays all its tracks
    snapshot = SnapshotBuilder::buildPlaybackSnapshot(project, nullptr, effects, false);
    CHECK(snapshot->tracks[0].soloed && snapshot->tracks[1].soloed && snapshot->tracks[2].soloed && !snapshot->tracks[3].soloed);
}

TEST(trackfolders, a_folders_tracks_play_through_its_effects_and_fader)
{
    for (const bool multi : {false, true}) {
        AudioEngine engine{nullptr};
        engine.deviceChanged(48000.0, 128);
        auto one = std::make_shared<Constant>(0.1f), two = std::make_shared<Constant>(0.2f), other = std::make_shared<Constant>(0.05f);
        auto half = std::make_shared<Half>();
        auto snapshot = std::make_unique<EngineSnapshot>();
        snapshot->multiMonitor = multi;
        snapshot->tempo.set(120.0, 4, 4, 48000.0);
        snapshot->buses.push_back(std::make_unique<BusAudio>());
        TrackRender a, b, folder, c;
        a.trackId = 1; a.chain = {one.get()}; a.busOut = 0;
        b.trackId = 2; b.chain = {two.get()}; b.busOut = 0;
        folder.trackId = 3; folder.chain = {half.get()}; folder.busIn = 0; folder.gain = 0.5f;
        c.trackId = 4; c.chain = {other.get()};
        snapshot->tracks = {a, b, folder, c};
        engine.publishPlayback(std::move(snapshot));
        float left[128]{}, right[128]{};
        float* out[]{left, right};
        engine.renderBlock({{nullptr, 0, 0}, {out, 2, 128}, nullptr, 128});
        // (0.1 + 0.2) halved by the folder's effect, halved again by its fader, plus 0.05.
        CHECK_NEAR(left[64], 0.3f * 0.5f * 0.5f + 0.05f, 1e-5);
        CHECK_NEAR(right[64], 0.3f * 0.5f * 0.5f + 0.05f, 1e-5);
    }
}
