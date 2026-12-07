#include "testkit.h"
#include "instruments/chords/chordplayer.h"
#include "instruments/chords/chordsinstrument.h"
#include "instruments/common/sampler/sampler.h"
#include "instruments/chords/chordvoicer.h"
#include "instruments/chords/guitarpattern.h"
#include "instruments/chords/guitarvoicer.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace chords;

namespace {

guitar::Shape shapeOf(const char* name, int zone, const guitar::Shape& previous = {})
{
    const auto chord = parse(name);
    auto tones = chordTones(*chord);
    if (tones.size() > 4) tones.resize(4);
    return guitar::shapeFor(tones, chord->bassClass(), zone, previous);
}

struct Event { long sample; bool on; int key; int velocity; };

// Drives a ChordPlayer on a guitar block by block, the transport playing from sample 0.
struct Rig {
    ChordPlayer player;
    double rate = 48000, bpm = 120;
    int numerator = 4, denominator = 4;
    int block = 256;
    long clock = 0;
    std::vector<Event> out;
    std::map<long, std::vector<MidiEvent>> pending;

    explicit Rig(int guitarAutoplay, int variation = 0, int instrument = InstrumentSteel)
    {
        player.prepare(rate);
        player.setInstrument(instrument);
        player.setGuitarAutoplay(guitarAutoplay);
        player.setGuitarVariation(variation);
        std::array<ChordPlayer::Strip, 8> strips{};
        const char* names[8]{"C", "Am", "F", "G", "Em", "Dm", "G7", "E"};
        for (int i = 0; i < 8; ++i) strips[std::size_t(i)] = ChordPlayer::stripOf(*parse(names[i]));
        player.setStrips(strips);
    }
    void press(long sample, int strip, bool bass = false)
    {
        pending[sample].push_back({0, 0x90, std::uint8_t((bass ? ChordPlayer::BassKeys : ChordPlayer::ChordKeys)[std::size_t(strip)]), 100});
    }
    void release(long sample, int strip)
    {
        pending[sample].push_back({0, 0x80, std::uint8_t(ChordPlayer::ChordKeys[std::size_t(strip)]), 0});
    }
    void run(long until)
    {
        float left[4096]{}, right[4096]{};
        while (clock < until) {
            const int frames = int(std::min<long>(block, until - clock));
            MidiBuffer midi;
            for (auto it = pending.lower_bound(clock); it != pending.end() && it->first < clock + frames; ++it)
                for (auto e : it->second) { e.offset = int(it->first - clock); midi.add(e); }
            midi.sort();
            float* channels[]{left, right};
            ProcessContext c;
            c.audio = AudioView{channels, 2, frames};
            c.midi = &midi;
            c.sampleRate = rate; c.bpm = bpm; c.playing = true;
            c.timeSigNumerator = numerator; c.timeSigDenominator = denominator;
            c.beatsPerBar = numerator * 4.0 / denominator;
            c.samplePosition = clock;
            c.beat = clock * bpm / 60.0 / rate;
            player.process(c);
            for (const auto& e : midi.events()) {
                const bool on = (e.status & 0xF0) == 0x90 && e.data2 > 0;
                const bool off = (e.status & 0xF0) == 0x80 || ((e.status & 0xF0) == 0x90 && e.data2 == 0);
                if (on || off) out.push_back({clock + e.offset, on, e.data1, e.data2});
            }
            clock += frames;
        }
    }
    long beatSample(double beat) const { return std::lround(beat * 60.0 / bpm * rate); }
    std::vector<Event> onsIn(long from, long to) const
    {
        std::vector<Event> r;
        for (const auto& e : out) if (e.on && e.sample >= from && e.sample < to) r.push_back(e);
        return r;
    }
};

} // namespace

TEST(chordguitar, open_position_shapes_are_the_ones_guitarists_play)
{
    CHECK(guitar::tab(shapeOf("C", 1)) == "x32010");
    CHECK(guitar::tab(shapeOf("G", 1)) == "320003");
    CHECK(guitar::tab(shapeOf("D", 1)) == "xx0232");
    CHECK(guitar::tab(shapeOf("A", 1)) == "x02220");
    CHECK(guitar::tab(shapeOf("E", 1)) == "022100");
    CHECK(guitar::tab(shapeOf("Am", 1)) == "x02210");
    CHECK(guitar::tab(shapeOf("Em", 1)) == "022000");
    CHECK(guitar::tab(shapeOf("Dm", 1)) == "xx0231");
    CHECK(guitar::tab(shapeOf("G7", 1)) == "320001");
    CHECK(guitar::tab(shapeOf("F", 1)) == "133211");             // the barre, ringing the high E
    // Voice-led: F after Am keeps the hand where it is.
    CHECK(guitar::tab(shapeOf("F", 1, shapeOf("Am", 1))) == "xx3211");
    // A slash chord puts its bass at the bottom.
    CHECK(shapeOf("D/F#", 1).key(shapeOf("D/F#", 1).lowest()) % 12 == 6);
    // Low leaves the high E out; High stays on the top four strings up the neck.
    CHECK(shapeOf("C", 0).frets[5] == -1);
    const auto high = shapeOf("C", 2);
    CHECK(high.lowest() >= 2 && high.key(high.highest()) > shapeOf("C", 1).key(shapeOf("C", 1).highest()));
}

