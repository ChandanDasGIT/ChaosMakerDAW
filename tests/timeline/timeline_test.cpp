#include "testkit.h"
#include <cmath>
#include "timeline/timeline.h"

TEST(timeline, snap_modes_respect_meter_direction_and_free_nudge_duration)
{
    TrackList tracks; const int track = tracks.addAudioTrack(); tracks.addClipAtBeat(track, 2, 4);
    Timeline editor; editor.setTracks(&tracks); editor.setMeter(3, 8); editor.selectAll();
    editor.setSnapMode(0); CHECK(editor.snapStep() == 1.5);
    CHECK(editor.snap(1.4, "floor") == 0); CHECK(editor.snap(1.4, "ceil") == 1.5);
    editor.setSnapMode(1); CHECK(editor.snapStep() == 0.5);
    editor.setSnapMode(5); CHECK(editor.snapStep() == 0.03125);
    editor.setSnapMode(6); CHECK(editor.snapStep() == 0);
    CHECK(editor.snap(1.234) == 1.234); CHECK(editor.snap(-1) == 0);
    editor.setBpm(97.5);
    CHECK_NEAR(editor.nudge(1)->delta * 60 / 97.5, 0.001, 1e-12);
    CHECK(editor.isBarLine(3)); CHECK(!editor.isBarLine(2)); CHECK(editor.barLabel(99) == "100");
}

TEST(timeline, magnet_switches_the_grid_off_and_back_on_at_beats)
{
    Timeline editor;
    CHECK(editor.snapOn() && editor.snapMode() == 1);                 // Beats by default
    editor.toggleSnap(); CHECK(!editor.snapOn() && editor.snapMode() == 6 && editor.snapStep() == 0);
    editor.toggleSnap(); CHECK(editor.snapOn() && editor.snapMode() == 1);
    editor.setSnapMode(4); CHECK(editor.snapOn());                     // any grid counts as on
    editor.toggleSnap(); CHECK(editor.snapMode() == 6);
    editor.toggleSnap(); CHECK(editor.snapMode() == 1);                // back on: always Beats
    editor.setSnapMode(6); CHECK(!editor.snapOn());                    // the settings' Off turns it off
}

TEST(timeline, group_preview_constrains_all_lanes_and_changes_no_document_until_commit)
{
    TrackList tracks; const int a = tracks.addAudioTrack(), b = tracks.addAudioTrack(); tracks.addAudioTrack();
    const int x = tracks.addClipAtBeat(a, 1, 4), y = tracks.addClipAtBeat(b, 2, 2);
    Timeline editor; editor.setTracks(&tracks); editor.selectAll(); editor.beginEdit("move");
    editor.updateEdit(-50); editor.updateLane(50);
    CHECK(editor.editDelta() == -1); CHECK(editor.editLaneDelta() == 1);
    CHECK(tracks.findClip(a, x)->start == 24000);
    const auto previews = editor.previews();
    CHECK(previews[0].start == 0 && previews[0].lane == 1);
    CHECK(previews[1].start == 1 && previews[1].lane == 2);
    const auto request = editor.commitEdit(); CHECK(request.has_value());
    CHECK(tracks.editClips(request->ids, request->operation, request->delta, request->lanes));
    editor.sync(); CHECK(editor.selectedTrackId() == b);
    CHECK(tracks.undo()); editor.sync(); CHECK(tracks.findClip(a, x)); CHECK(tracks.findClip(b, y));
    editor.beginEdit("resize"); editor.updateEdit(-100);
    CHECK_NEAR(editor.editDelta(), 1e-6 - 2, 1e-12);
    editor.cancelEdit();
    CHECK(tracks.removeAudioClip(a, x)); editor.sync();
    CHECK(editor.selectedIds().size() == 1 && editor.selectedIds()[0] == y);
}

// restMap U9: in pixels, each lane trims its clips by its own track's height, so a box that only
// reaches the top of a tall track's clip still picks it.
TEST(timeline, pixel_selection_insets_follow_each_tracks_own_height)
{
    TrackList tracks; const int a = tracks.addAudioTrack(), b = tracks.addAudioTrack();
    tracks.setRowHeight(b, 400);
    tracks.addClipAtBeat(a, 0, 4); const int y = tracks.addClipAtBeat(b, 0, 4);
    Timeline editor; editor.setTracks(&tracks);
    // From row 0's bottom 6 px into row 1 (0.015 of 400 px); the clip starts 2 px down, so
    // the box reaches it.
    editor.beginSelection(0, 0.99, true); editor.updateSelection(4, 1.015, true);
    editor.finishSelectionPixels(2, 3, 1);
    CHECK(editor.selectedIds() == std::vector<int>({y}));
    // With 64 px row fractions (the clip 2 / 64 = 0.031 down) the same box missed it.
    editor.beginSelection(0, 0.99, true); editor.updateSelection(4, 1.015, true);
    editor.finishSelection(2.0 / 64, 3.0 / 64, 1.0 / 64);
    CHECK(editor.selectedIds().empty());
}

