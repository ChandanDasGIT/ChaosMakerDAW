#include "synthvaluetext.h"

#include "common/core/valueformat.h"
#include "instruments/common/tempodivision.h"

#include <charconv>
#include <map>

std::string synth::choiceTitle(std::string_view key, std::string_view id)
{
    if (key == "lfo.division") {
        int i = -1;
        std::from_chars(id.data(), id.data() + id.size(), i);
        if (i >= 0 && std::size_t(i) < std::size(tempo::divisionNames)) return tempo::divisionNames[std::size_t(i)];
        return std::string(id);
    }
    static const std::map<std::string_view, std::string_view> titles{
        {"saw", "Saw"}, {"pulse", "Pulse"}, {"triangle", "Triangle"}, {"sine", "Sine"},
        {"square", "Square"}, {"random", "Random"},
        {"lowpass12", "Low-pass 12 dB"}, {"lowpass24", "Low-pass 24 dB"},
        {"highpass", "High-pass"}, {"bandpass", "Band-pass"},
        {"pitch", "Pitch"}, {"filter", "Filter"}, {"volume", "Volume"}, {"pulsewidth", "Pulse width"},
        {"poly", "Poly"}, {"mono", "Mono"}, {"legato", "Legato"},
    };
    const auto it = titles.find(id);
    return std::string(it == titles.end() ? id : it->second);
}

std::string_view synth::kindName(ControlKind kind)
{
    switch (kind) {
    case ControlKind::Number: return "number";
    case ControlKind::Integer: return "integer";
    case ControlKind::Toggle: return "toggle";
    case ControlKind::Choice: return "choice";
    }
    return {};
}

std::string synth::valueText(std::string_view kind, double value)
{
    using namespace valueformat;
    if (kind == "percent") return percent(value);
    if (kind == "hz")
        return value >= 1000 ? fixed(value / 1000, value >= 10000 ? 1 : 2) + " kHz"
                             : fixed(value, value < 100 ? 1 : 0) + " Hz";
    if (kind == "time") return value < 1 ? rounded(value * 1000) + " ms" : fixed(value, 2) + " s";
    if (kind == "seconds") return value < 0.005 ? "Off" : fixed(value, 2) + " s";
    if (kind == "octave") return value == 0 ? "0" : signedValue(value, -1);
    if (kind == "semitones") return signedValue(value, -1) + " st";
    if (kind == "cents") return signedValue(value, 1) + " ct";
    if (kind == "octaves") return signedValue(value, 1) + " oct";
    if (kind == "db") return signedValue(value, 1) + " dB";
    return number(value);
}
