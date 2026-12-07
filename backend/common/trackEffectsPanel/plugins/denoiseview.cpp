#include "common/trackEffectsPanel/plugins/denoiseview.h"

#include "common/trackEffectsPanel/plugins/denoise.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace denoiseview {

std::vector<double> frequencies()
{
    constexpr int Points = 160;
    std::vector<double> out;
    for (int i = 0; i < Points; ++i) out.push_back(20.0 * std::pow(1000.0, double(i) / double(Points - 1)));
    return out;
}

double displayRate(double rate) noexcept { return rate > 1000.0 ? rate : 48000.0; }

void Trail::take(const std::vector<std::shared_ptr<Denoise>>& processors, bool output)
{
    std::array<float, 4096> chunk{};
    for (const auto& processor : processors)
        for (std::size_t got; (got = output ? processor->readOutput(chunk) : processor->readInput(chunk)) > 0;) {
            m_history.insert(m_history.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(got));
            m_heard = true;
        }
    if (m_history.size() > std::size_t(Denoise::Size))
        m_history.erase(m_history.begin(), m_history.end() - Denoise::Size);
}

std::vector<double> Trail::update(std::span<const double> frequencies, double sampleRate, double elapsedSeconds)
{
    if (!m_heard || m_history.size() < std::size_t(Denoise::Size)) return {};
    const auto now = Denoise::curveDb(Denoise::learnProfile(m_history), frequencies, sampleRate);
    if (m_shown.size() != now.size()) m_shown = now;
    const double fall = FallDbPerSecond * std::max(0.0, elapsedSeconds);
    for (std::size_t i = 0; i < now.size(); ++i) m_shown[i] = std::max(now[i], m_shown[i] - fall);
    return m_shown;
}

} // namespace denoiseview
