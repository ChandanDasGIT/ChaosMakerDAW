#pragma once
#include <string>

// Everything the user sets on one sampled acoustic guitar (the steel-string and the nylon-string
// guitar have the same controls). Plain data: the track keeps one copy and the engine's
// AcousticGuitar receives it through AcousticGuitar::setSettings().
namespace acousticguitar {

constexpr double MinVolumeDb = -24.0, MaxVolumeDb = 12.0;
constexpr double DefaultRelease = 0.5;
constexpr double DefaultDynamics = 0.5;
constexpr int MaxBendSemitones = 12;
constexpr int DefaultBendSemitones = 2;

struct Settings {
    double volumeDb = 0.0;
    double brightness = 1.0;              // 0..1: 1 as recorded, lower is darker (a low-pass)
    double release = DefaultRelease;      // 0..1: how long a let-go note rings, 0.05 s to 3 s
    double dynamics = DefaultDynamics;    // 0..1: how much quieter soft playing is, 0 to 20 dB
    int bendSemitones = DefaultBendSemitones;   // the pitch wheel's reach either way; 0 ignores it
    // Let the strings ring: a held sustain pedal on a guitar track; on a Chords track the last
    // chord rings on when autoplay stops (while it plays, strings still stop each other).
    bool sustain = false;
};

// Every value in range; non-finite numbers fall back to the defaults.
Settings sanitize(const Settings& settings) noexcept;
bool operator==(const Settings&, const Settings&) noexcept;

double releaseSeconds(double release) noexcept;
std::string releaseText(double release);   // "0.80 s", "1.5 s"
// Level at velocity 1 against velocity 127, in dB (0 or less).
double dynamicsRangeDb(double dynamics) noexcept;
// The low-pass cutoff for a brightness, in Hz; 0 for none (brightness 1: as recorded).
double brightnessCutoff(double brightness) noexcept;

} // namespace acousticguitar
