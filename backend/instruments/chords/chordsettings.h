#pragma once

#include "instruments/chords/chordplayer.h"
#include "instruments/chords/chordsymbol.h"
#include "instruments/chords/guitarpattern.h"

#include <array>
#include <string>

// A Chords track's settings: the eight strips' chords (as names, "" for an empty strip), the
// autoplay (0 off, 1 Flowing, 2 Pop, 3 Comping, 4 Ballad) and its variation, the dynamics (all
// notes the same volume, the top note louder, or by the meter),
// whether the chord area plays the bass too, and the key the degree buttons and progressions
// use. Saved with the project (persistence/chordsjson). A new track starts on the key chords
// of C major with the Comping autoplay (3, its first variation), the same volume for every note, bass with chords.
// The instrument (piano, steel or nylon guitar) has its own page on the track; the guitars have
// their own autoplay (guitarpattern.h), so switching back keeps each one's. A click on a strip
// plays at velocity 100 with a fixed click velocity, else by the click's height.
namespace chords {

struct Settings {
    std::array<std::string, 8> chords{"C", "Dm", "Em", "F", "G", "Am", "Bdim", "G7"};
    int autoplay = 3;
    int variation = 0;                    // of the autoplay's style, 0 .. Variations-1
    int dynamics = DynamicsEven;
    bool bassWithChords = true;
    Key key{0, false};
    int instrument = InstrumentPiano;
    int guitarAutoplay = 1;               // Strum
    int guitarVariation = 0;
    bool fixedClickVelocity = false;

    bool operator==(const Settings&) const = default;
};

// Autoplay into 0 .. 4 (the guitars' into 0 .. GuitarModes-1), the instrument into range, the dynamics into range, the tonic into 0 .. 11, and every chord name rewritten in its one
// spelling ("Amin7" -> "Am7"); a name that does not read becomes an empty strip.
Settings sanitize(const Settings& settings);

// The strips as the player takes them (an empty or unreadable name: an empty strip).
std::array<ChordPlayer::Strip, 8> playerStrips(const Settings& settings);

// Everything a track's settings set on its player (strips, instrument, autoplay, dynamics, bass with
// chords): the one place that does it, for live edits, a loaded project and offline renders.
void applyTo(ChordPlayer& player, const Settings& settings);

} // namespace chords
