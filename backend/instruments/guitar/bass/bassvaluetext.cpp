#include "bassvaluetext.h"

#include "common/core/valueformat.h"

std::string bass::valueText(std::string_view kind, double value)
{
    using namespace valueformat;
    if (kind == "percent") return percent(value);
    if (kind == "seconds") return value < 0.005 ? "Off" : rounded(value * 1000) + " ms";
    if (kind == "semitones") return number(value) + " st";
    if (kind == "db") return signedValue(value, 1) + " dB";
    if (kind == "pluck")
        return value < 0.05 ? "Bridge" : value > 0.95 ? "Neck" : rounded(value * 100) + " % to the neck";
    if (kind == "blend")
        return value < 0.05 ? "Neck" : value > 0.95 ? "Bridge"
                                                     : rounded((1 - value) * 100) + " / " + rounded(value * 100);
    return number(value);
}

std::string bass::choiceTitle(std::string_view id)
{
    if (id == "finger") return "Finger";
    if (id == "slap") return "Slap / pop";
    if (id == "mute") return "Palm mute";
    return std::string(id);
}

std::string_view bass::kindName(ControlKind kind)
{
    switch (kind) {
    case ControlKind::Number: return "number";
    case ControlKind::Integer: return "integer";
    case ControlKind::Toggle: return "toggle";
    case ControlKind::Choice: return "choice";
    }
    return {};
}
