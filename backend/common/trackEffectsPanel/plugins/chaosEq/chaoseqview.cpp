#include "common/trackEffectsPanel/plugins/chaosEq/chaoseqview.h"

#include "common/trackEffectsPanel/plugins/chaosEq/chaoseq.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace chaoseq {

namespace {
constexpr Choice Shapes[] = {
    {"bell", "Bell"},          {"lowShelf", "Low Shelf"}, {"highShelf", "High Shelf"},
    {"lowCut", "Low Cut"},     {"highCut", "High Cut"},   {"notch", "Notch"},
    {"bandPass", "Band Pass"}, {"tiltShelf", "Tilt Shelf"},
};
constexpr Choice Placements[] = {
    {"stereo", "Stereo"}, {"left", "Left"}, {"right", "Right"}, {"mid", "Mid"}, {"side", "Side"},
};
constexpr int Slopes[] = {6, 12, 24, 48};

std::string fixed(double v, int decimals)
{
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.*f", decimals, v);
    return buffer;
}
} // namespace

std::span<const Choice> shapeChoices() { return Shapes; }
std::span<const Choice> placementChoices() { return Placements; }
std::span<const int> slopeChoices() { return Slopes; }
std::string_view shapeTitle(std::string_view id)
{
    for (const auto& c : Shapes) if (c.id == id) return c.title;
    return {};
}

double displayRate(double rate) noexcept { return std::isfinite(rate) && rate > 1000.0 ? rate : 48000.0; }
double maxFrequency(double rate) noexcept { return std::min(eqband::MaxFrequencyHz, displayRate(rate) * 0.49); }

