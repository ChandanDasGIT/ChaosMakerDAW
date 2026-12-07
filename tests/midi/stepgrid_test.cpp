#include "testkit.h"
#include "pianoRoll/pianorollgrid.h"
#include "pianoRoll/stepgrid.h"
#include "common/session/project.h"

#include <vector>

namespace {

MidiNote note(int pitch, double start, int velocity = 100)
{
    MidiNote n;
    n.note = pitch; n.startBeat = start; n.lengthBeats = 0.25; n.velocity = velocity;
    return n;
}

} // namespace

TEST(stepgrid, sizes_and_step_counts)
{
    CHECK((stepgrid::sizeNames() == std::vector<std::string>{"1/8", "1/16", "1/32"}));
    CHECK(stepgrid::sizeBeats(0) == 0.5 && stepgrid::sizeBeats(1) == 0.25 && stepgrid::sizeBeats(2) == 0.125);
    CHECK(stepgrid::sizeBeats(9) == 0.25);
    CHECK(stepgrid::stepCount(4.0, 0.25) == 16);
    CHECK(stepgrid::stepCount(4.1, 0.25) == 17);                         // a part step at the end
    CHECK(stepgrid::stepCount(0.0, 0.25) == 1);
    CHECK(stepgrid::stepCount(1e9, 0.125) == stepgrid::MaxSteps);
    CHECK(stepgrid::startsBeat(4, 0.25) && !stepgrid::startsBeat(5, 0.25) && stepgrid::startsBeat(2, 0.5));
}

TEST(stepgrid, drum_tracks_get_their_kit_rows_and_others_two_octaves)
{
    Track drums; drums.type = "Drums";
    const auto kit = stepgrid::rows(drums, {});
    CHECK(!kit.empty());
    for (const auto& row : kit) CHECK(row.name == rowName(drums, row.note));
    for (std::size_t i = 1; i < kit.size(); ++i) CHECK(kit[i - 1].note > kit[i].note);   // highest first

    Track synth; synth.type = "Synth";
    const auto empty = stepgrid::rows(synth, {});
    CHECK(empty.size() == 24 && empty.front().note == 71 && empty.back().note == 48 && empty.back().name == "C3");
    CHECK((stepgrid::rows(synth, {note(62, 0)}).size() == 24));            // a note inside: the same rows
    const auto wide = stepgrid::rows(synth, {note(40, 0), note(90, 1)});
    CHECK(wide.back().note == 36 && wide.front().note == 83);              // from the C below, at most 48 rows
    const auto capped = stepgrid::rows(synth, {note(20, 0), note(120, 1)});
    CHECK(capped.size() == 48 && capped.back().note == 12);
}

TEST(stepgrid, cells_show_notes_starting_in_a_step_and_a_click_toggles_one)
{
    const std::vector<stepgrid::Row> rows{{38, "Snare"}, {36, "Kick"}};
    std::vector<MidiNote> notes{note(36, 0, 90), note(36, 1.1, 70), note(36, 1.0, 120), note(38, 0.5), note(36, -1), note(40, 0)};
    const auto on = stepgrid::cells(rows, notes, 0.25, 16);
    CHECK(on.size() == 3);
    CHECK(on[0].row == 0 && on[0].step == 2);                             // the snare
    CHECK(on[1].row == 1 && on[1].step == 0 && on[1].velocity == 90);
    CHECK(on[2].row == 1 && on[2].step == 4 && on[2].velocity == 120);     // the loudest of two

    auto next = stepgrid::toggled(notes, 36, 4, 0.25, 100);               // off: both notes in the step go
    CHECK(next.size() == notes.size() - 2);
    next = stepgrid::toggled(next, 38, 3, 0.25, 77);                      // on: one step long
    CHECK(next.back().note == 38 && next.back().startBeat == 0.75 && next.back().lengthBeats == 0.25 && next.back().velocity == 77);
    CHECK(stepgrid::toggled(next, 200, 0, 0.25, 100) == next);
    Track plain;
    const auto rowCount = int(stepgrid::rows(plain, next).size());
    CHECK(!stepgrid::toggledRow(plain, next, -1, 0, 0.25, 100) && !stepgrid::toggledRow(plain, next, rowCount, 0, 0.25, 100));
    CHECK(!stepgrid::toggledRow(plain, next, 0, -1, 0.25, 100));
    CHECK(stepgrid::toggledRow(plain, next, 0, 0, 0.25, 100)->size() == next.size() + 1);
}
