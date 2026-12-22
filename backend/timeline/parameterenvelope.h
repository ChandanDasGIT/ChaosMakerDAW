#pragma once

#include "timeline/volumeenvelope.h"
#include "trackList/tracklayout.h"

#include <string>
#include <string_view>
#include <vector>

// Envelopes for a track's pan and its mixing effects' sliders. The line itself is a
// VolumeEnvelope (points, curves, bypass, view state); here its levels 0..1 run from the
// parameter's lowest value to its highest, evenly, as its slider does.
namespace automation {

// Which line of a track. All empty: its volume envelope.
struct ParameterId {
    std::string effect;    // the effect's type; empty for the track's own (pan)
    std::string control;   // the control's id, or "pan"
    bool isVolume() const noexcept { return effect.empty() && control.empty(); }
    bool operator==(const ParameterId&) const = default;
};

struct Parameter {
    ParameterId id;
    std::string_view name;
    double min = 0.0;
    double max = 1.0;
};

ParameterId pan();
// The parameters an effect type offers, in its page's order: its sliders (choices and switches
// are not included). Empty for a type without envelopes.
std::vector<Parameter> parametersOf(std::string_view effectType);
// "Pan", "Reverb Size": the parameter with its effect's name. Empty for volume.
std::string parameterTitle(const ParameterId& id);
// One word for a line, and back: "" (volume), "pan", "reverb.size".
std::string parameterKey(const ParameterId& id);
ParameterId parameterFromKey(std::string_view key);
std::optional<Parameter> findParameter(const ParameterId& id);   // nothing for volume or an unknown one

double levelForValue(const Parameter& parameter, double value) noexcept;   // clamped to 0..1
double valueForLevel(const Parameter& parameter, double level) noexcept;   // clamped to min..max

// A line's level as its control reads: "-6.0 dB", "L50", "2.40 kHz".
std::string levelText(const ParameterId& id, double level);

struct ParameterEnvelope {
    ParameterId id;
    VolumeEnvelope line;
    float height = static_cast<float>(trackheight::defaultEnvelope);   // its lane, in px
};

} // namespace automation
