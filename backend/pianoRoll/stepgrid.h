#pragma once

#include "common/midi/midinote.h"

#include <string>
#include <string_view>
#include <optional>
#include <vector>

struct Track;

// The piano roll's step view: a clip as a grid of steps, one row per key, where a click turns a
// step on (a note one step long) or off. Beats are clip-relative quarter notes.
namespace stepgrid {

// The step sizes offered, in menu order ("1/8", "1/16", "1/32"), and each one's length.
const std::vector<std::string>& sizeNames();
double sizeBeats(int sizeIndex);                 // 0.25 for an unknown index (1/16)
inline constexpr int DefaultSize = 1;            // 1/16

// Steps across a clip of lengthBeats (at least 1, at most MaxSteps).
inline constexpr int MaxSteps = 512;
int stepCount(double lengthBeats, double stepBeats);
// Whether a step starts on a beat (the view marks those).
bool startsBeat(int step, double stepBeats);

struct Row { int note; std::string name; };
// Rows, highest key first. A track whose keys have names (drum kits, Chords) gets its named
// keys; other tracks get C3 to B4, widened to every note the clip holds (from the C at or below
// the lowest), at most 48 rows.
std::vector<Row> rows(const Track& track, const std::vector<MidiNote>& notes);

// The steps that are on: a note of the row's key starts inside the step. Its velocity is that
// note's (the loudest when several).
struct Cell { std::size_t row; int step; int velocity; };
std::vector<Cell> cells(const std::vector<Row>& rows, const std::vector<MidiNote>& notes, double stepBeats, int steps);

// The notes after a click on a step: an "on" step loses every note of that key starting in it;
// an "off" step gains a note one step long at `velocity`. Other notes are kept as they are.
std::vector<MidiNote> toggled(std::vector<MidiNote> notes, int note, int step, double stepBeats, int velocity);
// The same for row `row` of rows(track, notes); nothing when there is no such row or step.
std::optional<std::vector<MidiNote>> toggledRow(const Track& track, const std::vector<MidiNote>& notes, int row,
                                                int step, double stepBeats, int velocity);

} // namespace stepgrid
