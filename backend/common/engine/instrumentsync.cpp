#include "common/engine/instrumentsync.h"

#include "instruments/chords/chordsinstrument.h"
#include "instruments/drums/acoustic/drumkit.h"
#include "instruments/drums/electronic/electrodrums.h"
#include "instruments/guitar/acoustic/common/acousticguitar.h"
#include "instruments/guitar/bass/bassguitar.h"
#include "instruments/harmonium/harmonium.h"
#include "instruments/piano/piano.h"
#include "instruments/strings/strings.h"
#include "instruments/synth/synth.h"

namespace instrumentsync {

namespace {
template <typename T, typename S>
void set(Processor* instrument, const S& settings)
{
    if (auto* typed = dynamic_cast<T*>(instrument)) typed->setSettings(settings);
}
} // namespace

void apply(Processor* i, const harmonium::Settings& s) { set<Harmonium>(i, s); }
void apply(Processor* i, const drumkit::Settings& s) { set<DrumKit>(i, s); }
void apply(Processor* i, const synth::Settings& s) { set<Synth>(i, s); }
void apply(Processor* i, const bass::Settings& s) { set<BassGuitar>(i, s); }
void apply(Processor* i, const strings::Settings& s) { set<Strings>(i, s); }
void apply(Processor* i, const electrodrums::Settings& s) { set<ElectroDrums>(i, s); }

void apply(Processor* i, const piano::Settings& s)
{
    set<Piano>(i, s);
    if (auto* chordsTrack = dynamic_cast<ChordsInstrument*>(i)) chordsTrack->piano().setSettings(s);
}

void apply(Processor* i, const chords::Settings& s)
{
    if (auto* chordsTrack = dynamic_cast<ChordsInstrument*>(i)) {
        chords::applyTo(chordsTrack->player(), s);
        chordsTrack->setInstrument(s.instrument);
    }
}

void apply(Processor* i, const acousticguitar::Settings& s, int chordsInstrument)
{
    set<AcousticGuitar>(i, s);
    if (auto* chordsTrack = dynamic_cast<ChordsInstrument*>(i)) chordsTrack->setGuitarSettings(chordsInstrument, s);
}

} // namespace instrumentsync
