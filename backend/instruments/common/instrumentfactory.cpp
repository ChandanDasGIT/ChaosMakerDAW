#include "instruments/common/instrumentfactory.h"
#include "instruments/chords/chordsinstrument.h"
#include "instruments/drums/acoustic/drumkit.h"
#include "instruments/drums/electronic/electrodrums.h"
#include "instruments/harmonium/harmonium.h"
#include "instruments/piano/piano.h"
#include "instruments/synth/synth.h"
#include "instruments/guitar/bass/bassguitar.h"
#include "instruments/guitar/acoustic/steel/steelguitar.h"
#include "instruments/guitar/acoustic/nylon/nylonguitar.h"
#include "instruments/strings/strings.h"
#include "instruments/common/instrumentcatalog.h"
#include "instruments/common/testsynth.h"

std::shared_ptr<Processor> createInstrument(std::string_view typeId)
{
    if (typeId == "Harmonium") return std::make_shared<Harmonium>();
    if (typeId == "Drums") return std::make_shared<DrumKit>();
    if (typeId == "Electronic Drums") return std::make_shared<ElectroDrums>();
    if (typeId == "Piano") return std::make_shared<Piano>();
    if (typeId == "Chords") return std::make_shared<ChordsInstrument>();
    if (typeId == "Synth") return std::make_shared<Synth>();
    if (typeId == "Bass Guitar") return std::make_shared<BassGuitar>();
    if (typeId == "Acoustic Guitar") return steelguitar::create();
    if (typeId == "Nylon Guitar") return nylonguitar::create();
    if (typeId == "Strings") return std::make_shared<Strings>();
    // The other instrument types play through TestSynth until their real instruments exist.
    return std::make_shared<TestSynth>();
}
