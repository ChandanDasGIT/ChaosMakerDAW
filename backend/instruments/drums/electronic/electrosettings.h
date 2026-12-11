#pragma once
#include "instruments/drums/electronic/electrovoices.h"

#include <array>
#include <string>
#include <string_view>
#include <vector>

// Everything the user sets on one electronic drum kit. Plain data: the track keeps one copy and
// the engine's ElectroDrums receives it through ElectroDrums::setSettings().
namespace electrodrums {

constexpr double MinLevelDb = -24.0, MaxLevelDb = 12.0;

// One drum's knobs: tune and decay as in Knobs, plus its level.
struct DrumSettings {
    double tuneSemitones = 0.0;           // MinTune .. MaxTune
    double decay = 1.0;                   // MinDecay .. MaxDecay, times the recipe's decay
    double levelDb = 0.0;                 // MinLevelDb .. MaxLevelDb
};

struct Settings {
    Style style = Style::StyleDeep;
    std::array<DrumSettings, DrumCount> drums{};   // indexed by Drum
    double volumeDb = 0.0;                         // the whole kit, MinLevelDb .. MaxLevelDb

    DrumSettings& drum(Drum d) noexcept { return drums[std::size_t(d)]; }
    const DrumSettings& drum(Drum d) const noexcept { return drums[std::size_t(d)]; }
};

// Every value in range; non-finite numbers fall back to the defaults.
Settings sanitize(const Settings& settings) noexcept;
bool operator==(const Settings&, const Settings&) noexcept;

// The ids drumId() / styleId() give, back again. Unknown ids give false.
bool styleFromId(std::string_view id, Style& style) noexcept;
// The name a style is shown with: "STUDIO" for "studio", the id itself otherwise.
std::string styleTitle(std::string_view id);
struct StyleChoice {
    std::string_view id, title;
};
std::vector<StyleChoice> styleChoices();     // the page's style menu: Deep, Bright, Studio
// A kit volume set from the picture's knob: kept to MinLevelDb..MaxLevelDb, in 0.5 dB steps.
double steppedVolume(double db);
bool drumFromId(std::string_view id, Drum& drum) noexcept;

// A drum's name for the page: "Kick", "Hi-hat open" ...
std::string_view drumTitle(Drum drum) noexcept;

// A click on a pad of the machine picture, `distance` from its centre (0) to its edge (1 and
// beyond): softer further out.
int padVelocity(double distance) noexcept;

} // namespace electrodrums
