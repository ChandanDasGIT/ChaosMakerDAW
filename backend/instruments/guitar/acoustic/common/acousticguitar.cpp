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
    constexpr int Pedal = 64;
    const bool hold = m_sustain.load(std::memory_order_relaxed);
    if (context.midi)
        for (auto& e : context.midi->events())
            if ((e.status & 0xF0) == 0xB0 && e.data1 == Pedal) {
                m_pedalIn = e.data2;
                if (hold) e.data2 = 127;                    // the held pedal stays down
            }
    const int want = hold ? 127 : m_pedalIn;
    if ((m_sampler->controller(Pedal) >= 64) != (want >= 64)) m_sampler->controlChange(Pedal, want);
    m_sampler->process(context);
}

void AcousticGuitar::setSettings(const acousticguitar::Settings& input)
{
    const auto settings = acousticguitar::sanitize(input);
    {
        std::lock_guard lock(m_mutex);
        if (settings == m_settings) return;
        m_sampler->setBendRange(float(settings.bendSemitones));
        m_sustain.store(settings.sustain, std::memory_order_relaxed);
        auto zonesAlike = settings;
        zonesAlike.bendSemitones = m_settings.bendSemitones;
        zonesAlike.sustain = m_settings.sustain;
        const bool zonesChange = !(zonesAlike == m_settings);   // the bend range and pedal need no new zones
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
