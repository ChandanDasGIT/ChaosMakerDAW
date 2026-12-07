#pragma once

#include "common/trackEffectsPanel/plugins/chaosEq/chaoseqsettings.h"
#include "common/trackEffectsPanel/plugins/chaosEq/spectrumanalyzer.h"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class ChaosEq;

// What the Chaos EQ page offers and how its edits change the settings: the choices and their
// titles, the value texts, each edit (nothing when it changes nothing or is refused), and the
// spectrum fed from the track's two EQ instances.
namespace chaoseq {

struct Choice {
    std::string_view id, title;
};
std::span<const Choice> shapeChoices();
std::span<const Choice> placementChoices();
std::span<const int> slopeChoices();                 // dB per octave
std::string_view shapeTitle(std::string_view id);    // "" when unknown

double displayRate(double sampleRate) noexcept;      // 48 kHz until a real one is known
double maxFrequency(double sampleRate) noexcept;     // below Nyquist

std::string frequencyText(double hz);                // "1.20 kHz", "85.0 Hz"; "" when not finite
std::string gainText(double db);                     // "+3.0 dB", "0.0 dB"
std::string qText(double q);                         // "0.71", "12.0"
std::string thresholdText(double db);                // "-20.0 dB"
std::string ratioText(double ratio);                 // "2.0:1"
std::string timeText(double ms);                     // "0.5 ms", "120 ms", "1.20 s"
// The linear phase switch's tooltip, with its delay at this rate.
std::string linearPhaseHint(double sampleRate);

std::optional<Settings> withOutputGain(const Settings& s, double db);
std::optional<Settings> withAutoGain(const Settings& s, bool on);
std::optional<Settings> withLinearPhase(const Settings& s, bool on);
struct NewBand {
    Settings settings;
    int slot = -1;
};
std::optional<NewBand> withNewBand(const Settings& s, double frequencyHz, double gainDb);   // a bell
std::optional<Settings> withoutBand(const Settings& s, int slot);
std::optional<Settings> withoutBands(const Settings& s);
// Any of these; unknown names or slopes refuse the whole change. Solo is exclusive.
struct BandChange {
    std::optional<double> frequency, gain, q;
    std::optional<std::string> shape, placement;
    std::optional<int> slope;
    std::optional<bool> bypass, solo;
    std::optional<bool> dynamic;
    std::optional<double> threshold, ratio, attack, release;
};
std::optional<Settings> withBandChange(const Settings& s, int slot, const BandChange& change);

// The spectrum: both instances (monitor, playback) are drained and the one with more new audio
// shown; without new audio, silence lets the display fall away; nothing while none ever came.
class SpectrumFeed {
public:
    static constexpr std::size_t ReadSamples = 16384;
    static constexpr int PollMs = 33;
    // True when the shown levels changed; levels() then holds them (empty: nothing to show).
    bool poll(const std::array<std::shared_ptr<ChaosEq>, 2>& processors, std::span<const double> frequencies,
              double elapsedSeconds, double sampleRate);
    void listen(const std::array<std::shared_ptr<ChaosEq>, 2>& processors, bool on);
    void setSampleRate(double rate) { m_analyzer.setSampleRate(rate); }
    void clear();
    const std::vector<double>& levels() const { return m_levels; }

private:
    SpectrumAnalyzer m_analyzer{4096};
    std::vector<float> m_buffer = std::vector<float>(ReadSamples);
    std::vector<double> m_levels;
    bool m_hadAudio = false;
};

} // namespace chaoseq
