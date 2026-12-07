#pragma once

#include "common/dsp/eqbanddesign.h"

#include <string>
#include <array>
#include <string_view>

// Everything the user sets on one Chaos EQ (plan 6.2). Plain data; the track keeps one copy
// and the engine's processors receive it through ChaosEq::setSettings().
namespace chaoseq {

constexpr int MaxBands = 24;
constexpr double MinOutputDb = -24.0;
constexpr double MaxOutputDb = 24.0;

// Dynamic bands: a band's gain is the most it moves, and it moves only while its region is louder
// than the threshold: (1 - 1/ratio) dB per dB over, following the level with attack and release.
// A cut then tames the region when it gets loud (a de-esser), a boost lifts it.
constexpr double MinThresholdDb = -60.0;
constexpr double MaxThresholdDb = 0.0;
constexpr double MinRatio = 1.0;
constexpr double MaxRatio = 20.0;
constexpr double MinAttackMs = 0.1;
constexpr double MaxAttackMs = 200.0;
constexpr double MinReleaseMs = 5.0;
constexpr double MaxReleaseMs = 2000.0;

struct Dynamics {
    bool on = false;
    double thresholdDb = -20.0;   // RMS level of the band's region, dBFS
    double ratio = 2.0;
    double attackMs = 10.0;
    double releaseMs = 120.0;
    bool operator==(const Dynamics&) const = default;
};

// Which part of a stereo signal a band changes.
enum class Placement { Stereo, Left, Right, Mid, Side };

struct Band {
    bool inUse = false;      // the slot holds a band (a new EQ has none)
    bool bypassed = false;
    bool solo = false;       // listen to only the region this band works on
    Placement placement = Placement::Stereo;
    eqband::Settings filter;
    Dynamics dynamics;
};

struct Settings {
    std::array<Band, MaxBands> bands{};
    double outputGainDb = 0.0;
    bool autoGain = false;   // add autoGainDb() to the output so boosts do not just sound louder
    bool linearPhase = false;   // see chaoseqlinear.h: no phase shift, at the cost of latency
};

// The EQ's delay in samples: LinearPhase::Latency in linear phase mode, else none. A change of it
// needs the playback rebuilt, so delay compensation follows.
int latencySamples(const Settings& settings) noexcept;

// First free slot, or -1 when all 24 are in use.
int firstFreeBand(const Settings& settings) noexcept;
int bandsInUse(const Settings& settings) noexcept;
// The band being soloed: the first slot in use, not bypassed, with solo on. -1 for none.
int soloBand(const Settings& settings) noexcept;

// Dynamics apply to shapes with a gain (bell, shelves, tilt); others keep the setting but stay static.
bool dynamicsApply(const Band& band) noexcept;
// The gain (dB) a dynamic band applies while its region is at levelDb.
double dynamicGainDb(const Band& band, double levelDb) noexcept;

// Every value in range; slots not in use go back to defaults. Rejects nothing.
Settings sanitize(const Settings& settings, double sampleRate) noexcept;

// Output change that roughly cancels the loudness change of the bell, shelf and tilt bands:
// minus their average boost across 20 Hz - 20 kHz on a log scale. Cuts, notches and band
// passes are left out (removing rumble should not make everything else louder), and so are dynamic
// bands, which change nothing while the region stays under the threshold.
double autoGainDb(const Settings& settings) noexcept;

// Names used by save files and the UI ("bell", "lowShelf", ...). Unknown names give false.
std::string_view shapeName(eqband::Shape shape) noexcept;
std::string_view placementName(Placement placement) noexcept;
bool shapeFromName(std::string_view name, eqband::Shape& shape) noexcept;
bool placementFromName(std::string_view name, Placement& placement) noexcept;
bool slopeFromDbPerOctave(int dbPerOctave, eqband::Slope& slope) noexcept;

// One band as the editor describes it: "Band 2 · Bell · 1.20 kHz · +3.0 dB · Q 0.71" (gain only
// when the shape uses it; " · bypassed" when bypassed). The value texts come formatted.
std::string bandDescription(int slot, std::string_view shape, std::string_view frequency, bool usesGain,
                            std::string_view gain, std::string_view q, bool bypass, bool dynamic = false);
} // namespace chaoseq