TEST(timeline, overlap_selection_repeat_acknowledgement_and_busy_rules_are_backend_owned)
{
    TrackList tracks; const int a = tracks.addAudioTrack(), b = tracks.addVocalTrack();
    const int x = tracks.addClipAtBeat(a, 1, 2), y = tracks.addClipAtBeat(b, 2, 2);
    Timeline editor; editor.setTracks(&tracks);
    CHECK(!editor.createClip(1, 0)); CHECK(editor.createClip(8, 0));
    CHECK(!editor.createClip(8, 5));
    editor.beginSelection(0, 0, true); editor.updateSelection(4, 2, true);
    editor.finishSelection(8.0 / 106, 10.0 / 106, 1.0 / 106);
    CHECK(editor.selectedIds() == std::vector<int>({x, y}));
    editor.setSnapToGrid(true);   // the range lands on the grid
    editor.beginSelection(1.2, 0, false); editor.updateSelection(3.2, 0, true);
    const auto range = editor.finishSelection(0, 0, 0);
    CHECK(range && range->start == 1 && range->end == 3);
    editor.acceptRepeatRange(false); CHECK(editor.savedRangeEnd() == 0);
    editor.beginSelection(1.2, 0, false); editor.updateSelection(3.2, 0, true);
    editor.finishSelection(0, 0, 0); editor.acceptRepeatRange(true);
    CHECK(editor.savedRangeStart() == 1 && editor.savedRangeEnd() == 3);
    editor.selectAll(); editor.setBusy(true);
    CHECK(!editor.nudge(1)); CHECK(!editor.createClip(8, 0));
    editor.beginEdit("move"); CHECK(editor.editOperation().empty());
    editor.setBusy(false); editor.beginEdit("move"); editor.setProjectLoading(true);
    CHECK(!editor.commitEdit());
    editor.setTracks(nullptr); CHECK(editor.selectedIds().empty()); CHECK(!editor.keyboardAllowed());
}

TEST(timeline, one_sample_low_tempo_clip_does_not_produce_an_inverted_trim_range)
{
    TrackList tracks; const int id = tracks.addAudioTrack();
    tracks.setTempo(0.01, 4, 4);
    tracks.addAudioClip(id, "one-sample", 0, 1);
    Timeline editor; editor.setTracks(&tracks); editor.selectAll(); editor.beginEdit("trimStart");
    editor.updateEdit(1);
    CHECK(editor.editDelta() == 0);
    const auto preview = editor.previews();
    CHECK(preview[0].start == 0 && preview[0].length > 0);
}

TEST(timeline, the_playhead_and_the_time_selection_snap_together_to_the_nearest_line)
{
    TrackList tracks; tracks.addAudioTrack();
    Timeline editor; editor.setTracks(&tracks);
    CHECK(editor.snapToGrid());                                  // on by default
    editor.setSnapToGrid(false);
    CHECK(editor.playheadBeat(2.37) == 2.37);
    CHECK(editor.playheadBeat(-3) == 0.0);
    CHECK(editor.playheadBeat(std::nan("")) == 0.0);
    editor.beginSelection(3.2, 0, false); editor.updateSelection(1.2, 0, true);   // dragged right to left
    const auto free = editor.finishSelection(0, 0, 0);
    CHECK(free && free->start == 1.2 && free->end == 3.2);

    editor.setSnapToGrid(true);
    CHECK(editor.playheadBeat(2.37) == 2.0);                    // the beat grid (snap mode 1)
    CHECK(editor.playheadBeat(2.62) == 3.0);
    editor.beginSelection(1.2, 0, false); editor.updateSelection(3.6, 0, true);
    const auto snapped = editor.finishSelection(0, 0, 0);       // each edge to its nearest line
    CHECK(snapped && snapped->start == 1 && snapped->end == 4);
    editor.beginSelection(3.6, 0, false); editor.updateSelection(1.2, 0, true);   // right to left
    const auto back = editor.finishSelection(0, 0, 0);
    CHECK(back && back->start == 1 && back->end == 4);
    editor.beginSelection(2.1, 0, false); editor.updateSelection(2.4, 0, true);   // both on beat 2
    const auto none = editor.finishSelection(0, 0, 0);
    CHECK(none && none->start == 0 && none->end == 0);          // nothing selected, like a click
    editor.setSnapMode(6);                                       // the magnet off: all exact
    CHECK(editor.playheadBeat(2.37) == 2.37);
    editor.beginSelection(1.2, 0, false); editor.updateSelection(3.6, 0, true);
    const auto exact = editor.finishSelection(0, 0, 0);
    CHECK(exact && exact->start == 1.2 && exact->end == 3.6);
    editor.setSnapMode(1);
    // Clips keep snapping with the setting off.
    editor.setSnapToGrid(false);
    CHECK(editor.snap(2.37) == 2.0);
}

