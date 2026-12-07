#pragma once

#include "common/midi/midinote.h"
#include "instruments/chords/chordplayer.h"
#include "instruments/chords/chordsettings.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Processor;
class TrackList;

// The Chords page's rules: what it lists for the chosen instrument, what each edit does, the
// strips' labels, the keys a strip press sends and the page's messages. An edit returns the new
// settings, or nothing when it changes nothing or is not allowed.
namespace chords::page {

bool isGuitar(const Settings& s) noexcept;
int autoplay(const Settings& s) noexcept;       // the chosen instrument's style
int variation(const Settings& s) noexcept;
std::vector<std::string> instrumentNames();
std::vector<std::string> tonicNames();          // the 12 key notes, "C", "C#/Db" ...

// The autoplay menu: entry 0 is Off, then each style's variations in turn.
struct Entry {
    int index = 0, mode = 0, variation = 0;
    std::string style, name, title, description;
};
struct Style {
    int mode = 0;
    std::string title;
    std::vector<Entry> variations;
};
std::vector<Entry> autoplayEntries(const Settings& s);
std::vector<Style> autoplayStyles(const Settings& s);
int autoplayChoice(const Settings& s) noexcept;

std::optional<Settings> withAutoplay(const Settings& s, int mode);   // starts on the first variation
std::optional<Settings> withAutoplayChoice(const Settings& s, int index);
std::optional<Settings> withInstrument(const Settings& s, int instrument);
std::optional<Settings> withDynamics(const Settings& s, int dynamics);
std::optional<Settings> withBassWithChords(const Settings& s, bool on);
std::optional<Settings> withFixedClickVelocity(const Settings& s, bool fixed);

// Per strip, its three zones' labels: the zone's note range on the piano ("G3–G5"), "" on a
// guitar (its zones show chord diagrams); none for an empty strip.
std::vector<std::vector<std::string>> zoneLabels(const Settings& s);

// A guitar chord diagram as a chord chart draws it: strings low E to high E, DiagramRows frets
// from `firstFret` down.
constexpr int DiagramRows = 4;
struct ShapeDiagram {
    std::array<int, guitar::Strings> marks{-1, -1, -1, -1, -1, -1};   // -1 not played (x), 0 open (o), 1..DiagramRows the dot's row
    int firstFret = 1;                    // the fret of row 1
    bool nut = true;                      // row 1 is the first fret: the nut is drawn
    std::string fretLabel;                // "" at the nut, else "5fr"
    int barreRow = 0;                     // a barre on this row (0: none), across these strings
    int barreFrom = -1, barreTo = -1;
    std::string tab;                      // "x32010"
};
ShapeDiagram diagramOf(const guitar::Shape& shape);
// Per strip, its three zones' diagrams (low, middle, high) on a guitar, nothing on the piano or
// for an empty strip. The zone playing (activeStrip / activeZone, not the bass) shows `playing`,
// the shape that sounds, voice-led from the chord before.
std::vector<std::vector<ShapeDiagram>> zoneDiagrams(const Settings& s, int activeStrip, bool activeBass, int activeZone,
                                                    const guitar::Shape& playing);

struct ProgressionItem {
    int index = 0;
    std::string name, description;
};
std::vector<ProgressionItem> progressionList(const Settings& s);
int currentProgression(const Settings& s);
// What a key plays, for the piano roll's rows: "Zone low", "3 · F", "Bass 3 · F", "3 high · F".
std::string keyLabel(const Settings& s, int key);

// The menu that changes a strip's chord. Every entry names the chord it puts on the strip
// (for withChord); the strip's own chord is ticked.
struct ChordMenuItem {
    std::string label;                    // "ii   Dm", "Cm7", "Bass E"
    std::string chord;                    // what it puts on the strip: "Dm", "C/E"
    std::string tooltip;
    bool checked = false;
    bool enabled = true;
};
struct ChordMenuRoot {
    std::string title;                    // "C", "C#/Db" ...
    bool checked = false;                 // the strip's chord has this root
    std::vector<ChordMenuItem> chords;    // every chord type on it, spelled for the key
};
struct ChordMenu {
    std::string keyTitle;                 // "C major chords"
    std::vector<ChordMenuItem> keyChords; // the key's seven triads
    std::vector<ChordMenuItem> sevenths;  // and its seven four-note chords
    std::vector<ChordMenuRoot> roots;     // all chords, by root
    std::vector<ChordMenuItem> basses;    // the strip's chord over each bass note (an empty strip: a disabled hint)
    bool canClear = false;                // the strip holds a chord
    bool seventhsChecked = false;         // the strip's chord is among the sevenths
    bool rootsChecked = false;            // ... among all chords (no slash bass)
};
ChordMenu chordMenu(const Settings& s, int strip);

// A chord for a strip by name ("" empties it): the new settings, or why not.
struct ChordEdit {
    std::optional<Settings> settings;
    std::string error;
};
ChordEdit withChord(const Settings& s, int strip, std::string_view text);
// A new key refills the strips with the same progression in it (chords of your own: the key chords).
std::optional<Settings> withKey(const Settings& s, int tonic, bool minor);
std::optional<Settings> withProgression(const Settings& s, int index);

// The middle zone's trigger key of a strip, -1 outside the strips.
int keyOf(int strip, bool bass) noexcept;
// The app setting's text ("octaves" / "zonekeys") as the player's key mapping.
ChordPlayer::KeyMapping keyMapping(std::string_view stored) noexcept;

// The strips held on the page and the notes their presses and releases send.
struct LiveNote {
    int key = 0;
    int velocity = 0;                    // 0: a note-off
};
class Presses {
public:
    std::vector<LiveNote> press(int strip, bool bass, int velocity, int zone, ChordPlayer::KeyMapping mapping);
    std::vector<LiveNote> release(int strip, bool bass);
    std::vector<LiveNote> releaseAll();
    // A press on the strip's name (its middle zone); any other press ends it.
    std::vector<LiveNote> pressWhole(int strip, int velocity, ChordPlayer::KeyMapping mapping);
    int whole() const noexcept { return m_whole; }

    // What the page lights, from the track's instrument; true when it changed.
    bool follow(const Processor* instrument);
    int activeStrip() const noexcept { return m_strip; }
    bool activeBass() const noexcept { return m_bass; }
    int activeZone() const noexcept { return m_zone; }
    const guitar::Shape& activeShape() const noexcept { return m_shape; }
    bool activeWhole() const noexcept { return m_strip >= 0 && m_strip == m_whole && !m_bass && m_zone == 1; }

private:
    std::array<int, 2 * ChordPlayer::Strips> m_down{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    int m_whole = -1;
    int m_strip = -1;
    bool m_bass = false;
    int m_zone = 1;
    guitar::Shape m_shape{};
};

// "Convert to piano": a Chords clip played out as notes for a new Piano track at the same place.
struct PianoClip {
    std::vector<MidiNote> notes;
    double start = 0.0, length = 0.0;
    std::string error;                   // "" when there are notes to put on a track
};
// `tracks` null or `chordsTrack` false: not a Chords track.
PianoClip pianoClip(const TrackList* tracks, const Settings& s, bool chordsTrack, int trackId, int clipId);
inline constexpr std::string_view PianoTrackType = "Piano";
inline constexpr std::string_view NoPianoTrack = "Could not add a Piano track.";
inline constexpr std::string_view NoPianoNotes = "Could not put the notes on the new track.";

} // namespace chords::page
