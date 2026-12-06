#include "instruments/guitar/acoustic/common/acousticguitar.h"

#include "instruments/common/sampler/sampler.h"

AcousticGuitar::AcousticGuitar(std::string typeId, std::shared_ptr<acousticguitar::Library> library)
    : m_typeId(std::move(typeId)), m_sampler(std::make_shared<Sampler>()), m_library(std::move(library))
{
    m_sampler->setPolyphony(Polyphony);
    if (m_library) m_library->request(m_sampler, m_settings);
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
        m_settings = settings;
    }
    if (m_library) m_library->request(m_sampler, settings);
}

acousticguitar::Settings AcousticGuitar::settings() const
{
    std::lock_guard lock(m_mutex);
    return m_settings;
}
