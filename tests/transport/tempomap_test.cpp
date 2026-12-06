#include "testkit.h"

#include "common/transport/tempomap.h"

TEST(tempomap, beats_per_bar_follows_the_time_signature)
{
    TempoMap map;
    map.set(120.0, 4, 4, 48000.0);
    CHECK_NEAR(map.beatsPerBar(), 4.0, 1e-12);
    map.set(120.0, 3, 4, 48000.0);
    CHECK_NEAR(map.beatsPerBar(), 3.0, 1e-12);
    map.set(120.0, 6, 8, 48000.0);
    CHECK_NEAR(map.beatsPerBar(), 3.0, 1e-12);
    map.set(120.0, 7, 8, 48000.0);
    CHECK_NEAR(map.beatsPerBar(), 3.5, 1e-12);
}

TEST(tempomap, one_beat_at_120_bpm_is_half_a_second)
{
    TempoMap map;
    map.set(120.0, 4, 4, 48000.0);
    CHECK(map.sampleAt(1.0) == 24000);
    CHECK_NEAR(map.beatAt(24000), 1.0, 1e-12);
}

TEST(tempomap, positions_do_not_drift_late_in_a_song)
{
    TempoMap map;
    map.set(137.3, 4, 4, 48000.0);
    const double beat = 400000.0;
    CHECK_NEAR(map.beatAt(map.sampleAt(beat)), beat, 1e-4);   // within a sample
}

TEST(tempomap, a_tempo_change_on_a_bar_starts_there_and_holds_until_the_next)
{
    TempoMap map;
    map.set(120.0, 4, 4, 48000.0);
    CHECK(map.setChanges({{3, 60.0, 4, 4}, {2, 240.0, 4, 4}}));          // given out of order
    CHECK(map.changes().size() == 2 && map.changes()[0].bar == 2);
    // Bars 0-1 at 120 (8 beats, 4 s), bar 2 at 240 (4 beats, 1 s), then 60.
    CHECK(map.sampleAt(8.0) == 4 * 48000);
    CHECK(map.sampleAt(12.0) == 5 * 48000);
    CHECK(map.sampleAt(13.0) == 6 * 48000);
    CHECK_NEAR(map.beatAt(4 * 48000 + 24000), 8.0 + 2.0, 1e-9);
    CHECK_NEAR(map.beatAt(7 * 48000), 14.0, 1e-9);
    CHECK(map.bpmAt(7.99) == 120.0 && map.bpmAt(8.0) == 240.0 && map.bpmAt(100.0) == 60.0);
    CHECK(map.bpm() == 120.0);                                            // the base stays
    for (double b : {0.0, 3.3, 8.0, 9.75, 12.0, 40.5}) CHECK_NEAR(map.beatAt(map.sampleAt(b)), b, 1e-4);
}

TEST(tempomap, a_meter_change_moves_the_bar_lines_after_it)
{
    TempoMap map;
    map.set(120.0, 4, 4, 48000.0);
    map.setChanges({{2, 120.0, 3, 4}, {4, 120.0, 7, 8}});
    // Bars 0-1 are 4 beats, 2-3 are 3 beats, then 3.5 beats.
    CHECK_NEAR(map.beatAtBar(2), 8.0, 1e-12);
    CHECK_NEAR(map.beatAtBar(3), 11.0, 1e-12);
    CHECK_NEAR(map.beatAtBar(4), 14.0, 1e-12);
    CHECK_NEAR(map.beatAtBar(5), 17.5, 1e-12);
    CHECK_NEAR(map.barAt(12.5), 3.5, 1e-12);
    CHECK_NEAR(map.nextBarLine(12.5), 14.0, 1e-12);
    CHECK_NEAR(map.nextBarLine(14.0), 14.0, 1e-12);
    CHECK(map.beatsPerBarAt(10.0) == 3.0 && map.beatUnitAt(15.0) == 0.5 && map.beatsPerBarAt(1.0) == 4.0);
    CHECK(map.sampleAt(14.0) == 7 * 48000);                               // the tempo is unchanged
    // A new base meter moves every change after it.
    map.set(120.0, 3, 4, 48000.0);
    CHECK_NEAR(map.beatAtBar(2), 6.0, 1e-12);
}

TEST(tempomap, bad_changes_are_left_out_and_none_is_the_old_single_tempo)
{
    TempoMap map;
    map.set(100.0, 4, 4, 44100.0);
    CHECK(!map.setChanges({{0, 90.0, 4, 4}, {2, -5.0, 4, 4}, {3, 90.0, 0, 4}, {4, 90.0, 4, 5}, {5, 90.0, 4, 4}, {5, 80.0, 4, 4}}));
    CHECK(map.changes().size() == 1 && map.changes()[0].bar == 5 && map.changes()[0].bpm == 90.0);
    CHECK(map.setChanges({}) && !map.hasChanges());
    CHECK(map.sampleAt(3.0) == std::llround(3.0 * 60.0 * 44100.0 / 100.0));
    CHECK_NEAR(map.barAt(6.0), 1.5, 1e-12);
    CHECK(map.sampleAt(-1.0) < 0);                                        // before the start: the base
}

TEST(tempomap, the_map_says_what_a_change_may_be_and_where_one_would_start)
{
    CHECK(TempoMap::problemWith({1, 90.0, 3, 4}).empty());
    CHECK(TempoMap::problemWith({0, 90.0, 3, 4}) == "A change starts on bar 2 or later.");
    CHECK(!TempoMap::problemWith({2, 0.5, 4, 4}).empty() && !TempoMap::problemWith({2, 2001.0, 4, 4}).empty());
    CHECK(!TempoMap::problemWith({2, 90.0, 4, 5}).empty() && !TempoMap::problemWith({2, 90.0, 65, 4}).empty());
    TempoMap map;
    map.set(120.0, 4, 4, 48000.0);
    map.setChanges({{2, 60.0, 3, 4}});
    CHECK(map.changeBarAt(0.0) == 1 && map.changeBarAt(5.0) == 1 && map.changeBarAt(12.0) == 3);   // bar 3 is beats 11-14
    CHECK(map.hasChangeOn(2) && !map.hasChangeOn(3));
    CHECK(map.changeOn(2).bpm == 60.0 && map.changeOn(5).bpm == 60.0 && map.changeOn(5).numerator == 3);
    CHECK(map.changeOn(1).bpm == 120.0 && map.changeOn(1).bar == 1);
    CHECK(map.barStartAt(12.5) == 11.0 && map.barStartAt(3.0) == 0.0);
    // The transport's live base under the same changes.
    const auto live = map.withBase(60.0, 4, 4, 44100.0);
    CHECK(live.changes() == map.changes() && live.bpm() == 60.0 && live.sampleRate() == 44100.0);
    CHECK(live.sampleAt(8.0) == 8 * 44100);
}