TEST(timeline, the_grid_follows_meter_changes_after_their_bar)
{
    TrackList tracks; tracks.addAudioTrack();
    CHECK(tracks.setTempoChange(2, 120.0, 3, 4));                 // bars 0-1: 4 beats, then 3
    CHECK(!tracks.setTempoChange(0, 120.0, 3, 4) && !tracks.setTempoChange(3, 120.0, 3, 5));
    Timeline editor; editor.setTracks(&tracks); editor.setMeter(4, 4);
    editor.setSnapMode(0);                                         // bars
    CHECK(editor.snap(9.2) == 8.0 && editor.snap(9.6) == 11.0 && editor.snap(12.4, "floor") == 11.0);
    CHECK(editor.snapStepAt(1.0) == 4.0 && editor.snapStepAt(9.0) == 3.0);
    CHECK(editor.isBarLine(8.0) && editor.isBarLine(11.0) && editor.isBarLine(14.0) && !editor.isBarLine(12.0));
    editor.setSnapMode(1);                                         // beats
    CHECK(editor.snap(8.4) == 8.0 && editor.snap(8.6) == 9.0);
    CHECK(tracks.removeTempoChange(2) && !tracks.removeTempoChange(2));
    CHECK(editor.isBarLine(12.0) && !editor.isBarLine(11.0));
}

TEST(timeline, a_saved_change_moves_replaces_or_says_why_not_and_clips_take_the_meter_where_they_start)
{
    TrackList tracks; const int track = tracks.addAudioTrack();
    CHECK(tracks.saveTempoChange(-1, {2, 90.0, 3, 4}).empty());
    CHECK(tracks.saveTempoChange(2, {4, 100.0, 7, 8}).empty());               // moved to bar 4
    CHECK(tracks.project().tempo().changes().size() == 1 && tracks.project().tempo().changes()[0].bar == 4);
    CHECK(tracks.saveTempoChange(-1, {4, 70.0, 4, 4}).empty());               // replaces the one there
    CHECK(tracks.project().tempo().changes().size() == 1 && tracks.project().tempo().changes()[0].bpm == 70.0);
    CHECK(tracks.saveTempoChange(4, {0, 70.0, 4, 4}) == "A change starts on bar 2 or later.");
    CHECK(tracks.project().tempo().changes()[0].bar == 4);                    // nothing changed
    CHECK(tracks.saveTempoChange(-1, {5, 70.0, 3, 4}).empty());
    const int early = tracks.addClipAtBeat(track, 1, 2), late = tracks.addClipAtBeat(track, 21, 2);   // bar 5 is beat 20
    CHECK(tracks.meterAtClip(track, early).numerator == 4 && tracks.meterAtClip(track, late).numerator == 3);
}

TEST(timeline, the_scroll_area_ends_one_bar_past_the_last_clips_bar_in_either_grid)
{
    TrackList tracks; const int track = tracks.addAudioTrack(); tracks.addClipAtBeat(track, 2, 4);   // ends at beat 6
    Timeline editor; editor.setTracks(&tracks); editor.setMeter(4, 4);
    CHECK(editor.scrollEndBeat() == 12.0 && editor.beatAtBar(2) == 8.0);       // bar 1 ends at 8, one more
    CHECK(tracks.setTempoChange(1, 120.0, 3, 4));
    CHECK(editor.beatAtBar(2) == 7.0 && editor.scrollEndBeat() == 10.0);      // 4 + 3, then 3 more
}

TEST(timeline, following_brings_the_view_to_the_playing_line_on_either_side)
{
    // view 1000 wide, content 10000: scroll, playhead -> scroll
    CHECK(Timeline::followScroll(0, 1000, 10000, 500, true) == 0);
    CHECK_NEAR(Timeline::followScroll(0, 1000, 10000, 4820, true), 4000, 1e-9);
    CHECK(Timeline::followScroll(4000, 1000, 10000, 5, true) == 0);               // back at the start
    CHECK_NEAR(Timeline::followScroll(4000, 1000, 10000, 3000, true), 2820, 1e-9);
    CHECK(Timeline::followScroll(4000, 1000, 10000, 4000, true) == 4000);          // in view: left alone
    CHECK(Timeline::followScroll(0, 1000, 10000, 9990, true) == 9000);             // never past the end
    CHECK(Timeline::followScroll(0, 1000, 600, 900, true) == 0);
    CHECK(Timeline::followScroll(4000, 1000, 10000, 5, false) == 4000);            // stopped
}

TEST(timeline, dragging_a_clips_top_edge_sets_its_gain_in_half_db_steps)
{
    CHECK(Timeline::clipGainAfterDrag(0, 6) == 3.0 && Timeline::clipGainAfterDrag(0, -6) == -3.0);
    CHECK(Timeline::clipGainAfterDrag(-6, 0) == -6.0);
    CHECK(Timeline::clipGainAfterDrag(0, 500) == 24.0 && Timeline::clipGainAfterDrag(0, -500) == -24.0);
    CHECK(Timeline::clipGainAfterDrag(std::nan(""), 3) == 0.0);
    CHECK(Timeline::clipGainText(0) == "Clip gain 0.0 dB; double-click for 0 dB");
    CHECK(Timeline::clipGainText(3.5) == "Clip gain +3.5 dB; double-click for 0 dB");
    CHECK(Timeline::clipGainText(-12) == "Clip gain -12.0 dB; double-click for 0 dB");
}
