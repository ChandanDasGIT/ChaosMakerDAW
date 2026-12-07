#pragma once

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The mixing plugins any track can add (restMap G7: compressor, de-esser, reverb, Chaos Verb).
// Each one is described here once: its controls, their ranges and defaults, and the card each
// sits on in its FX page. Saving, the processors and the page all read this list.
namespace mixfx {

inline constexpr std::string_view Compressor = "compressor";
inline constexpr std::string_view DeEsser = "deesser";
inline constexpr std::string_view Reverb = "reverb";
inline constexpr std::string_view ChaosVerb = "chaosverb";
inline constexpr std::string_view Delay = "delay";
inline constexpr std::string_view Limiter = "limiter";
inline constexpr std::string_view Saturation = "saturation";
inline constexpr std::string_view Gate = "gate";
// Noise reduction (restMap G13): learns the noise from a time selection, then turns it down.
inline constexpr std::string_view Denoise = "denoise";
// Its learned noise: one level per frequency bin of a 2048-point FFT (DenoiseBins values).
inline constexpr int DenoiseBins = 1025;
// Pitch monitor (restMap G18): passes the sound through and shows its pitch against a key.
inline constexpr std::string_view PitchMonitor = "pitchmonitor";

enum class ControlKind {
    Slider,   // a value between min and max
    Choice,   // an index into choices (min 0, max choices.size() - 1)
    Switch,   // 0 off, 1 on
};

struct Control {
    std::string_view id;
    std::string_view name;
    ControlKind kind = ControlKind::Slider;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    std::string_view unit;                       // "dB", "ms", "Hz", "%", ":1"
    std::span<const std::string_view> choices;   // Choice only
    std::string_view card;                       // the card it sits on in the page
};

struct Spec {
    std::string_view type;
    std::string_view title;
    std::span<const Control> controls;
    bool meter = false;   // turns the track down: its page shows a gain-reduction meter
};

std::span<const Spec> all();
// The plugins that can listen to another track (a sidechain): the compressor and the gate.
bool takesKey(std::string_view type) noexcept;
const Spec* find(std::string_view type);
const Control* findControl(const Spec& spec, std::string_view id);

// One plugin's settings on a track: its controls' values by id, and whether it is bypassed.
struct Settings {
    bool bypassed = false;
    std::map<std::string, float, std::less<>> values;
    // Noise reduction only (restMap G13): the learned noise level per bin; empty = none yet.
    std::vector<float> profile;
    // The compressor and the gate: the track whose sound their detector hears
    // instead of their own input (a sidechain key); 0 for none.
    int keyTrack = 0;
    bool operator==(const Settings&) const = default;
};

// Every control at its default, not bypassed. Empty for an unknown type.
Settings defaults(std::string_view type);
// The settings made valid for the type: unknown ids dropped, missing ones at their default,
// nonfinite values at their default, values clamped, choices and switches rounded to a whole
// index. A noise profile is kept only for noise reduction, with DenoiseBins finite levels >= 0.
Settings sanitize(std::string_view type, const Settings& settings);
// A control's value from settings (its default when missing; 0 for an unknown control).
float value(const Spec& spec, const Settings& settings, std::string_view id);

// What a page shows and how it edits: the kind's name ("slider", "choice", "switch"), a value
// as text with its unit ("2.40 kHz", "−3.0 dB", "On"), the step a slider moves by, a setting
// changed (nothing for an unknown control, a value that is not a number, or no change), and
// whether a gain-reduction reading moved enough to show.
std::string_view kindName(ControlKind kind);
struct Card {
    std::string_view title;
    std::vector<const Control*> controls;
};
std::vector<Card> cards(const Spec& spec);       // the controls, by the card each sits on, in order
std::string valueText(const Control& control, double value);
double step(const Control& control);
bool withValue(const Spec& spec, Settings& settings, std::string_view id, double value);
bool withBypass(Settings& settings, bool bypassed);
bool reductionMoved(double shownDb, double nowDb);

} // namespace mixfx
