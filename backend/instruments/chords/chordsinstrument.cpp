#include "instruments/chords/chordsinstrument.h"

#include "instruments/guitar/acoustic/nylon/nylonguitar.h"
#include "instruments/guitar/acoustic/steel/steelguitar.h"
#include "instruments/common/sampler/sampler.h"

ChordsInstrument::ChordsInstrument(std::shared_ptr<piano::Library> library)
    : m_piano(std::make_shared<Piano>(std::move(library))),
      m_steel(std::make_shared<AcousticGuitar>(steelguitar::TypeId, steelguitar::library(), false, false)),
      m_nylon(std::make_shared<AcousticGuitar>(nylonguitar::TypeId, nylonguitar::library(), false, false))
{
}

void ChordsInstrument::prepare(double sampleRate, int maxFrames)
{
    m_player.prepare(sampleRate);
    m_piano->prepare(sampleRate, maxFrames);
    m_steel->prepare(sampleRate, maxFrames);
    m_nylon->prepare(sampleRate, maxFrames);
}

void ChordsInstrument::reset() noexcept
{
    m_player.reset();
    m_piano->reset();
    m_steel->reset();
    m_nylon->reset();
}

void ChordsInstrument::setInstrument(int instrument)
{
    if (instrument == chords::InstrumentSteel || instrument == chords::InstrumentNylon) guitar(instrument).load();
    m_player.setInstrument(instrument);
}

void ChordsInstrument::setGuitarSettings(int instrument, const acousticguitar::Settings& settings)
{
    if (instrument != chords::InstrumentSteel && instrument != chords::InstrumentNylon) return;
    auto noPedal = settings;
    noPedal.sustain = false;
    guitar(instrument).setSettings(noPedal);
    m_player.setGuitarSustain(instrument, settings.sustain);
}

bool ChordsInstrument::keepsRunning() const noexcept
{
    if (m_player.running()) return true;
    const Sampler& sampler = m_sounding == chords::InstrumentSteel ? m_steel->sampler()
                           : m_sounding == chords::InstrumentNylon ? m_nylon->sampler() : m_piano->sampler();
    return sampler.activeVoices() > 0;
}

AcousticGuitar& ChordsInstrument::guitar(int instrument) noexcept
{
    return instrument == chords::InstrumentNylon ? *m_nylon : *m_steel;
}

Processor& ChordsInstrument::playing(int instrument) noexcept
{
    if (instrument == chords::InstrumentSteel) return *m_steel;
    if (instrument == chords::InstrumentNylon) return *m_nylon;
    return *m_piano;
}

void ChordsInstrument::process(ProcessContext& context) noexcept
{
    m_player.process(context);
    // The player has taken the instrument for this block; the one before goes quiet.
    const int instrument = m_player.playingInstrument();
    if (instrument != m_sounding) {
        playing(m_sounding).reset();
        m_sounding = instrument;
    }
    playing(instrument).process(context);
}
