#pragma once

#include "instruments/piano/piano.h"
#include "instruments/chords/chordplayer.h"
#include "instruments/guitar/acoustic/common/acousticguitar.h"
#include "common/processor/processor.h"

#include <memory>

// The Chords track's instrument: the ChordPlayer (eight chord strips with autoplay, played by
// MIDI on fixed keys) in front of the grand piano, the steel-string or the nylon-string guitar,
// as the player's instrument says. The player rewrites the block's MIDI, the chosen instrument
// plays it. The piano's settings are the track's "piano" settings, like a Piano track's; each
// guitar has its own settings on the track. A guitar loads its samples the first time it is
// chosen, and plays without the kit's string groups: the player's shapes say which string a
// note is on.
class ChordsInstrument final : public Processor {
public:
    explicit ChordsInstrument(std::shared_ptr<piano::Library> library = piano::Library::shared());

    std::string typeId() const override { return "chords"; }
    void prepare(double sampleRate, int maxFrames) override;
    void reset() noexcept override;
    void process(ProcessContext& context) noexcept override;
    // A latched pattern plays, or notes still sound (a pedal held, sustained strings, releases):
    // the track keeps running after the transport stops until they have died away.
    bool keepsRunning() const noexcept override;
    bool takesChordTriggers() const noexcept override { return true; }

    // Control thread: the instrument the strips play (chords::Instrument*), and a guitar's
    // settings. A guitar's sustain goes to the player (strings ring on when autoplay stops), not
    // to the guitar as a held pedal, so strings still stop each other while the pattern plays.
    void setInstrument(int instrument);
    void setGuitarSettings(int instrument, const acousticguitar::Settings& settings);

    ChordPlayer& player() noexcept { return m_player; }
    const ChordPlayer& player() const noexcept { return m_player; }
    Piano& piano() noexcept { return *m_piano; }
    const Piano& piano() const noexcept { return *m_piano; }
    AcousticGuitar& guitar(int instrument) noexcept;       // InstrumentSteel or InstrumentNylon

private:
    Processor& playing(int instrument) noexcept;

    ChordPlayer m_player;
    std::shared_ptr<Piano> m_piano;
    std::shared_ptr<AcousticGuitar> m_steel, m_nylon;
    int m_sounding = chords::InstrumentPiano;              // audio thread
};