TEST(chordguitar, every_chord_has_a_playable_shape_in_every_zone)
{
    const char* kinds[]{"", "m", "7", "maj7", "m7", "dim", "aug", "sus4", "sus2", "6", "m7b5", "9", "add9"};
    const char* roots[]{"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    int checked = 0;
    for (int zone = 0; zone < 3; ++zone)
        for (const char* root : roots)
            for (const char* kind : kinds) {
                const std::string name = std::string(root) + kind;
                const auto chord = parse(name);
                if (!chord) continue;
                const auto s = shapeOf(name.c_str(), zone);
                CHECK(s.valid());
                if (!s.valid()) continue;
                ++checked;
                const int lo = s.lowest(), hi = s.highest();
                CHECK(hi - lo + 1 == s.count && s.count >= 3);                 // strings next to each other
                std::set<int> keys, classes;
                int minFret = 99, maxFret = 0, fretted = 0;
                for (int i = lo; i <= hi; ++i) {
                    keys.insert(s.key(i));
                    classes.insert(s.key(i) % 12);
                    if (s.frets[std::size_t(i)] > 0) {
                        ++fretted;
                        minFret = std::min(minFret, s.frets[std::size_t(i)]);
                        maxFret = std::max(maxFret, s.frets[std::size_t(i)]);
                    }
                }
                CHECK(int(keys.size()) == s.count);                             // no note twice
                CHECK(fretted == 0 || maxFret - minFret <= 3);
                auto tones = chordTones(*chord);
                if (tones.size() > 4) tones.resize(4);
                for (std::size_t t = 0; t < tones.size(); ++t)
                    CHECK(classes.count(tones[t] % 12) || (tones.size() == 4 && t == 2));   // a four-note chord may drop its fifth
                if (zone < 2) CHECK(s.key(lo) % 12 == chord->bassClass());
            }
    CHECK(checked > 300);
}

TEST(chordguitar, every_style_builds_two_bars_in_every_meter)
{
    const int meters[][2]{{4, 4}, {3, 4}, {6, 8}, {7, 8}, {5, 4}, {2, 4}, {12, 8}};
    for (int mode = 1; mode < GuitarModes; ++mode)
        for (int v = 0; v < Variations; ++v)
            for (const auto& m : meters) {
                Pattern p;
                buildGuitarPattern(mode, v, m[0], m[1], Part::Chord, p);
                CHECK(p.count > 0 && !p.pedal);
                const bool strummed = mode <= 3 || mode == 7;
                bool strum = false, thumb = false;
                for (int i = 0; i < p.count; ++i) {
                    const auto& s = p.steps[std::size_t(i)];
                    CHECK(s.beat >= 0 && s.beat < p.lengthBeats());
                    if (i > 0) CHECK(s.beat >= p.steps[std::size_t(i - 1)].beat);
                    if (s.kind == Kind::StrumDown || s.kind == Kind::StrumUp) strum = true;
                    if (s.kind == Kind::String && s.degree <= RoleAltBass) thumb = true;
                    CHECK(s.kind == Kind::StrumDown || s.kind == Kind::StrumUp || s.kind == Kind::String);
                }
                CHECK(strummed ? strum : (!strum && thumb));
                CHECK(p.steps[0].beat == 0.0);                                 // the bar starts on a stroke

                // The bass area keeps the thumb; the right hand alone drops it.
                Pattern bass, right;
                buildGuitarPattern(mode, v, m[0], m[1], Part::Bass, bass);
                buildGuitarPattern(mode, v, m[0], m[1], Part::RightHand, right);
                CHECK(bass.count > 0);
                for (int i = 0; i < bass.count; ++i)
                    CHECK(bass.steps[std::size_t(i)].kind == Kind::String && bass.steps[std::size_t(i)].degree <= RoleAltBass);
                for (int i = 0; i < right.count; ++i) {
                    const auto& s = right.steps[std::size_t(i)];
                    CHECK(!(s.kind == Kind::String && s.degree <= RoleAltBass));
                    if (s.kind == Kind::StrumDown) CHECK(s.degree >= 2);
                }
            }
    // Names for the menu, none for Off or past the end.
    CHECK(guitarAutoplayName(1) == "Strum" && guitarAutoplayName(4) == "Travis" && guitarAutoplayName(GuitarModes).empty());
    CHECK(guitarVariationName(1, 1) == "Calypso" && guitarVariationName(0, 0).empty());
    for (int mode = 1; mode < GuitarModes; ++mode)
        for (int v = 0; v < Variations; ++v) CHECK(!guitarVariationDescription(mode, v).empty());
}

namespace {
// A pattern's strokes in its first bar, one letter each: p thumb, i m a the fingers, D down,
// U up, c a chopped (short) down-stroke.
std::string strokes(int mode, int variation, int numerator, int denominator)
{
    Pattern p;
    buildGuitarPattern(mode, variation, numerator, denominator, Part::Chord, p);
    std::string out;
    for (int i = 0; i < p.count; ++i) {
        const auto& s = p.steps[std::size_t(i)];
        if (s.beat >= p.barBeats - 1e-9) break;
        if (s.kind == Kind::String) out += s.degree <= RoleAltBass ? 'p' : s.degree == RoleThird ? 'i' : s.degree == RoleSecond ? 'm' : 'a';
        else if (s.kind == Kind::StrumUp) out += 'U';
        else out += s.length < 1.0 ? 'c' : 'D';
    }
    return out;
}
} // namespace

TEST(chordguitar, arpeggios_play_the_same_figure_in_every_group)
{
    CHECK(strokes(5, 0, 4, 4) == "pimapima");                            // Rising, p-i-m-a
    CHECK(strokes(5, 1, 4, 4) == "pmampmam");                            // Up and down, the same twice
    CHECK(strokes(5, 2, 4, 4) == "piaipiai");                            // Folk reaches the top string
    CHECK(strokes(5, 3, 4, 4) == "pamipami");                            // Wide
    CHECK(strokes(5, 1, 3, 4) == "pimami");                              // 3/4: p-i-m-a-m-i
    CHECK(strokes(5, 2, 3, 4) == "pimiai");
    CHECK(strokes(5, 0, 6, 8) == "pimpim");
    CHECK(strokes(5, 0, 7, 8) == "pipipim");                             // 2+2+3
    // Both bars alike: the figure does not wander.
    for (int v = 0; v < Variations; ++v) {
        Pattern p;
        buildGuitarPattern(5, v, 4, 4, Part::Chord, p);
        CHECK(p.count == 16);
        for (int i = 0; i < 8 && i + 8 < p.count; ++i) {
            CHECK(p.steps[std::size_t(i)].degree == p.steps[std::size_t(i + 8)].degree || p.steps[std::size_t(i)].degree <= RoleAltBass);
            CHECK(std::abs(p.steps[std::size_t(i + 8)].beat - p.steps[std::size_t(i)].beat - 4.0) < 1e-9);
        }
    }
}

TEST(chordguitar, rhythm_strums_are_written_out_per_meter)
{
    CHECK(guitarAutoplayName(7) == "Rhythm" && guitarVariationName(7, 2) == "Reggae");
    CHECK(strokes(7, 0, 4, 4) == "DDUDDU");                              // D-DU D-DU
    CHECK(strokes(7, 0, 3, 4) == "DDUDU");                               // D-DU-DU
    CHECK(strokes(7, 1, 4, 4) == "DDUUDUDDUUDU");                        // D-DU-UDU in sixteenths, twice
    CHECK(strokes(7, 2, 4, 4) == "pccpcc");                              // bass, chops on the off-beats
    CHECK(strokes(7, 3, 4, 4) == "DDUUDU");                              // Calypso, swung
    Pattern pop, shuffle;
    buildGuitarPattern(7, 1, 4, 4, Part::Chord, pop);
    CHECK(std::abs(pop.steps[2].beat - 0.75) < 1e-9);                    // the "a" of one
    buildGuitarPattern(7, 3, 4, 4, Part::Chord, shuffle);
    CHECK(std::abs(shuffle.steps[2].beat - (1.5 + 0.5 / 3)) < 1e-9);     // the off-beat late
    Pattern reggae;
    buildGuitarPattern(7, 2, 4, 4, Part::Chord, reggae);
    CHECK(reggae.steps[1].kind == Kind::StrumDown && reggae.steps[1].length < 0.5 && reggae.steps[1].degree >= 2);
}

TEST(chordguitar, autoplay_off_strums_the_shape_low_to_high_and_lets_go_on_release)
{
    Rig rig(AutoplayOff);
    rig.press(1000, 0);                                                     // C: x32010
    rig.release(30000, 0);
    rig.run(40000);
    const auto ons = rig.onsIn(0, 30000);
    CHECK(ons.size() == 5);
    const std::vector<int> want{48, 52, 55, 60, 64};
    for (std::size_t i = 0; i < ons.size() && i < want.size(); ++i) {
        CHECK(ons[i].key == want[i]);
        if (i > 0) CHECK(ons[i].sample - ons[i - 1].sample >= 400 && ons[i].sample - ons[i - 1].sample <= 700);   // ~11 ms apart
    }
    int offs = 0;
    for (const auto& e : rig.out) if (!e.on && e.sample >= 30000 && e.sample < 30300) ++offs;
    CHECK(offs == 5);
}

TEST(chordguitar, down_up_strums_go_down_on_the_beat_and_up_between)
{
    Rig rig(1, 0);                                                          // Strum, Down-up
    rig.press(0, 3);                                                        // G: 320003
    rig.run(rig.beatSample(2.0));
    const auto down = rig.onsIn(0, rig.beatSample(0.4));
    const auto up = rig.onsIn(rig.beatSample(0.45), rig.beatSample(0.9));
    CHECK(down.size() == 6 && up.size() == 4);
    for (std::size_t i = 1; i < down.size(); ++i) CHECK(down[i].key > down[i - 1].key);   // low to high
    for (std::size_t i = 1; i < up.size(); ++i) CHECK(up[i].key < up[i - 1].key);         // high to low
    CHECK(up.front().key == 67);                                            // from the top string
    CHECK(up.front().velocity < down.front().velocity);                    // up-strokes are lighter
}

TEST(chordguitar, a_restruck_string_ends_its_note_and_a_chord_change_keeps_common_notes_ringing)
{
    Rig rig(5, 0);                                                          // Arpeggio, Rising
    rig.press(0, 0);                                                        // C: x32010
    const long change = rig.beatSample(4.0) - 2000;
    rig.press(change, 1);                                                   // Am: x02210, seamless
    rig.run(rig.beatSample(8.0));
    // Before the change, never two notes at once on one string's keys of the C shape: a note
    // on a string ends before that string's next one starts.
    std::map<int, int> sounding;
    for (const auto& e : rig.out) {
        if (e.sample >= change) break;
        if (e.on) { CHECK(sounding[e.key] == 0); sounding[e.key] = 1; }
        else sounding[e.key] = 0;
    }
    // At the change (the pattern's next note on beat 4): C3 and G3 (fingers that move) stop,
    // E3, C4 and E4 (the same in Am) ring on.
    const long at = rig.beatSample(4.0);
    std::set<int> stopped;
    for (const auto& e : rig.out) if (!e.on && std::abs(e.sample - at) < 64) stopped.insert(e.key);
    CHECK(stopped.count(48) && stopped.count(55));
    CHECK(!stopped.count(52) && !stopped.count(60) && !stopped.count(64));
    // The thumb then plays Am's bass, A2.
    const auto after = rig.onsIn(at - 64, at + 64);
    CHECK(!after.empty() && after.front().key == 45);
}

TEST(chordguitar, the_player_publishes_the_shape_its_strings_play)
{
    Rig rig(1, 0);
    CHECK(!rig.player.playingShape().valid());                              // nothing played yet
    rig.press(0, 1);                                                        // Am: x02210
    rig.run(rig.beatSample(1.0));
    CHECK(guitar::tab(rig.player.playingShape()) == "x02210");
    rig.press(rig.beatSample(1.0), 2);                                      // F after Am stays near: xx3211
    rig.run(rig.beatSample(2.5));
    CHECK(guitar::tab(rig.player.playingShape()) == "xx3211");
    rig.player.setInstrument(InstrumentPiano);
    rig.run(rig.beatSample(2.5) + 512);
    CHECK(!rig.player.playingShape().valid());                              // the piano has no shape
}

TEST(chordguitar, sustain_lets_the_strings_ring_when_autoplay_stops_until_the_next_press)
{
    Rig plain(1, 0);
    plain.press(0, 0);                                                      // C, strummed
    plain.press(plain.beatSample(2.0), 0);                                  // the same strip: stop
    plain.run(plain.beatSample(3.0));
    int offs = 0;
    for (const auto& e : plain.out) if (!e.on && e.sample >= plain.beatSample(2.0) - 300 && e.sample < plain.beatSample(2.0) + 300) ++offs;
    CHECK(offs > 0);                                                        // without sustain: stopped

    Rig rig(1, 0);
    rig.player.setGuitarSustain(InstrumentSteel, true);
    CHECK(rig.player.guitarSustain(InstrumentSteel) && !rig.player.guitarSustain(InstrumentNylon));
    CHECK(!rig.player.guitarSustain(InstrumentPiano));
    rig.press(0, 0);
    const long stop = rig.beatSample(2.0);
    rig.press(stop, 0);                                                     // stop: the strings ring on
    rig.run(rig.beatSample(6.0));
    std::map<int, int> sounding;
    for (const auto& e : rig.out) sounding[e.key] += e.on ? 1 : -1;
    int ringing = 0;
    for (const auto& [key, n] : sounding) ringing += n;
    CHECK(ringing >= 3);                                                    // the chord still sounds
    CHECK(!rig.player.running());
    for (const auto& e : rig.out) if (e.sample > stop + 300) CHECK(!e.on);  // and nothing new plays
    // The next press stops them, like a hand on the strings, and plays its own chord.
    const long next = rig.beatSample(6.0);
    rig.press(next, 1);
    rig.run(rig.beatSample(7.0));
    int offsAtNext = 0;
    for (const auto& e : rig.out) if (!e.on && e.sample >= next && e.sample < next + 300) ++offsAtNext;
    CHECK(offsAtNext >= 3);
}

TEST(chordguitar, the_chords_instrument_gives_a_guitars_sustain_to_the_player_not_the_pedal)
{
    ChordsInstrument chords(std::make_shared<piano::Library>("/nonexistent/chaosmaker/piano"));
    chords.prepare(48000.0, 256);
    acousticguitar::Settings s;
    s.sustain = true;
    chords.setGuitarSettings(InstrumentNylon, s);
    CHECK(chords.player().guitarSustain(InstrumentNylon) && !chords.player().guitarSustain(InstrumentSteel));
    CHECK(!chords.guitar(InstrumentNylon).settings().sustain);              // no held pedal on the guitar
    CHECK(!chords.keepsRunning());                                          // nothing sounds
}

TEST(chordguitar, travis_picking_alternates_the_thumb_between_bass_strings)
{
    Rig rig(4, 0);                                                          // Travis, Basic
    rig.press(0, 3);                                                        // G: 320003, bass G2 then D3
    rig.run(rig.beatSample(4.0));
    std::vector<int> thumbs;
    for (int beat = 0; beat < 4; ++beat) {
        const auto ons = rig.onsIn(rig.beatSample(beat) - 300, rig.beatSample(beat) + 300);
        CHECK(ons.size() == 1);
        if (!ons.empty()) thumbs.push_back(ons.front().key);
    }
    CHECK((thumbs == std::vector<int>{43, 50, 43, 50}));
}

TEST(chordguitar, another_instrument_stops_what_plays_and_the_piano_keeps_its_own_autoplay)
{
    Rig rig(1, 0);
    rig.player.setAutoplay(3);                                              // the piano's Comping
    rig.press(0, 0);
    rig.run(rig.beatSample(1.0));
    CHECK(rig.player.running());
    rig.player.setInstrument(InstrumentPiano);
    rig.run(rig.beatSample(1.0) + 512);
    CHECK(!rig.player.running());
    int on = 0;
    std::map<int, int> sounding;
    for (const auto& e : rig.out) sounding[e.key] += e.on ? 1 : -1;
    for (const auto& [key, n] : sounding) on += n;
    CHECK(on == 0);                                                         // everything was let go
    CHECK(rig.player.autoplay() == 3 && rig.player.guitarAutoplay() == 1);
}

TEST(chordguitar, the_pitch_wheel_reaches_the_chosen_guitar_within_its_bend_range)
{
    ChordsInstrument chords(std::make_shared<piano::Library>("/nonexistent/chaosmaker/piano"));
    chords.prepare(48000.0, 256);
    chords.setInstrument(InstrumentSteel);
    acousticguitar::Settings s;
    s.bendSemitones = 4;
    chords.setGuitarSettings(InstrumentSteel, s);
    std::vector<float> l(256), r(256);
    float* ch[2] = {l.data(), r.data()};
    MidiBuffer midi;
    midi.add({0, 0xE0, 0x7F, 0x7F});
    ProcessContext c;
    c.audio = {ch, 2, 256};
    c.midi = &midi;
    c.sampleRate = 48000.0;
    chords.process(c);
    CHECK(chords.guitar(InstrumentSteel).sampler().bend() > 0.99f);
    CHECK(chords.guitar(InstrumentSteel).sampler().bendRange() == 4.0f);
    CHECK(chords.guitar(InstrumentNylon).sampler().bend() == 0.0f);
}
