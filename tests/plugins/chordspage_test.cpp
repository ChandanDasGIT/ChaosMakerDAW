#include "testkit.h"

#include "common/session/tracklist.h"
#include "instruments/chords/chordspage.h"

namespace page = chords::page;

TEST(chordspage, the_autoplay_menu_and_choice_follow_the_chosen_instrument)
{
    chords::Settings s;
    const auto piano = page::autoplayEntries(s);
    CHECK(piano.size() == std::size_t(1 + (chords::AutoplayModes - 1) * chords::Variations));
    CHECK(piano[0].index == 0 && piano[5].mode == 2 && piano[5].variation == 0);
    CHECK(page::autoplayChoice(s) == 1 + 2 * chords::Variations);           // Comping, first variation
    auto guitar = *page::withInstrument(s, 1);
    CHECK(page::isGuitar(guitar) && page::autoplay(guitar) == 1);
    CHECK(page::autoplayEntries(guitar).size() == std::size_t(1 + (chords::GuitarModes - 1) * chords::Variations));
    CHECK(page::autoplayStyles(guitar)[1].title == "Boom-chick");
    const auto picked = *page::withAutoplayChoice(guitar, 1 + chords::Variations + 2);   // Boom-chick, third
    CHECK(picked.guitarAutoplay == 2 && picked.guitarVariation == 2 && picked.autoplay == s.autoplay);
    CHECK(!page::withAutoplayChoice(picked, page::autoplayChoice(picked)));          // the same: nothing
    CHECK(!page::withAutoplayChoice(picked, 1000) && !page::withInstrument(s, 3) && !page::withInstrument(s, 0));
    CHECK(page::withAutoplay(picked, 4)->guitarVariation == 0);
    CHECK(page::instrumentNames().size() == std::size_t(chords::Instruments));
}

TEST(chordspage, zone_labels_are_note_ranges_on_the_piano_and_shapes_on_a_guitar)
{
    chords::Settings s;
    s.chords[1].clear();
    CHECK((page::zoneLabels(s)[0] == std::vector<std::string>{"C3–C5", "C4–C6", "C5–C7"}));
    CHECK(page::zoneLabels(s)[1].empty());
    CHECK(page::zoneDiagrams(s, -1, false, 1, {})[0].empty());             // the piano draws no shapes
    s.instrument = 1;
    CHECK((page::zoneLabels(s)[0] == std::vector<std::string>{"", "", ""}));   // a guitar draws them instead
    const auto diagrams = page::zoneDiagrams(s, -1, false, 1, {});
    CHECK(diagrams[0].size() == 3 && diagrams[0][1].tab == "x32010" && diagrams[1].empty());
}

namespace {
chords::guitar::Shape shapeOfTab(const char* tab)
{
    chords::guitar::Shape shape;
    for (int i = 0; i < chords::guitar::Strings; ++i) {
        const char c = tab[i];
        shape.frets[std::size_t(i)] = c == 'x' ? -1 : c - '0';
        if (c != 'x') ++shape.count;
    }
    return shape;
}
} // namespace

TEST(chordspage, chord_diagrams_draw_the_shape_as_a_chord_chart_does)
{
    const auto c = page::diagramOf(shapeOfTab("x32010"));
    CHECK(c.nut && c.firstFret == 1 && c.fretLabel.empty() && c.barreRow == 0);
    CHECK((c.marks == std::array<int, 6>{-1, 3, 2, 0, 1, 0}));
    const auto f = page::diagramOf(shapeOfTab("133211"));
    CHECK(f.barreRow == 1 && f.barreFrom == 0 && f.barreTo == 5);         // more than four notes: a barre
    const auto bm = page::diagramOf(shapeOfTab("x24432"));
    CHECK(bm.nut && bm.barreRow == 2 && bm.barreFrom == 1 && bm.barreTo == 5 && bm.marks[2] == 4);   // under the nut, barred at fret 2
    CHECK(page::diagramOf(shapeOfTab("022000")).barreRow == 0);           // Em: two fingers, no barre
    CHECK(page::diagramOf(shapeOfTab("x02220")).barreRow == 0);           // A: three fingers
    CHECK(page::diagramOf(shapeOfTab("xx3211")).barreRow == 0);
    // Up the neck: from the lowest fret, numbered, no nut.
    chords::guitar::Shape high;
    high.frets = {-1, -1, 10, 9, 8, 8};
    high.count = 4;
    const auto h = page::diagramOf(high);
    CHECK(!h.nut && h.firstFret == 8 && h.fretLabel == "8fr" && h.tab == "xx(10)988");
    CHECK((h.marks == std::array<int, 6>{-1, -1, 3, 2, 1, 1}));
    CHECK(page::diagramOf({}).tab.empty());
    // The zone playing shows the shape that sounds (voice-led), the others their own.
    chords::Settings s;
    s.instrument = 1;                                                       // strip 3 is F
    const auto playing = shapeOfTab("xx3211");
    const auto d = page::zoneDiagrams(s, 3, false, 1, playing);
    CHECK(d[3][1].tab == "xx3211" && d[3][0].tab != "xx3211" && d[0][1].tab == "x32010");
    CHECK(page::zoneDiagrams(s, 3, true, 1, playing)[3][1].tab == "133211"); // the bass area plays: the zone's own
}

