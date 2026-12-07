#include "common/core/valueformat.h"
#include "instruments/strings/stringssettings.h"

#include <algorithm>
#include <cmath>

namespace strings {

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
    s.attack = clampOr(s.attack, 0.0, 1.0, d.attack);
    s.release = clampOr(s.release, 0.0, 1.0, d.release);
    s.dynamics = clampOr(s.dynamics, 0.0, 1.0, d.dynamics);
    s.bendSemitones = std::clamp(s.bendSemitones, 0, MaxBendSemitones);
    s.sustainSeconds = clampOr(s.sustainSeconds, MinSustainSeconds, MaxSustainSeconds, d.sustainSeconds);
    if (s.articulation < 0 || s.articulation >= ArticulationCount) s.articulation = d.articulation;
    for (auto& section : s.sections) section.levelDb = clampOr(section.levelDb, MinSectionDb, MaxSectionDb, 0.0);
    return s;
}

bool operator==(const Settings& a, const Settings& b) noexcept
{
    for (int i = 0; i < SectionCount; ++i)
        if (a.sections[std::size_t(i)].on != b.sections[std::size_t(i)].on
            || a.sections[std::size_t(i)].levelDb != b.sections[std::size_t(i)].levelDb) return false;
    return a.volumeDb == b.volumeDb && a.brightness == b.brightness && a.attack == b.attack
        && a.release == b.release && a.dynamics == b.dynamics && a.articulation == b.articulation
        && a.modWheel == b.modWheel && a.keyswitches == b.keyswitches
        && a.sustain == b.sustain && a.sustainSeconds == b.sustainSeconds && a.bendSemitones == b.bendSemitones;
}

double attackSeconds(double attack) noexcept
{
    const double a = std::clamp(std::isfinite(attack) ? attack : 0.0, 0.0, 1.0);
    return 1.5 * a * a;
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

int keyswitchArticulation(int key) noexcept
{
    for (int a = 0; a < ArticulationCount; ++a)
        if (Keyswitches[a] == key) return a;
    return -1;
}

} // namespace strings

std::string strings::attackText(double attack)
{
    const double value = attackSeconds(attack);
    return value < 0.005 ? "As recorded" : valueformat::seconds(value);
}

std::string strings::releaseText(double release) { return valueformat::seconds(releaseSeconds(release)); }
