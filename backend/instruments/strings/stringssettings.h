#pragma once
#include <string>

#include <array>

// Everything the user sets on one Strings track. Plain data: the track keeps one copy and the
// engine's Strings instrument receives it through Strings::setSettings().
namespace strings {

// The sections, low to high in the page's order; the solo violin is off at first.
enum class Section { Violins, Violas, Cellos, Basses, SoloViolin };
constexpr int SectionCount = 5;

// How the strings are played. Sustain and tremolo hold while the key is down (and loop); the
// short ones play their recording to the end whatever the key does.
enum class Articulation { Sustain, Spiccato, Pizzicato, Tremolo };
constexpr int ArticulationCount = 4;

constexpr bool isHeld(Articulation a) noexcept { return a == Articulation::Sustain || a == Articulation::Tremolo; }

constexpr double MinVolumeDb = -24.0, MaxVolumeDb = 12.0;
constexpr double MinSectionDb = -24.0, MaxSectionDb = 6.0;
constexpr double DefaultRelease = 0.5;
constexpr double DefaultDynamics = 0.5;
// Sustain: a let-go held note dies away over this long, unless another key is pressed first.
constexpr double MinSustainSeconds = 1.0, MaxSustainSeconds = 15.0, DefaultSustainSeconds = 4.0;
constexpr double SustainCutSeconds = 0.3;
constexpr int MaxBendSemitones = 12;
constexpr int DefaultBendSemitones = 2;  // how fast the dying notes go when a new key is pressed

// Below the lowest bass note (E1): C0 sustain, D0 spiccato, E0 pizzicato, F0 tremolo.
constexpr int Keyswitches[ArticulationCount] = {12, 14, 16, 17};

struct SectionSettings {
    bool on = true;
    double levelDb = 0.0;
};

struct Settings {
    double volumeDb = 0.0;
    double brightness = 1.0;              // 0..1: 1 as recorded, lower is darker (a low-pass)
    double attack = 0.0;                  // 0..1: a slower bow, 0 to 1.5 s (held notes)
    double release = DefaultRelease;      // 0..1: how long a let-go held note fades, 0.05 s to 3 s
    double dynamics = DefaultDynamics;    // 0..1: how much quieter soft playing is, 0 to 20 dB
    int articulation = 0;                 // an Articulation
    bool modWheel = false;                // held notes: the mod wheel (CC 1) blends soft and loud
    bool keyswitches = true;              // C0 / D0 / E0 / F0 change the articulation
    bool sustain = false;                 // held notes ring on after release (sustainSeconds)
    double sustainSeconds = DefaultSustainSeconds;
    int bendSemitones = DefaultBendSemitones;   // the pitch wheel's reach either way; 0 ignores it
    std::array<SectionSettings, SectionCount> sections{{{}, {}, {}, {}, {false, 0.0}}};
};

// Every value in range; non-finite numbers fall back to the defaults.
Settings sanitize(const Settings& settings) noexcept;
bool operator==(const Settings&, const Settings&) noexcept;

double attackSeconds(double attack) noexcept;
double releaseSeconds(double release) noexcept;
std::string attackText(double attack);     // "As recorded" for the samples' own attack, else seconds
std::string releaseText(double release);
// Level at velocity 1 against velocity 127, in dB (0 or less).
double dynamicsRangeDb(double dynamics) noexcept;
// The low-pass cutoff for a brightness, in Hz; 0 for none (brightness 1: as recorded).
double brightnessCutoff(double brightness) noexcept;
// The articulation a key switches to, or -1 when it is not a key switch.
int keyswitchArticulation(int key) noexcept;

} // namespace strings