std::string frequencyText(double hz)
{
    if (!std::isfinite(hz)) return {};
    if (hz >= 1000.0) return fixed(hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz";
    return fixed(hz, hz >= 100.0 ? 0 : 1) + " Hz";
}

std::string gainText(double db)
{
    if (!std::isfinite(db)) return {};
    const double rounded = std::round(db * 10.0) / 10.0;
    return (rounded > 0.0 ? "+" : "") + fixed(rounded == 0.0 ? 0.0 : rounded, 1) + " dB";
}

std::string qText(double q)
{
    if (!std::isfinite(q)) return {};
    return fixed(q, q >= 10.0 ? 1 : 2);
}

std::string thresholdText(double db)
{
    if (!std::isfinite(db)) return {};
    const double rounded = std::round(db * 10.0) / 10.0;
    return fixed(rounded == 0.0 ? 0.0 : rounded, 1) + " dB";
}

std::string ratioText(double ratio)
{
    if (!std::isfinite(ratio)) return {};
    return fixed(ratio, 1) + ":1";
}

std::string timeText(double ms)
{
    if (!std::isfinite(ms)) return {};
    if (ms >= 1000.0) return fixed(ms / 1000.0, 2) + " s";
    return fixed(ms, ms >= 10.0 ? 0 : 1) + " ms";
}

std::string linearPhaseHint(double sampleRate)
{
    const double ms = 1000.0 * LinearPhase::Latency / displayRate(sampleRate);
    return "No phase shift between frequencies; delays this track by " + fixed(ms, 0)
         + " ms, lined up on playback (live input is heard late)";
}

std::optional<Settings> withOutputGain(const Settings& s, double db)
{
    if (!std::isfinite(db)) return std::nullopt;
    auto next = s;
    next.outputGainDb = std::clamp(db, MinOutputDb, MaxOutputDb);
    if (next.outputGainDb == s.outputGainDb) return std::nullopt;
    return next;
}

std::optional<Settings> withAutoGain(const Settings& s, bool on)
{
    if (on == s.autoGain) return std::nullopt;
    auto next = s;
    next.autoGain = on;
    return next;
}

std::optional<Settings> withLinearPhase(const Settings& s, bool on)
{
    if (on == s.linearPhase) return std::nullopt;
    auto next = s;
    next.linearPhase = on;
    return next;
}

std::optional<NewBand> withNewBand(const Settings& s, double frequencyHz, double gainDb)
{
    if (!std::isfinite(frequencyHz) || !std::isfinite(gainDb)) return std::nullopt;
    const int slot = firstFreeBand(s);
    if (slot < 0) return std::nullopt;
    NewBand out{s, slot};
    auto& band = out.settings.bands[std::size_t(slot)];
    band = Band{};
    band.inUse = true;
    band.filter.shape = eqband::Shape::Bell;
    band.filter.frequencyHz = frequencyHz;
    band.filter.gainDb = gainDb;
    band.filter.q = 1.0;
    return out;
}

namespace {
bool usedSlot(const Settings& s, int slot) { return slot >= 0 && slot < MaxBands && s.bands[std::size_t(slot)].inUse; }
} // namespace

std::optional<Settings> withoutBand(const Settings& s, int slot)
{
    if (!usedSlot(s, slot)) return std::nullopt;
    auto next = s;
    next.bands[std::size_t(slot)] = Band{};
    return next;
}

std::optional<Settings> withoutBands(const Settings& s)
{
    if (bandsInUse(s) == 0) return std::nullopt;
    auto next = s;
    for (auto& band : next.bands) band = Band{};
    return next;
}

std::optional<Settings> withBandChange(const Settings& s, int slot, const BandChange& c)
{
    if (!usedSlot(s, slot)) return std::nullopt;
    auto next = s;
    auto& band = next.bands[std::size_t(slot)];
    for (const auto& [value, out] : {std::pair{c.frequency, &band.filter.frequencyHz}, std::pair{c.gain, &band.filter.gainDb},
                                     std::pair{c.q, &band.filter.q}, std::pair{c.threshold, &band.dynamics.thresholdDb},
                                     std::pair{c.ratio, &band.dynamics.ratio}, std::pair{c.attack, &band.dynamics.attackMs},
                                     std::pair{c.release, &band.dynamics.releaseMs}}) {
        if (!value) continue;
        if (!std::isfinite(*value)) return std::nullopt;
        *out = *value;
    }
    if (c.shape && !shapeFromName(*c.shape, band.filter.shape)) return std::nullopt;
    if (c.placement && !placementFromName(*c.placement, band.placement)) return std::nullopt;
    if (c.slope && !slopeFromDbPerOctave(*c.slope, band.filter.slope)) return std::nullopt;
    if (c.bypass) band.bypassed = *c.bypass;
    if (c.dynamic) band.dynamics.on = *c.dynamic;
    if (c.solo) {
        band.solo = *c.solo;
        if (band.solo)
            for (int other = 0; other < MaxBands; ++other)
                if (other != slot) next.bands[std::size_t(other)].solo = false;
    }
    return next;
}

void SpectrumFeed::listen(const std::array<std::shared_ptr<ChaosEq>, 2>& processors, bool on)
{
    for (const auto& processor : processors)
        if (processor) processor->setAnalyzerListening(on);
}

void SpectrumFeed::clear()
{
    m_analyzer.clear();
    m_levels.clear();
}

bool SpectrumFeed::poll(const std::array<std::shared_ptr<ChaosEq>, 2>& processors, std::span<const double> frequencies,
                        double elapsedSeconds, double sampleRate)
{
    std::size_t best = 0;
    std::vector<float> chosen;
    for (const auto& processor : processors) {
        if (!processor) continue;
        processor->setAnalyzerListening(true);
        const std::size_t got = processor->readAnalyzer(m_buffer);
        if (got > best) {
            best = got;
            chosen.assign(m_buffer.begin(), m_buffer.begin() + std::ptrdiff_t(got));
        }
    }
    if (best > 0) {
        m_analyzer.push(chosen);
        m_hadAudio = true;
    } else if (!m_hadAudio) {
        return false;
    } else {
        const std::size_t quiet = std::size_t(std::max(0.0, elapsedSeconds) * sampleRate);
        m_analyzer.push(std::vector<float>(std::min<std::size_t>(quiet, ReadSamples), 0.0f));
    }
    const auto& levels = m_analyzer.update(frequencies, elapsedSeconds);
    if (std::all_of(levels.begin(), levels.end(), [](double v) { return v <= SpectrumAnalyzer::FloorDb; })) {
        m_hadAudio = false;
        if (m_levels.empty()) return false;
        m_levels.clear();
        return true;
    }
    m_levels = levels;
    return true;
}

} // namespace chaoseq