TEST(chordspage, chord_key_and_progression_edits_say_why_or_change_nothing)
{
    chords::Settings s;
    const auto bad = page::withChord(s, 0, "Hxyz");
    CHECK(!bad.settings && bad.error.find("is not a chord this page knows") != std::string::npos);
    CHECK(page::withChord(s, 0, "  amin7 ").settings->chords[0] == "Am7");
    CHECK(page::withChord(s, 0, "").settings->chords[0].empty());
    CHECK(!page::withChord(s, 8, "C").settings && page::withChord(s, 8, "C").error.empty());
    const auto g = *page::withKey(s, 7 + 24, false);                         // any octave: G
    CHECK(g.key.tonic == 7 && g.chords[0] == "G");                           // the key chords follow
    CHECK(!page::withKey(s, 0, false) && !page::withProgression(s, -1));
    CHECK(page::tonicNames().size() == 12);
}

TEST(chordspage, presses_send_the_trigger_keys_and_let_go_of_what_they_hold)
{
    page::Presses presses;
    const auto on = presses.press(0, false, 500, 1, ChordPlayer::KeyMapping::Octaves);
    CHECK(on.size() == 1 && on[0].key == ChordPlayer::ChordKeys[0] && on[0].velocity == 127);
    const auto again = presses.press(0, false, 90, 1, ChordPlayer::KeyMapping::Octaves);
    CHECK(again.size() == 2 && again[0].velocity == 0);                      // the held key ends first
    CHECK(presses.press(8, false, 90, 1, ChordPlayer::KeyMapping::Octaves).empty());
    presses.pressWhole(3, 100, ChordPlayer::KeyMapping::Octaves);
    CHECK(presses.whole() == 3);
    CHECK(presses.releaseAll().size() == 2 && presses.releaseAll().empty());
    CHECK(page::keyOf(2, true) == ChordPlayer::BassKeys[2] && page::keyOf(9, false) == -1);
    CHECK(page::keyMapping("zonekeys") == ChordPlayer::KeyMapping::ZoneKeys);
    CHECK(page::keyMapping("anything") == ChordPlayer::KeyMapping::Octaves);
}

TEST(chordspage, convert_to_piano_says_what_is_missing)
{
    TrackList tracks;
    CHECK(page::pianoClip(nullptr, {}, true, 1, 1).error == "Pick a Chords track first.");
    CHECK(page::pianoClip(&tracks, {}, false, 1, 1).error == "Pick a Chords track first.");
    CHECK(page::pianoClip(&tracks, {}, true, 1, 1).error == "Select a Chords clip on this track first.");
}

TEST(chordspage, the_chord_menu_lists_the_key_every_chord_and_bass_notes)
{
    chords::Settings s;                                                    // C major: C Dm Em F G Am Bdim G7
    const auto menu = page::chordMenu(s, 2);
    CHECK(menu.keyTitle == "C major chords" && menu.keyChords.size() == 7 && menu.sevenths.size() == 7);
    CHECK(menu.keyChords[4].label == "V   G" && menu.keyChords[4].chord == "G" && menu.keyChords[2].checked);
    CHECK(menu.sevenths[4].chord == "G7" && menu.sevenths[6].chord == "Bm7b5" && !menu.seventhsChecked);
    CHECK(menu.roots.size() == 12 && menu.roots[4].checked && menu.rootsChecked);       // Em: root E
    CHECK(menu.roots[1].title == "C#/Db" && menu.roots[1].chords[1].chord == "C#m");   // sharps in C major
    CHECK(menu.roots[0].chords.size() == chords::chordTypes().size());
    CHECK(menu.roots[0].chords[0].chord == "C" && menu.roots[0].chords[0].tooltip == "Major");
    // Every entry reads back as the chord it names.
    for (const auto& root : menu.roots)
        for (const auto& item : root.chords) CHECK(chords::parse(item.chord) && chords::parse(item.chord)->name == item.chord);
    // Bass notes: its own root first (no slash), then the other eleven notes.
    CHECK(menu.canClear && menu.basses.size() == 12);
    CHECK(menu.basses[0].label == "Root (no slash)" && menu.basses[0].chord == "Em" && menu.basses[0].checked);
    CHECK(menu.basses[1].chord == "Em/C" && menu.basses[11].chord == "Em/B");
    // A slash chord ticks its bass and keeps its type ticked nowhere else.
    s.chords[2] = "G7/B";
    const auto slash = page::chordMenu(s, 2);
    CHECK(slash.basses[0].chord == "G7" && !slash.basses[0].checked && slash.basses[11].checked);
    CHECK(!slash.rootsChecked && slash.roots[7].checked);
    // In F major the menu spells with flats.
    s.key = {5, false};
    CHECK(page::chordMenu(s, 0).roots[10].chords[0].chord == "Bb");
    // An empty strip: nothing to clear, no bass to put under it.
    s.chords[0].clear();
    const auto empty = page::chordMenu(s, 0);
    CHECK(!empty.canClear && empty.basses.size() == 1 && !empty.basses[0].enabled);
    CHECK(page::chordMenu(s, 8).keyChords.empty());                       // no such strip
    // Picking an entry is a chord edit.
    CHECK(page::withChord(s, 0, menu.sevenths[4].chord).settings->chords[0] == "G7");
}
