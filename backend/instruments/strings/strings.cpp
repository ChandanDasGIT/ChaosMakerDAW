#include "instruments/strings/strings.h"

#include "instruments/common/sampler/sampler.h"

#include <cmath>

namespace {

constexpr float HalfPi = 1.5707963f;
constexpr double SmoothSeconds = 0.03;                     // mod wheel and expression glide

} // namespace

Strings::Strings(std::shared_ptr<strings::Library> library)
    : m_player(std::make_shared<strings::Player>()), m_library(std::move(library))
{
    m_gains.fill(0.0f);
    for (auto& pair : m_player->samplers)
        for (auto& sampler : pair) sampler->setBendRange(float(m_settings.bendSemitones));
    if (m_library) m_library->request(m_player, m_settings);
}

Strings::~Strings() = default;

void Strings::prepare(double sampleRate, int maxFrames)
{
    m_sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    for (auto& pair : m_player->samplers)
        for (auto& sampler : pair) sampler->prepare(sampleRate, maxFrames);
    m_midi.assign(std::size_t(strings::ArticulationCount), MidiBuffer{});
    m_left.assign(std::size_t(std::max(maxFrames, 1)), 0.0f);
    m_right.assign(std::size_t(std::max(maxFrames, 1)), 0.0f);
}

void Strings::reset() noexcept
{
    for (auto& pair : m_player->samplers)
        for (auto& sampler : pair) sampler->reset();
    m_switched = -1;
    m_mod = m_modTarget = 64.0f / 127.0f;
    m_expression = m_expressionTarget = 1.0f;
}

void Strings::process(ProcessContext& context) noexcept
{
    const int frames = context.audio.frames;
    if (frames <= 0 || m_midi.size() != std::size_t(strings::ArticulationCount)
        || std::size_t(frames) > m_left.size()) return;

    // A new articulation on the page wins over the last key switch.
    const unsigned generation = m_pageGeneration.load(std::memory_order_acquire);
    if (generation != m_seenGeneration) {
        m_seenGeneration = generation;
        m_switched = -1;
    }
    const bool keyswitches = m_keyswitches.load(std::memory_order_relaxed);
    const bool sustain = m_sustain.load(std::memory_order_relaxed);
    for (auto& pair : m_player->samplers)
        for (auto& sampler : pair) sampler->setNoteOnFadesReleased(sustain ? float(strings::SustainCutSeconds) : 0.0f);
    int current = m_switched >= 0 ? m_switched : m_pageArticulation.load(std::memory_order_relaxed);

    for (auto& buffer : m_midi) buffer.clear();
    if (context.midi) {
        for (const auto& e : context.midi->events()) {
            const int type = e.status & 0xF0;
            const bool noteOn = type == 0x90 && e.data2 > 0;
            const bool noteOff = type == 0x80 || (type == 0x90 && e.data2 == 0);
            const int switched = keyswitches && (noteOn || noteOff) ? strings::keyswitchArticulation(e.data1) : -1;
            if (switched >= 0) {
                if (noteOn) {
                    m_switched = current = switched;
                    m_player->wanted.fetch_or(1u << unsigned(switched), std::memory_order_relaxed);
                }
                continue;
            }
            if (type == 0xB0 && e.data1 == 1) m_modTarget = float(e.data2) / 127.0f;
            if (type == 0xB0 && e.data1 == 11) m_expressionTarget = float(e.data2) / 127.0f;
            // Sustain: a new key cuts the other articulations' tails too (its own sampler does so
            // at the note's moment).
            if (noteOn && sustain)
                for (int a = 0; a < strings::ArticulationCount; ++a)
                    if (a != current)
                        for (auto& sampler : m_player->samplers[std::size_t(a)]) sampler->fadeReleased(float(strings::SustainCutSeconds));
            if (noteOn) m_midi[std::size_t(current)].add(e);
            else for (auto& buffer : m_midi) buffer.add(e);
        }
    }

    const float glide = float(1.0 - std::exp(-double(frames) / (SmoothSeconds * m_sampleRate)));
    m_mod += (m_modTarget - m_mod) * glide;
    m_expression += (m_expressionTarget - m_expression) * glide;
    const bool modWheel = m_modWheel.load(std::memory_order_relaxed);

    float* scratch[2] = {m_left.data(), m_right.data()};
    for (int a = 0; a < strings::ArticulationCount; ++a) {
        const bool blend = modWheel && strings::isHeld(strings::Articulation(a));
        for (int role = 0; role < 2; ++role) {
            const float mix = blend ? (role == 0 ? std::cos(m_mod * HalfPi) : std::sin(m_mod * HalfPi))
                                    : (role == 0 ? 1.0f : 0.0f);
            const float target = mix * m_expression;
            float& last = m_gains[std::size_t(a * 2 + role)];
            const float from = last;
            last = target;

            auto& sampler = *m_player->samplers[std::size_t(a)][std::size_t(role)];
            std::fill_n(m_left.data(), frames, 0.0f);
            std::fill_n(m_right.data(), frames, 0.0f);
            ProcessContext part = context;
            part.audio = AudioView{scratch, 2, frames};
            part.midi = &m_midi[std::size_t(a)];
            sampler.process(part);
            if (sampler.activeVoices() == 0 && from == 0.0f && target == 0.0f) continue;

            const float step = (target - from) / float(frames);
            const auto& out = context.audio;
            for (int i = 0; i < frames; ++i) {
                const float g = from + step * float(i + 1);
                if (out.channelCount >= 2) {
                    out.channels[0][i] += m_left[std::size_t(i)] * g;
                    out.channels[1][i] += m_right[std::size_t(i)] * g;
                } else if (out.channelCount == 1) {
                    out.channels[0][i] += 0.5f * (m_left[std::size_t(i)] + m_right[std::size_t(i)]) * g;
                }
            }
        }
    }
}

void Strings::setSettings(const strings::Settings& input)
{
    const auto settings = strings::sanitize(input);
    {
        std::lock_guard lock(m_mutex);
        if (settings == m_settings) return;
        if (settings.articulation != m_settings.articulation) {
            m_pageArticulation.store(settings.articulation, std::memory_order_relaxed);
            m_pageGeneration.fetch_add(1, std::memory_order_release);
        }
        m_modWheel.store(settings.modWheel, std::memory_order_relaxed);
        m_keyswitches.store(settings.keyswitches, std::memory_order_relaxed);
        m_sustain.store(settings.sustain, std::memory_order_relaxed);
        for (auto& pair : m_player->samplers)
            for (auto& sampler : pair) sampler->setBendRange(float(settings.bendSemitones));
        m_settings = settings;
    }
    if (m_library) m_library->request(m_player, settings);
}

strings::Settings Strings::settings() const
{
    std::lock_guard lock(m_mutex);
    return m_settings;
}

strings::Articulation Strings::articulation() const noexcept
{
    return strings::Articulation(m_switched >= 0 ? m_switched : m_pageArticulation.load(std::memory_order_relaxed));
}

const Sampler& Strings::sampler(strings::Articulation articulation, int role) const noexcept
{
    return *m_player->samplers[std::size_t(articulation)][std::size_t(role == 1 ? 1 : 0)];
}
