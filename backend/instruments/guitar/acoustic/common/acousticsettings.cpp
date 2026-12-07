#include "common/core/valueformat.h"
#include "instruments/guitar/acoustic/common/acousticsettings.h"

#include <algorithm>
#include <cmath>

namespace acousticguitar {

namespace {

double clampOr(double value, double low, double high, double fallback) noexcept
{
    return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

} // namespace

Settings sanitize(const Settings& in) noexcept
{
    const Settings d;
    Settings s = in;
    s.volumeDb = clampOr(s.volumeDb, MinVolumeDb, MaxVolumeDb, d.volumeDb);
    s.brightness = clampOr(s.brightness, 0.0, 1.0, d.brightness);
    s.release = clampOr(s.release, 0.0, 1.0, d.release);
    s.dynamics = clampOr(s.dynamics, 0.0, 1.0, d.dynamics);
    s.bendSemitones = std::clamp(s.bendSemitones, 0, MaxBendSemitones);
    return s;
}

bool operator==(const Settings& a, const Settings& b) noexcept
{
    return a.volumeDb == b.volumeDb && a.brightness == b.brightness && a.release == b.release
        && a.dynamics == b.dynamics && a.bendSemitones == b.bendSemitones && a.sustain == b.sustain;
}

double releaseSeconds(double release) noexcept
{
    return 0.05 * std::pow(60.0, std::clamp(std::isfinite(release) ? release : DefaultRelease, 0.0, 1.0));
}

double dynamicsRangeDb(double dynamics) noexcept
{
    return -20.0 * std::clamp(std::isfinite(dynamics) ? dynamics : DefaultDynamics, 0.0, 1.0);
}

double brightnessCutoff(double brightness) noexcept
{
    if (!std::isfinite(brightness) || brightness >= 1.0) return 0.0;
    return 1000.0 * std::pow(20.0, std::max(brightness, 0.0));
}

} // namespace acousticguitar

std::string acousticguitar::releaseText(double release) { return valueformat::seconds(releaseSeconds(release)); }
