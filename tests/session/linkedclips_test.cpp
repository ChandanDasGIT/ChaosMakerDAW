#include "testkit.h"
#include "common/persistence/projectdocument.h"
#include "common/session/tracklist.h"

#include <vector>

namespace {

std::vector<int> pitches(const TrackList& list, int track, int clip)
{
    std::vector<int> out;
    for (const auto& n : list.clipNotes(track, clip)) out.push_back(n.note);
    return out;
}

TrackList::ClipInfo info(const TrackList& list, int clip)
{
    for (const auto& c : list.clips()) if (c.clipId == clip) return c;
    return {};
}

MidiNote note(int pitch, double start)
{
    MidiNote n;
    n.note = pitch; n.startBeat = start; n.lengthBeats = 0.5; n.velocity = 100;
    return n;
}

} // namespace

TEST(linkedclips, a_linked_copy_follows_note_edits_both_ways_and_undo_restores_both)
{
    TrackList list;
    list.project().tempo().set(120.0, 4, 4, 48000.0);
    const int track = list.addInstrumentTrack();
    const int a = list.addPatternClipAtBeat(track, 0, 4, {note(60, 0)});
    CHECK(a > 0 && list.canDuplicateLinked(track, a) && !list.canUnlink(track, a));
    const int b = list.duplicateLinked(track, a);
    CHECK(b > 0 && b != a);
    CHECK(info(list, b).startBeat == 4.0 && info(list, b).lengthBeats == 4.0);
    CHECK(info(list, a).linked && info(list, b).linked);
    CHECK(list.setClipNotes(track, b, {note(60, 0), note(64, 1)}).changed);
    CHECK((pitches(list, track, a) == std::vector<int>{60, 64}));          // edited through the copy
    CHECK(list.setClipNotes(track, a, {note(67, 2)}).changed);
    CHECK((pitches(list, track, b) == std::vector<int>{67}));
    CHECK(list.clipNotes(track, b)[0].startBeat == 2.0);                   // clip-relative in each
    CHECK(list.undo());                                                    // one step for both
    CHECK((pitches(list, track, a) == std::vector<int>{60, 64}) && (pitches(list, track, b) == std::vector<int>{60, 64}));
    CHECK(list.undo() && list.undo());                                     // the copy goes
    CHECK(!info(list, a).linked && list.project().findTrack(track)->audioClips.size() == 1);
    CHECK(list.redo() && info(list, a).linked);
}

TEST(linkedclips, unlinking_ordinary_duplicates_and_splits)
{
    TrackList list;
    list.project().tempo().set(120.0, 4, 4, 48000.0);
    const int track = list.addInstrumentTrack();
    const int a = list.addPatternClipAtBeat(track, 0, 4, {note(60, 0), note(62, 3)});
    const int b = list.duplicateLinked(track, a);
    const int c = list.duplicateLinked(track, b);                          // a third in the same link
    CHECK(c > 0 && info(list, c).linked && info(list, c).startBeat == 8.0);
    const auto plain = list.duplicateClips({a});                           // never linked
    CHECK(plain.size() == 1 && !info(list, plain[0]).linked);
    CHECK(list.unlinkClip(track, b).changed && !info(list, b).linked && info(list, a).linked);
    CHECK(list.setClipNotes(track, a, {note(70, 0)}).changed);
    CHECK((pitches(list, track, b) == std::vector<int>{60, 62}) && (pitches(list, track, c) == std::vector<int>{70}));
    CHECK(!list.unlinkClip(track, b).accepted);
    const int right = list.splitClipAtBeat(track, c, 10.0);                // both pieces stay linked
    CHECK(right > 0 && info(list, right).linked);
    CHECK(list.setClipNotes(track, a, {note(72, 0)}).changed);
    CHECK((pitches(list, track, c) == std::vector<int>{72}));
    const int audio = list.addAudioTrack();
    const int recorded = list.addAudioClip(audio, "take.wav", 0, 48000);
    CHECK(recorded > 0 && !list.canDuplicateLinked(audio, recorded) && list.duplicateLinked(audio, recorded) < 0);
}

TEST(linkedclips, links_are_saved_in_the_project)
{
    TrackList list;
    list.project().tempo().set(120.0, 4, 4, 48000.0);
    const int track = list.addInstrumentTrack();
    const int a = list.addPatternClipAtBeat(track, 0, 4, {note(60, 0)});
    CHECK(list.duplicateLinked(track, a) > 0);
    CHECK(list.addPatternClipAtBeat(track, 12, 4, {note(50, 0)}) > 0);
    persistence::ProjectFileContent loaded;
    std::string error;
    const auto text = persistence::ProjectDocument::serialize(list.project(), {}, {""});
    CHECK(persistence::ProjectDocument::deserialize(text, loaded, error, 48000.0));
    const auto& clips = loaded.project.tracks()[0]->audioClips;
    CHECK(clips.size() == 3);
    if (clips.size() != 3) return;
    CHECK(clips[0].link != 0 && clips[0].link == clips[1].link && clips[2].link == 0);
    CHECK(loaded.project.isLinked(clips[0].id) && !loaded.project.isLinked(clips[2].id));
}
