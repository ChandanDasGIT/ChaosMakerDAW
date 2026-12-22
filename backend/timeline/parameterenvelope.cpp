#include "timeline/parameterenvelope.h"

#include "common/dsp/panlaw.h"
#include "common/mixerpanel.h"
#include "common/trackEffectsPanel/plugins/mixFx/mixfxspec.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace automation {

namespace {
constexpr std::string_view panControl = "pan";
constexpr std::array effectTypes{mixfx::Compressor, mixfx::DeEsser, mixfx::Reverb, mixfx::ChaosVerb,
                                 mixfx::Delay, mixfx::Limiter, mixfx::Saturation, mixfx::Gate};
}

ParameterId pan() { return {{}, std::string(panControl)}; }

std::vector<Parameter> parametersOf(std::string_view effectType)
{
    std::vector<Parameter> result;
    if (std::find(effectTypes.begin(), effectTypes.end(), effectType) == effectTypes.end()) return result;
    const auto* spec = mixfx::find(effectType);
    if (!spec) return result;
    for (const auto& control : spec->controls)
        if (control.kind == mixfx::ControlKind::Slider)
            result.push_back({{std::string(effectType), std::string(control.id)}, control.name, control.min, control.max});
    return result;
}

std::optional<Parameter> findParameter(const ParameterId& id)
{
    if (id == pan()) return Parameter{id, "Pan", panlaw::minPan, panlaw::maxPan};
    for (auto& parameter : parametersOf(id.effect))
        if (parameter.id == id) return parameter;
    return std::nullopt;
}

std::string parameterTitle(const ParameterId& id)
{
    const auto parameter = findParameter(id);
    if (!parameter) return {};
    const auto* spec = mixfx::find(id.effect);
    return (spec ? std::string(spec->title) + ' ' : std::string()) + std::string(parameter->name);
}

std::string parameterKey(const ParameterId& id)
{
    return id.effect.empty() ? id.control : id.effect + '.' + id.control;
}

ParameterId parameterFromKey(std::string_view key)
{
    const auto dot = key.find('.');
    if (dot == std::string_view::npos) return {{}, std::string(key)};
    return {std::string(key.substr(0, dot)), std::string(key.substr(dot + 1))};
}

std::string levelText(const ParameterId& id, double level)
{
    const auto parameter = findParameter(id);
    if (!parameter) return envelopescale::dbText(level);
    const double value = valueForLevel(*parameter, level);
    const auto* spec = mixfx::find(id.effect);
    return spec ? mixfx::valueText(*mixfx::findControl(*spec, id.control), value) : mixer::formatPan(value);
}

double levelForValue(const Parameter& parameter, double value) noexcept
{
    if (!std::isfinite(value)) return 0.0;
    return std::clamp((value - parameter.min) / (parameter.max - parameter.min), 0.0, 1.0);
}

double valueForLevel(const Parameter& parameter, double level) noexcept
{
    if (!std::isfinite(level)) return parameter.min;
    return parameter.min + (parameter.max - parameter.min) * std::clamp(level, 0.0, 1.0);
}

} // namespace automation
