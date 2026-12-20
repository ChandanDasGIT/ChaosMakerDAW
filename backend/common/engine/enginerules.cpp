#include "common/engine/enginerules.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace enginerules {

double deviceRate(double reported) noexcept { return reported > 1000.0 ? reported : 48000.0; }
bool needsNewInstrument(bool hasInstrument, std::string_view madeFor, std::string_view trackType) noexcept
{
    return !hasInstrument || madeFor != trackType;
}
int bufferFrames(int captureFrames) noexcept { return std::max(128, captureFrames); }
int configuredFrames(int captureFrames) noexcept { return captureFrames > 0 ? captureFrames : 128; }

double meterDb(float peak, double previousDb) noexcept
{
    const double db = 20.0 * std::log10(std::max(double(peak), 1e-6));
    return std::max(db, previousDb - MeterFallDb);
}

double gain(double value) noexcept { return std::clamp(value, 0.0, 2.0); }
bool validMetronomeVolume(double volume) noexcept { return std::isfinite(volume) && volume >= 0 && volume <= 1; }
double recordingOffsetMs(double ms) noexcept { return std::isfinite(ms) ? std::clamp(ms, -100.0, 100.0) : 0.0; }
int waveformBins(int bins) noexcept { return std::clamp(bins, 0, 20000); }

namespace {
bool midi(int value) noexcept { return value >= 0 && value <= 127; }
std::int64_t word(int status, int a, int b) noexcept
{
    return (std::int64_t(status) << 16) | (std::int64_t(a & 0x7F) << 8) | std::int64_t(b);
}
} // namespace

std::optional<std::int64_t> noteOn(int note, int velocity) noexcept
{
    return midi(note) ? std::optional<std::int64_t>(word(0x90, note, std::clamp(velocity, 0, 127))) : std::nullopt;
}
std::optional<std::int64_t> noteOff(int note) noexcept
{
    return midi(note) ? std::optional<std::int64_t>(word(0x80, note, 0)) : std::nullopt;
}
std::optional<std::int64_t> control(int controller, int value) noexcept
{
    return midi(controller) ? std::optional<std::int64_t>(word(0xB0, controller, std::clamp(value, 0, 127))) : std::nullopt;
}

Action actionNamed(std::string_view name) noexcept
{
    if (name == "stop") return Action::Stop;
    if (name == "pause") return Action::Pause;
    if (name == "play") return Action::Play;
    if (name == "rewind") return Action::Rewind;
    if (name == "forward") return Action::Forward;
    if (name == "punch") return Action::Punch;
    if (name == "repeat") return Action::Repeat;
    if (name == "record") return Action::Record;
    return Action::None;
}

bool hasSelection(double selectionStart, double selectionEnd) noexcept { return selectionEnd > selectionStart; }

BeatRange loopRange(double selectionStart, double selectionEnd, double contentEnd, double barBeats) noexcept
{
    if (hasSelection(selectionStart, selectionEnd)) return {selectionStart, selectionEnd};
    return {0.0, std::max(contentEnd, barBeats)};
}

bool validSelection(double start, double end) noexcept
{
    return std::isfinite(start) && std::isfinite(end) && start >= 0 && (end > start || (start == 0 && end == 0));
}

std::string bufferNotChanged(int frames) { return "JACK could not change the buffer to " + std::to_string(frames) + " frames."; }

int countInBeats(double samplesLeft, double bpm, int denominator, double sampleRate) noexcept
{
    const double beats = samplesLeft * bpm * denominator / (60 * sampleRate * 4);
    return int(std::min(double(std::numeric_limits<int>::max()), std::ceil(beats)));
}

std::string recordingTracks(int count) { return "Recording " + std::to_string(count) + " track(s)…"; }
std::string sessionNotLoaded(const std::string& error) { return error.empty() ? "Invalid saved session; original file kept." : error; }
std::string pedalsNotRestored(const std::string& error) { return error + " · saved session kept unchanged."; }
std::string projectNotSaved(const std::string& error) { return "Could not save project: " + error; }
std::string projectSaved(const std::string& warning) { return warning.empty() ? "Project saved." : "Project saved. " + warning; }
std::string projectNotOpened(const std::string& error) { return error.empty() ? "Invalid project file; current project kept." : error; }
std::string effectsNotLoaded(const std::string& error) { return error + " · current project kept."; }
std::string notAChain(const std::string& why) { return why.empty() ? "Not an FX chain file." : why; }

} // namespace enginerules
