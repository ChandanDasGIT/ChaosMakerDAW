#include "instruments/guitar/acoustic/common/acousticguitar.h"

#include "instruments/common/sampler/sampler.h"

AcousticGuitar::AcousticGuitar(std::string typeId, std::shared_ptr<acousticguitar::Library> library,
                               bool stringGroups, bool loadNow)
    : m_typeId(std::move(typeId)), m_sampler(std::make_shared<Sampler>()), m_library(std::move(library)),
      m_stringGroups(stringGroups)
{
    m_sampler->setPolyphony(Polyphony);
    m_sampler->setBendRange(float(m_settings.bendSemitones));
    if (loadNow) load();
}

void AcousticGuitar::load()
{
    acousticguitar::Settings settings;
    {
        std::lock_guard lock(m_mutex);
        if (m_loading || !m_library) return;
        m_loading = true;
        settings = m_settings;
    }
    m_library->request(m_sampler, settings, m_stringGroups);
}

AcousticGuitar::~AcousticGuitar() = default;

void AcousticGuitar::prepare(double sampleRate, int maxFrames)
{
    m_sampler->prepare(sampleRate, maxFrames);
}

void AcousticGuitar::reset() noexcept
{
    m_sampler->reset();
}

void AcousticGuitar::process(ProcessContext& context) noexcept
{
    m_sampler->process(context);
}

void AcousticGuitar::setSettings(const acousticguitar::Settings& input)
{
    const auto settings = acousticguitar::sanitize(input);
    {
        std::lock_guard lock(m_mutex);
        if (settings == m_settings) return;
        m_sampler->setBendRange(float(settings.bendSemitones));
        auto zonesAlike = settings;
        zonesAlike.bendSemitones = m_settings.bendSemitones;
        const bool zonesChange = !(zonesAlike == m_settings);   // the bend range needs no new zones
        m_settings = settings;
        if (!zonesChange) return;
        if (!m_loading) return;                            // load() takes them
    }
    if (m_library) m_library->request(m_sampler, settings, m_stringGroups);
}

acousticguitar::Settings AcousticGuitar::settings() const
{
    std::lock_guard lock(m_mutex);
    return m_settings;
}
