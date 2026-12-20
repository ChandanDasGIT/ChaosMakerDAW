#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The engine controller's rules: the rate and buffer it works at, meter falls, the limits of
// its settings, the transport's actions, loop and punch ranges, live MIDI words and its messages.
namespace enginerules {

double deviceRate(double reported) noexcept;             // 48 kHz until the device reports one
int bufferFrames(int captureFrames) noexcept;            // at least 128 frames
int configuredFrames(int captureFrames) noexcept;        // the device's, or 128 before it reports

// An instrument track needs a new instrument when it has none or its type changed (Change
// instrument); an existing one of the right type may be playing and is kept.
bool needsNewInstrument(bool hasInstrument, std::string_view madeFor, std::string_view trackType) noexcept;

// A meter's reading: the new peak in dB, or the last one falling by MeterFallDb.
constexpr double MeterFloorDb = -120.0, MeterFallDb = 1.2;
double meterDb(float peak, double previousDb) noexcept;

double gain(double value) noexcept;                      // monitor gain and master volume: 0 .. 2
bool validMetronomeVolume(double volume) noexcept;       // 0 .. 1
double recordingOffsetMs(double ms) noexcept;            // -100 .. 100 ms (0 when not a number)
int waveformBins(int bins) noexcept;                     // 0 .. 20000

// Live MIDI from the page, as the engine's NoteFromUi word; nothing outside MIDI's range.
std::optional<std::int64_t> noteOn(int note, int velocity) noexcept;
std::optional<std::int64_t> noteOff(int note) noexcept;
std::optional<std::int64_t> control(int controller, int value) noexcept;

enum class Action { None, Stop, Pause, Play, Rewind, Forward, Punch, Repeat, Record };
Action actionNamed(std::string_view name) noexcept;

// The repeat loop: the time selection, or (none) the whole song, at least one bar.
struct BeatRange {
    double start = 0.0, end = 0.0;
};
BeatRange loopRange(double selectionStart, double selectionEnd, double contentEnd, double barBeats) noexcept;
bool hasSelection(double selectionStart, double selectionEnd) noexcept;
// A time selection the transport takes: none (0, 0), or start before end from 0 on.
bool validSelection(double start, double end) noexcept;

std::string bufferNotChanged(int frames);
// Count-in beats still to click, rounded up.
int countInBeats(double samplesLeft, double bpm, int denominator, double sampleRate) noexcept;

inline constexpr std::string_view QueueFull = "Audio command queue is full; try again.";
inline constexpr std::string_view NoAudioForTransport = "Audio is unavailable; connect JACK/PipeWire before using transport.";
inline constexpr std::string_view FinishTakePunch = "Finish the take before changing punch.";
inline constexpr std::string_view FinishTakeRepeat = "Finish the take before changing repeat.";
inline constexpr std::string_view RecordingNeedsIo = "Recording needs a connected audio input and output.";
inline constexpr std::string_view PunchNeedsSelection = "PUNCH records only inside the time selection: drag one over the part to re-record.";
inline constexpr std::string_view NoRecordingsFolder = "Cannot create recordings folder.";
inline constexpr std::string_view RecordingsFolder = "Recordings";
std::string recordingTracks(int count);

inline constexpr std::string_view StartupNotSaved = "Could not save startup preference.";
inline constexpr std::string_view StopAtEndNotSaved = "Could not save the stop-at-end preference.";
inline constexpr std::string_view LatencyNotSaved = "Could not save the latency compensation preference.";
inline constexpr std::string_view OffsetNotSaved = "Could not save the recording offset.";
inline constexpr std::string_view SessionNotSaved = "Could not save startup session.";
inline constexpr std::string_view SessionFile = "last-session.json";
std::string sessionNotLoaded(const std::string& error);  // the saved session is kept
std::string pedalsNotRestored(const std::string& error);

inline constexpr std::string_view BusyBeforeSave = "Finish recording or loading effects before saving a project.";
inline constexpr std::string_view BusyBeforeOpen = "Finish recording or loading effects before opening a project.";
inline constexpr std::string_view BusyBeforeNew = "Finish recording or loading effects before creating a project.";
inline constexpr std::string_view NotLocalProject = "Choose a local project file.";
inline constexpr std::string_view NoProjectSwitch = "Could not switch projects; try again.";
inline constexpr std::string_view ProjectOpened = "Project opened.";
std::string projectNotSaved(const std::string& error);
std::string projectSaved(const std::string& warning);
std::string projectNotOpened(const std::string& error);  // the current project is kept
std::string effectsNotLoaded(const std::string& error);  // the current project is kept

inline constexpr std::string_view PickTrack = "Pick a track first.";
inline constexpr std::string_view NotLocalChain = "Choose a local FX chain file.";
inline constexpr std::string_view ChainNotOpened = "Could not open the FX chain file.";
inline constexpr std::string_view ChainTooLarge = "The FX chain file is too large.";
std::string notAChain(const std::string& why);
inline constexpr std::string_view FinishBeforeEffects = "Finish recording before changing the effects.";
inline constexpr std::string_view PedalsLoading = "GuitarSuite is still loading; try again in a moment.";
inline constexpr std::string_view PedalsNotImported = "The effects were replaced, but the GuitarSuite pedalboard in the file did not load.";
inline constexpr std::string_view ChainImported = "FX chain imported.";
inline constexpr std::string_view NotLocalExport = "Choose a local file to export to.";
inline constexpr std::string_view ChainNotWritten = "Could not write the FX chain file.";
inline constexpr std::string_view ChainExported = "FX chain exported.";

} // namespace enginerules
