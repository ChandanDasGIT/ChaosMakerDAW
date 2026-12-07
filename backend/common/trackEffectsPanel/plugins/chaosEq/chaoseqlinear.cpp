#include "chaoseqlinear.h"

#include <algorithm>
#include <cmath>

namespace chaoseq {
namespace {

constexpr double pi = 3.14159265358979323846;

struct BandResponse {
    eqband::Design design;
    Placement placement;
};

std::vector<BandResponse> staticBands(const Settings& settings, double rate)
{
    std::vector<BandResponse> out;
    for (const auto& band : settings.bands) {
        if (!band.inUse || band.bypassed || dynamicsApply(band)) continue;
        auto filter = band.filter;
        filter.frequencyHz = std::min(filter.frequencyHz, rate * 0.49);
        out.push_back({eqband::design(filter, rate, eqband::Bells::Matched), band.placement});
    }
    return out;
}

// The bands in slot order, each a 2 x 2 matrix on (left, right): stereo and left / right scale
// the channels, mid / side scale (L + R) / 2 or (L - R) / 2 and leave the other.
std::array<double, 5> combined(const std::vector<BandResponse>& bands, double hz, double rate)
{
    double m00 = 1.0, m01 = 0.0, m10 = 0.0, m11 = 1.0, mono = 1.0;
    for (const auto& band : bands) {
        double g = std::pow(10.0, eqband::magnitudeDb(band.design, std::max(hz, 1e-3), rate) / 20.0);
        if (!std::isfinite(g)) g = 0.0;
        double a = 1.0, b = 0.0, c = 0.0, d = 1.0;
        switch (band.placement) {
        case Placement::Stereo: a = d = g; break;
        case Placement::Left: a = g; break;
        case Placement::Right: d = g; break;
        case Placement::Mid: a = d = (g + 1.0) / 2.0; b = c = (g - 1.0) / 2.0; break;
        case Placement::Side: a = d = (1.0 + g) / 2.0; b = c = (1.0 - g) / 2.0; break;
        }
        const double n00 = a * m00 + b * m10, n01 = a * m01 + b * m11;
        const double n10 = c * m00 + d * m10, n11 = c * m01 + d * m11;
        m00 = n00; m01 = n01; m10 = n10; m11 = n11;
        // Mono has one channel: stereo, left and mid bands change it; right and side do not.
        if (band.placement == Placement::Stereo || band.placement == Placement::Left || band.placement == Placement::Mid)
            mono *= g;
    }
    return {m00, m01, m10, m11, mono};
}

} // namespace

LinearPhase::LinearPhase()
{
    for (auto& channel : m_input) channel.assign(2 * Hop, 0.0);
    for (auto& channel : m_output) channel.assign(Hop, 0.0);
    for (auto& channel : m_faded) channel.assign(Hop, 0.0);
    for (auto& channel : m_delay) channel.assign(Latency, 0.0);
    m_history.assign(std::size_t(Partitions) * 2 * Bins, Complex{});
    m_scratch.assign(2 * Hop, Complex{});
}

std::array<double, 5> LinearPhase::response(const Settings& settings, double frequencyHz, double sampleRate) noexcept
{
    return combined(staticBands(settings, sampleRate), frequencyHz, sampleRate);
}

void LinearPhase::design(const Settings& settings, double rate)
{
    const std::lock_guard lock(m_designing);
    const std::uint32_t state = m_slots.load(std::memory_order_acquire);
    const std::uint32_t taken = (state >> 4) | ((state & 0xF) ? 1u << ((state & 0xF) - 1) : 0u);
    int slot = 0;
    while (taken & (1u << slot)) ++slot;   // at most three of the four are taken
    Kernel& kernel = m_kernels[std::size_t(slot)];
    kernel.bins.assign(std::size_t(Responses) * Partitions * Bins, Complex{});

    const auto bands = staticBands(settings, rate);
    std::array<std::vector<double>, Responses> wanted;
    for (auto& w : wanted) w.assign(Taps / 2 + 1, 1.0);
    for (int k = 0; k <= Taps / 2; ++k) {
        const auto r = combined(bands, double(k) * rate / Taps, rate);
        for (int i = 0; i < Responses; ++i) wanted[std::size_t(i)][std::size_t(k)] = r[std::size_t(i)];
    }
    std::vector<Complex> spectrum(Taps), part(2 * Hop);
    for (int i = 0; i < Responses; ++i) {
        // Zero phase (a real, even spectrum), turned into taps centred on Taps / 2 under a Hann window.
        for (int k = 0; k <= Taps / 2; ++k) {
            spectrum[std::size_t(k)] = wanted[std::size_t(i)][std::size_t(k)];
            if (k > 0 && k < Taps / 2) spectrum[std::size_t(Taps - k)] = wanted[std::size_t(i)][std::size_t(k)];
        }
        m_designFft.inverse(spectrum.data());
        std::vector<double> taps(Taps);
        for (int n = 0; n < Taps; ++n) {
            const double window = 0.5 - 0.5 * std::cos(2.0 * pi * n / Taps);
            taps[std::size_t(n)] = spectrum[std::size_t((n + Taps / 2) % Taps)].real() * window;
        }
        for (int p = 0; p < Partitions; ++p) {
            for (int n = 0; n < 2 * Hop; ++n) part[std::size_t(n)] = n < Hop ? taps[std::size_t(p * Hop + n)] : 0.0;
            m_fft.forward(part.data());   // const and allocation free: safe beside the audio thread
            std::copy(part.begin(), part.begin() + Bins, kernel.bins.begin() + std::ptrdiff_t((std::size_t(i) * Partitions + std::size_t(p)) * Bins));
        }
    }

    std::uint32_t expected = m_slots.load(std::memory_order_acquire);
    while (!m_slots.compare_exchange_weak(expected, (expected & ~0xFu) | std::uint32_t(slot + 1),
                                          std::memory_order_acq_rel, std::memory_order_acquire)) {}
}

void LinearPhase::reset() noexcept
{
    for (auto& channel : m_input) std::fill(channel.begin(), channel.end(), 0.0);
    for (auto& channel : m_output) std::fill(channel.begin(), channel.end(), 0.0);
    for (auto& channel : m_delay) std::fill(channel.begin(), channel.end(), 0.0);
    std::fill(m_history.begin(), m_history.end(), Complex{});
    m_position = 0;
    m_delayPosition = 0;
    m_head = 0;
}

void LinearPhase::adopt() noexcept
{
    std::uint32_t state = m_slots.load(std::memory_order_acquire);
    for (;;) {
        const int waiting = int(state & 0xF) - 1;
        const int current = waiting >= 0 ? waiting : m_current;
        const int previous = waiting >= 0 ? m_current : -1;   // a crossfade lasts one hop
        const std::uint32_t mask = (current >= 0 ? 1u << current : 0u) | (previous >= 0 ? 1u << previous : 0u);
        const std::uint32_t next = (mask << 4) | (waiting >= 0 ? 0u : (state & 0xF));
        if (m_slots.compare_exchange_weak(state, next, std::memory_order_acq_rel, std::memory_order_acquire)) {
            m_current = current;
            m_previous = previous;
            return;
        }
    }
}

void LinearPhase::process(double* left, double* right, int frames) noexcept
{
    m_mono = right == nullptr;
    for (int i = 0; i < frames; ++i) {
        m_input[0][std::size_t(Hop + m_position)] = left[i];
        m_input[1][std::size_t(Hop + m_position)] = right ? right[i] : 0.0;
        left[i] = m_output[0][std::size_t(m_position)];
        if (right) right[i] = m_output[1][std::size_t(m_position)];
        if (++m_position == Hop) {
            runHop();
            m_position = 0;
        }
    }
}

void LinearPhase::delay(double* left, double* right, int frames) noexcept
{
    for (int i = 0; i < frames; ++i) {
        const auto at = std::size_t(m_delayPosition);
        std::swap(left[i], m_delay[0][at]);
        if (right) std::swap(right[i], m_delay[1][at]);
        m_delayPosition = (m_delayPosition + 1) % Latency;
    }
}

void LinearPhase::runHop() noexcept
{
    adopt();
    for (int n = 0; n < 2 * Hop; ++n) m_scratch[std::size_t(n)] = Complex(m_input[0][std::size_t(n)], m_input[1][std::size_t(n)]);
    m_fft.forward(m_scratch.data());
    m_head = (m_head + 1) % Partitions;
    Complex* left = m_history.data() + std::size_t(m_head) * 2 * Bins;
    Complex* right = left + Bins;
    for (int k = 0; k < Bins; ++k) {
        // Two real signals in one transform: left is the even part, right the odd part.
        const Complex z = m_scratch[std::size_t(k)], mirror = std::conj(m_scratch[std::size_t((2 * Hop - k) % (2 * Hop))]);
        left[k] = 0.5 * (z + mirror);
        right[k] = Complex(0.0, -0.5) * (z - mirror);
    }
    for (auto& channel : m_input) std::copy(channel.begin() + Hop, channel.end(), channel.begin());

    if (m_current < 0) {
        for (auto& channel : m_output) std::fill(channel.begin(), channel.end(), 0.0);
        return;
    }
    convolve(m_kernels[std::size_t(m_current)], m_mono, m_output);
    if (m_previous >= 0) {
        convolve(m_kernels[std::size_t(m_previous)], m_mono, m_faded);
        for (int c = 0; c < 2; ++c)
            for (int n = 0; n < Hop; ++n) {
                const double w = double(n + 1) / Hop;
                m_output[std::size_t(c)][std::size_t(n)] = m_faded[std::size_t(c)][std::size_t(n)] * (1.0 - w)
                                                         + m_output[std::size_t(c)][std::size_t(n)] * w;
            }
    }
}

void LinearPhase::convolve(const Kernel& kernel, bool mono, std::array<std::vector<double>, 2>& out) noexcept
{
    const int n = 2 * Hop;
    for (int k = 0; k < Bins; ++k) {
        Complex yl{}, yr{};
        for (int p = 0; p < Partitions; ++p) {
            const Complex* x = m_history.data() + std::size_t((m_head - p + Partitions) % Partitions) * 2 * Bins;
            const Complex xl = x[k], xr = x[Bins + k];
            if (mono) {
                yl += kernel.at(Mono, p)[k] * xl;
            } else {
                yl += kernel.at(LL, p)[k] * xl + kernel.at(LR, p)[k] * xr;
                yr += kernel.at(RL, p)[k] * xl + kernel.at(RR, p)[k] * xr;
            }
        }
        const Complex i(0.0, 1.0);
        m_scratch[std::size_t(k)] = yl + i * yr;
        if (k > 0 && k < Hop) m_scratch[std::size_t(n - k)] = std::conj(yl) + i * std::conj(yr);
    }
    m_fft.inverse(m_scratch.data());
    for (int t = 0; t < Hop; ++t) {
        out[0][std::size_t(t)] = m_scratch[std::size_t(Hop + t)].real();
        out[1][std::size_t(t)] = m_scratch[std::size_t(Hop + t)].imag();
    }
}

} // namespace chaoseq
