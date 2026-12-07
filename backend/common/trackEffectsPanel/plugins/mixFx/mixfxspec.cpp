#include "common/trackEffectsPanel/plugins/mixFx/mixfxspec.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace mixfx {
namespace {

using K = ControlKind;

constexpr std::array<std::string_view, 3> compressorStyles{"Clean", "Smooth", "Punchy"};

// Clean: a peak detector, as set. Smooth: an averaging (RMS) detector and a release that slows
// the longer the voice is held down, like an optical compressor. Punchy: the detector listens
// to the compressor's own output (feedback), which lets transients through.
constexpr std::array<Control, 10> compressorControls{{
    {"style", "Style", K::Choice, 0, 2, 0, "", compressorStyles, "Compressor"},
    {"threshold", "Threshold", K::Slider, -60, 0, -18, "dB", {}, "Compressor"},
    {"ratio", "Ratio", K::Slider, 1, 20, 4, ":1", {}, "Compressor"},
    {"knee", "Knee", K::Slider, 0, 12, 6, "dB", {}, "Compressor"},
    {"attack", "Attack", K::Slider, 0.1f, 100, 10, "ms", {}, "Timing"},
    {"release", "Release", K::Slider, 10, 2000, 150, "ms", {}, "Timing"},
    {"detectorLowCut", "Detector low cut", K::Slider, 20, 300, 80, "Hz", {}, "Timing"},
    {"makeup", "Makeup", K::Slider, 0, 24, 0, "dB", {}, "Output"},
    {"autoMakeup", "Auto makeup", K::Switch, 0, 1, 0, "", {}, "Output"},
    {"mix", "Mix", K::Slider, 0, 100, 100, "%", {}, "Output"},
}};

constexpr std::array<std::string_view, 2> deEsserModes{"Split", "Wide"};

// Split: only the band above Frequency is turned down. Wide: the whole voice dips. Listen plays
// the detected band alone, to find the harshness.
constexpr std::array<Control, 5> deEsserControls{{
    {"frequency", "Frequency", K::Slider, 2000, 12000, 6000, "Hz", {}, "Detection"},
    {"threshold", "Threshold", K::Slider, -60, 0, -30, "dB", {}, "Detection"},
    {"listen", "Listen", K::Switch, 0, 1, 0, "", {}, "Detection"},
    {"range", "Range", K::Slider, 0, 24, 8, "dB", {}, "Reduction"},
    {"mode", "Mode", K::Choice, 0, 1, 0, "", deEsserModes, "Reduction"},
}};

constexpr std::array<std::string_view, 3> reverbTypes{"Room", "Plate", "Hall"};

// A plain reverb: a room, a plate or a hall. Low and high cut shape only the reverb, not the
// dry voice.
constexpr std::array<Control, 9> reverbControls{{
    {"type", "Type", K::Choice, 0, 2, 0, "", reverbTypes, "Space"},
    {"size", "Size", K::Slider, 0, 100, 50, "%", {}, "Space"},
    {"decay", "Decay", K::Slider, 0.2f, 10, 1.5f, "s", {}, "Space"},
    {"preDelay", "Pre-delay", K::Slider, 0, 200, 20, "ms", {}, "Space"},
    {"damping", "Damping", K::Slider, 0, 100, 50, "%", {}, "Tone"},
    {"lowCut", "Low cut", K::Slider, 20, 1000, 120, "Hz", {}, "Tone"},
    {"highCut", "High cut", K::Slider, 1000, 20000, 9000, "Hz", {}, "Tone"},
    {"width", "Width", K::Slider, 0, 100, 100, "%", {}, "Output"},
    {"mix", "Mix", K::Slider, 0, 100, 25, "%", {}, "Output"},
}};

constexpr std::array<std::string_view, 7> chaosVerbModes{
    "Concert Hall", "Bright Hall", "Plate", "Room", "Chamber", "Chorus Space", "Ambience"};
constexpr std::array<std::string_view, 3> chaosVerbColours{"1970s", "1980s", "Now"};

// The lush reverb. Mode is the space, Colour the era (1970s: dark and steady, 1980s: bright and
// moving, Now: full range and clean). Early / late blends the first reflections with the tail;
// Bass and Treble decay multiply how long the lows and highs ring compared with the middle.
constexpr std::array<Control, 15> chaosVerbControls{{
    {"mode", "Mode", K::Choice, 0, 6, 0, "", chaosVerbModes, "Character"},
    {"colour", "Colour", K::Choice, 0, 2, 2, "", chaosVerbColours, "Character"},
    {"mix", "Mix", K::Slider, 0, 100, 30, "%", {}, "Space"},
    {"preDelay", "Pre-delay", K::Slider, 0, 300, 20, "ms", {}, "Space"},
    {"decay", "Decay", K::Slider, 0.2f, 20, 2.5f, "s", {}, "Space"},
    {"size", "Size", K::Slider, 0, 100, 60, "%", {}, "Space"},
    {"earlyLate", "Early / late", K::Slider, 0, 100, 60, "%", {}, "Space"},
    {"diffusion", "Diffusion", K::Slider, 0, 100, 70, "%", {}, "Space"},
    {"width", "Width", K::Slider, 0, 100, 100, "%", {}, "Space"},
    {"modRate", "Mod rate", K::Slider, 0.05f, 5, 0.6f, "Hz", {}, "Movement"},
    {"modDepth", "Mod depth", K::Slider, 0, 100, 50, "%", {}, "Movement"},
    {"highCut", "High cut", K::Slider, 1000, 20000, 9000, "Hz", {}, "Tone"},
    {"lowCut", "Low cut", K::Slider, 20, 1000, 100, "Hz", {}, "Tone"},
    {"bassDecay", "Bass decay", K::Slider, 0.5f, 2, 1.2f, "x", {}, "Tone"},
    {"trebleDecay", "Treble decay", K::Slider, 0.1f, 1, 0.5f, "x", {}, "Tone"},
}};

constexpr std::array<std::string_view, 7> delayDivisions{
    "1/2", "1/4", "1/4 dotted", "1/8", "1/8 dotted", "1/8 triplet", "1/16"};

// Echoes. Synced: the time is a note length at the song's tempo; otherwise Time in ms.
// Ping-pong bounces the repeats between left and right. Low / high cut darken and thin each
// repeat, like a tape or analog delay.
constexpr std::array<Control, 8> delayControls{{
    {"sync", "Sync to BPM", K::Switch, 0, 1, 1, "", {}, "Time"},
    {"division", "Note", K::Choice, 0, 6, 1, "", delayDivisions, "Time"},
    {"time", "Time", K::Slider, 1, 2000, 375, "ms", {}, "Time"},
    {"pingPong", "Ping-pong", K::Switch, 0, 1, 0, "", {}, "Time"},
    {"feedback", "Feedback", K::Slider, 0, 95, 35, "%", {}, "Repeats"},
    {"lowCut", "Low cut", K::Slider, 20, 1000, 150, "Hz", {}, "Repeats"},
    {"highCut", "High cut", K::Slider, 1000, 20000, 6000, "Hz", {}, "Repeats"},
    {"mix", "Mix", K::Slider, 0, 100, 25, "%", {}, "Output"},
}};

// A ceiling: Gain pushes the track up into it, and nothing goes over it (a short look-ahead
// sees peaks coming). Release is how fast it lets go.
constexpr std::array<Control, 3> limiterControls{{
    {"gain", "Gain", K::Slider, 0, 24, 0, "dB", {}, "Limiter"},
    {"ceiling", "Ceiling", K::Slider, -12, 0, -1, "dB", {}, "Limiter"},
    {"release", "Release", K::Slider, 1, 1000, 100, "ms", {}, "Limiter"},
}};

constexpr std::array<std::string_view, 3> saturationTypes{"Tape", "Tube", "Clip"};

// Tape: smooth and round. Tube: warm, adds even harmonics. Clip: edgy, flat-topped. The level
// stays about the same as Drive goes up; Tone tilts the result darker or brighter.
constexpr std::array<Control, 5> saturationControls{{
    {"type", "Type", K::Choice, 0, 2, 0, "", saturationTypes, "Character"},
    {"drive", "Drive", K::Slider, 0, 24, 6, "dB", {}, "Character"},
    {"tone", "Tone", K::Slider, 0, 100, 50, "%", {}, "Character"},
    {"output", "Output", K::Slider, -24, 6, 0, "dB", {}, "Output"},
    {"mix", "Mix", K::Slider, 0, 100, 100, "%", {}, "Output"},
}};

// Silences what is under Threshold (room noise, headphone bleed between phrases). Range is how
// far it closes; Hold keeps it open through short gaps.
constexpr std::array<Control, 5> gateControls{{
    {"threshold", "Threshold", K::Slider, -80, 0, -50, "dB", {}, "Gate"},
    {"range", "Range", K::Slider, 0, 80, 40, "dB", {}, "Gate"},
    {"attack", "Attack", K::Slider, 0.1f, 50, 1, "ms", {}, "Timing"},
    {"hold", "Hold", K::Slider, 0, 500, 50, "ms", {}, "Timing"},
    {"release", "Release", K::Slider, 5, 2000, 150, "ms", {}, "Timing"},
}};

constexpr std::array<Control, 4> denoiseControls{{
    {"reduction", "Reduction", K::Slider, 0, 40, 12, "dB", {}, "Noise Reduction"},
    {"sensitivity", "Sensitivity", K::Slider, 0, 24, 6, "dB", {}, "Noise Reduction"},
    {"smoothing", "Smoothing", K::Slider, 0, 500, 100, "ms", {}, "Noise Reduction"},
    {"listen", "Hear removed noise", K::Switch, 0, 1, 0, "", {}, "Noise Reduction"},
}};

constexpr std::array<std::string_view, 12> keyTonics{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
constexpr std::array<std::string_view, 6> keyScales{"Major", "Minor", "Harmonic minor", "Major pentatonic",
                                                    "Minor pentatonic", "Chromatic"};

// The key the pitch is measured against (musickey: same tonics and scales, in that order).
// Chromatic until the user picks the song's key: then every note counts.
constexpr std::array<Control, 2> pitchMonitorControls{{
    {"key", "Key", K::Choice, 0, 11, 0, "", keyTonics, "Key"},
    {"scale", "Scale", K::Choice, 0, 5, 5, "", keyScales, "Key"},
}};

constexpr std::array<Spec, 10> specs{{
    {Compressor, "Compressor", compressorControls, true},
    {DeEsser, "De-esser", deEsserControls, true},
    {Reverb, "Reverb", reverbControls, false},
    {ChaosVerb, "Chaos Verb", chaosVerbControls, false},
    {Delay, "Delay", delayControls, false},
    {Limiter, "Limiter", limiterControls, true},
    {Saturation, "Saturation", saturationControls, false},
    {Gate, "Gate", gateControls, true},
    {Denoise, "Noise Reduction", denoiseControls, true},
    {PitchMonitor, "Pitch Monitor", pitchMonitorControls, false},
}};

bool whole(ControlKind kind) { return kind == K::Choice || kind == K::Switch; }

} // namespace

std::span<const Spec> all() { return specs; }

const Spec* find(std::string_view type)
{
    const auto it = std::find_if(specs.begin(), specs.end(), [type](const Spec& s) { return s.type == type; });
    return it == specs.end() ? nullptr : &*it;
}

const Control* findControl(const Spec& spec, std::string_view id)
{
    const auto it = std::find_if(spec.controls.begin(), spec.controls.end(), [id](const Control& c) { return c.id == id; });
    return it == spec.controls.end() ? nullptr : &*it;
}

Settings defaults(std::string_view type)
{
    Settings result;
    if (const auto* spec = find(type))
        for (const auto& control : spec->controls) result.values.emplace(std::string(control.id), control.def);
    return result;
}

bool takesKey(std::string_view type) noexcept
{
    return type == Compressor || type == Gate;
}

Settings sanitize(std::string_view type, const Settings& settings)
{
    Settings result;
    result.bypassed = settings.bypassed;
    const auto* spec = find(type);
    if (!spec) return result;
    for (const auto& control : spec->controls) {
        float v = control.def;
        if (const auto it = settings.values.find(control.id); it != settings.values.end() && std::isfinite(it->second))
            v = std::clamp(it->second, control.min, control.max);
        if (whole(control.kind)) v = std::round(v);
        result.values.emplace(std::string(control.id), v);
    }
    if (takesKey(type) && settings.keyTrack > 0) result.keyTrack = settings.keyTrack;
    if (type == Denoise && settings.profile.size() == std::size_t(DenoiseBins)
        && std::all_of(settings.profile.begin(), settings.profile.end(), [](float v) { return std::isfinite(v) && v >= 0.0f; }))
        result.profile = settings.profile;
    return result;
}

float value(const Spec& spec, const Settings& settings, std::string_view id)
{
    if (const auto it = settings.values.find(id); it != settings.values.end()) return it->second;
    const auto* control = findControl(spec, id);
    return control ? control->def : 0.0f;
}

std::string_view kindName(ControlKind kind)
{
    switch (kind) {
    case ControlKind::Choice: return "choice";
    case ControlKind::Switch: return "switch";
    case ControlKind::Slider: break;
    }
    return "slider";
}

std::vector<Card> cards(const Spec& spec)
{
    std::vector<Card> out;
    for (const auto& c : spec.controls) {
        if (out.empty() || out.back().title != c.card) out.push_back({c.card, {}});
        out.back().controls.push_back(&c);
    }
    return out;
}

namespace {
std::string fixed(double v, int decimals)
{
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.*f", decimals, v);
    return buffer;
}
std::string signedNumber(double v, int decimals)
{
    const std::string n = fixed(std::abs(v), decimals);
    return v < -0.0005 ? "\u2212" + n : n;
}
} // namespace

std::string valueText(const Control& c, double value)
{
    if (!std::isfinite(value)) return {};
    if (c.kind == ControlKind::Switch) return value >= 0.5 ? "On" : "Off";
    if (c.kind == ControlKind::Choice) {
        if (c.choices.empty()) return {};
        const auto index = std::size_t(std::clamp<long>(std::lround(value), 0, long(c.choices.size()) - 1));
        return std::string(c.choices[index]);
    }
    const std::string_view unit = c.unit;
    if (unit == "Hz") return value >= 1000.0 ? fixed(value / 1000.0, value >= 10000.0 ? 1 : 2) + " kHz" : fixed(value, 0) + " Hz";
    if (unit == "ms") return value >= 1000.0 ? fixed(value / 1000.0, 2) + " s" : fixed(value, value < 10.0 ? 1 : 0) + " ms";
    if (unit == "s") return fixed(value, value < 10.0 ? 2 : 1) + " s";
    if (unit == ":1") return fixed(value, 1) + ":1";
    if (unit == "x") return fixed(value, 2) + "\u00d7";
    if (unit == "%") return fixed(value, 0) + " %";
    if (unit == "dB") return signedNumber(value, 1) + " dB";
    if (unit.empty()) return signedNumber(value, 2);
    return signedNumber(value, 1) + " " + std::string(unit);
}

double step(const Control& c)
{
    if (c.kind != ControlKind::Slider) return 1.0;
    const double range = c.max - c.min;
    return range <= 2.0 ? 0.01 : range <= 30.0 ? 0.1 : 1.0;
}

bool withValue(const Spec& spec, Settings& settings, std::string_view id, double value)
{
    if (!findControl(spec, id) || !std::isfinite(value)) return false;
    settings.values[std::string(id)] = float(value);
    return true;
}

bool withBypass(Settings& settings, bool bypassed)
{
    if (settings.bypassed == bypassed) return false;
    settings.bypassed = bypassed;
    return true;
}

bool reductionMoved(double shownDb, double nowDb) { return std::abs(nowDb - shownDb) >= 0.05; }

} // namespace mixfx
