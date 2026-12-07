#pragma once

#include <memory>
#include <span>
#include <vector>

class Denoise;

// What the noise reduction page draws: the frequencies of its curves, and the live sound before
// and after the effect, measured like the learned noise; a curve rises at once and falls slowly.
namespace denoiseview {

constexpr int PollMs = 33;
std::vector<double> frequencies();                     // 160 points, 20 Hz .. 20 kHz
double displayRate(double sampleRate) noexcept;        // 48 kHz until a real one is known

class Trail {
public:
    static constexpr double FallDbPerSecond = 60.0;
    // Takes what the processors heard (their input, or their output).
    void take(const std::vector<std::shared_ptr<Denoise>>& processors, bool output);
    // The curve to show now; empty until a whole frame was heard.
    std::vector<double> update(std::span<const double> frequencies, double sampleRate, double elapsedSeconds);

private:
    std::vector<float> m_history;
    std::vector<double> m_shown;
    bool m_heard = false;
};

} // namespace denoiseview
