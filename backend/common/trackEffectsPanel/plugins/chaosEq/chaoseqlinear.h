#pragma once

#include "common/dsp/fft.h"
#include "common/trackEffectsPanel/plugins/chaosEq/chaoseqsettings.h"

#include <array>
#include <atomic>
#include <complex>
#include <cstdint>
#include <mutex>
#include <vector>

// Chaos EQ's linear phase mode: the bands' combined response (magnitude only, so every frequency
// is delayed alike and nothing is smeared in time) as a 4096-tap FIR, run by partitioned FFT
// convolution. Stereo, left / right and mid / side placements make a 2 x 2 filter (left and right
// in, left and right out). Dynamic bands are left out: they change all the time, so they keep
// their usual filters, after this one.
//
// The output is Latency samples late. Low, narrow bands are smoothed: the FIR resolves about 12 Hz
// at 48 kHz.
namespace chaoseq {

class LinearPhase {
public:
    static constexpr int Hop = 1024;
    static constexpr int Taps = 4096;
    static constexpr int Partitions = Taps / Hop;
    static constexpr int Bins = Hop + 1;
    static constexpr int Latency = Hop + Taps / 2;

    LinearPhase();

    // Any thread but the audio thread: builds the filter for these settings; the audio thread
    // crossfades to it over one hop.
    void design(const Settings& settings, double sampleRate);

    // Audio thread. reset() forgets the signal (not the filter). right is null for mono.
    void reset() noexcept;
    void process(double* left, double* right, int frames) noexcept;
    // Delays a signal by Latency, to line it up with process()'s output (solo uses it).
    void delay(double* left, double* right, int frames) noexcept;

    // The combined zero-phase response at one frequency, as process() applies it:
    // {left from left, left from right, right from left, right from right, mono}.
    static std::array<double, 5> response(const Settings& settings, double frequencyHz, double sampleRate) noexcept;

private:
    enum { LL, LR, RL, RR, Mono, Responses };
    using Complex = std::complex<double>;
    struct Kernel {
        std::vector<Complex> bins;   // [response][partition][bin]
        const Complex* at(int response, int partition) const noexcept
        {
            return bins.data() + (std::size_t(response) * Partitions + std::size_t(partition)) * Bins;
        }
    };

    void runHop() noexcept;
    void convolve(const Kernel& kernel, bool mono, std::array<std::vector<double>, 2>& out) noexcept;
    void adopt() noexcept;

    // Four slots: the audio thread may be using two (crossfading), one may wait to be taken, and
    // one is free to write. m_slots packs the waiting slot + 1 (low 4 bits) and the in-use mask.
    std::array<Kernel, 4> m_kernels;
    std::atomic<std::uint32_t> m_slots{0};
    std::mutex m_designing;
    Fft m_designFft{Taps};
    Fft m_fft{2 * Hop};

    int m_current = -1, m_previous = -1;
    bool m_mono = false;
    std::array<std::vector<double>, 2> m_input;    // previous hop then this hop
    std::array<std::vector<double>, 2> m_output;   // the hop being played out
    std::array<std::vector<double>, 2> m_faded;    // the old filter's output while crossfading
    std::vector<Complex> m_history;                // input spectra: [partition][channel][bin]
    std::vector<Complex> m_scratch;
    int m_head = 0;
    int m_position = 0;
    std::array<std::vector<double>, 2> m_delay;
    int m_delayPosition = 0;
};

} // namespace chaoseq
