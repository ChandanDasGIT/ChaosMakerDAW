#pragma once

#include "exportDialog/songrender.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What the export dialog decides: file names, which formats exist, the message when an export
// cannot start, and the job that renders the song and writes the file.
class Project;

namespace exportdialog {

// The Format choices, in menu order: key ("wav16", "wav24", "wav32f", "mp3", "flac16",
// "flac24"), the label shown, the file extension and the file chooser's filter.
struct FormatChoice {
    std::string key, label, extension, filter;
};
const std::vector<FormatChoice>& formats();
bool isFormat(std::string_view format);
// The file chooser's filter for a format ("FLAC audio (*.flac)"); the first format's for an unknown key.
std::string fileFilter(std::string_view format);

// The project file's name without its extension; "Untitled" when there is no project file.
std::string baseName(std::string_view projectPath);
// The project's folder, or `fallbackFolder` when there is no project file.
std::string folder(std::string_view projectPath, std::string_view fallbackFolder);
// `path` with its extension replaced (or added): "song.wav" + "mp3" -> "song.mp3".
std::string withExtension(std::string_view path, std::string_view extension);

// Why Export did not start: an empty song, or a recording / export already running.
std::string cannotStartMessage(bool nothingToExport);

// Where the song's audio ends, in beats.
double songEndBeats(const Project& project);
// The Tail slider: MinTailSeconds .. MaxTailSeconds in TailStepSeconds steps, DefaultTailSeconds at first.
inline constexpr double MinTailSeconds = 0.0;
inline constexpr double MaxTailSeconds = 10.0;
inline constexpr double TailStepSeconds = 0.5;
inline constexpr double DefaultTailSeconds = 2.0;
// What to render: the time selection, or (none) the whole song, plus a tail of
// MinTailSeconds .. MaxTailSeconds.
// Nothing when there is nothing to render.
std::optional<songrender::Options> renderOptions(const Project& project, double startBeat, double endBeat,
                                                 double tailSeconds, double bpm);
inline constexpr std::string_view Exporting = "Exporting\u2026";
double renderProgress(double rendered) noexcept;   // the render is 90 % of the job
double finalProgress(bool ok) noexcept;

struct FileOptions {
    std::string path;
    std::string format;          // see isFormat
    int mp3Kbps = 320;
    bool normalise = false;
    float normalisePeakDb = 0.0f;
};

struct Result {
    bool ok = false;
    std::string message;         // "Exported out.wav.", "Export cancelled.", "Export failed: ..."
};

// The Range choices, in menu order: "Whole song", then "Time selection" when there is one, then
// "Regions" when the project has any.
std::vector<std::string> rangeNames(bool hasSelection, bool hasRegions);
enum class Range { Song, Selection, Regions };
Range rangeAt(int index, bool hasSelection, bool hasRegions);   // Song for an unknown index
// The choice offered first: the time selection when there is one, else the whole song.
int defaultRange(bool hasSelection);

// One file of an export: what to render and where it goes. stemTrack: the track a stem holds
// (-1: the mix).
struct Job {
    songrender::Options render;
    std::string path;
    int stemTrack = -1;
};

// Stems ("One file per track"): a file for each track that has clips and is not muted (folders
// make none: their effects are in their tracks' stems). A stem is that track as if soloed (through
// its folders' effects), before the master's effects and fader, so with no folder effects the
// stems add up to the mix.
std::vector<int> stemTracks(const Project& project);
// The snapshot made to play only `trackId` and the folders it sits in, without master effects.
void isolateStem(EngineSnapshot& snapshot, int trackId);
// Normalise is for one mix only: each stem normalised alone would lose its level against the others.
bool normaliseApplies(bool stems) noexcept;
// The files a Range choice makes. Song / Selection: one, at `path` (startBeat..endBeat is the
// selection). Regions: one per region id that exists, each at "<path without extension> -
// <region name>.<extension>" (a name used twice gets " (2)", and "/" in a name becomes "-").
// Empty when there is nothing to render. With stems, each of those becomes one file per stem
// track: "<file without extension> - <track name>.<extension>" (same name rules).
std::vector<Job> jobs(const Project& project, Range range, double startBeat, double endBeat,
                      const std::vector<int>& regionIds, std::string_view path, double tailSeconds, double bpm,
                      bool stems = false);
// Why Export did not start for that choice.
std::string cannotStartMessage(Range range, bool songEmpty, bool stems = false);
// The same, working out from the project whether there is anything (or any stem track) to export.
std::string cannotStartMessage(const Project& project, Range range, bool stems);
// "Region 2 of 5" (or "Stem 2 of 5") while a queue of several files runs; "" for one file.
std::string queueText(int index, int count, bool stems = false);
// A queue's overall progress: file `index` of `count`, `rendered` of the way through it.
double queueProgress(int index, int count, double rendered) noexcept;

// Renders the song and writes the file. `progress` gets 0..1 of the render now and then;
// `cancelled` is asked during and after the render. Runs on a worker thread; the snapshot's
// processors must not be used meanwhile.
Result exportSong(std::unique_ptr<EngineSnapshot> snapshot, const songrender::Options& render,
                  const FileOptions& file, const std::function<void(double)>& progress,
                  const std::function<bool()>& cancelled);

// Renders the jobs one after another (one snapshot each, the same count), each from a fresh start
// (every processor reset first), and writes each file. `started` is told which file begins.
Result exportQueue(std::vector<std::unique_ptr<EngineSnapshot>> snapshots, const std::vector<Job>& jobs,
                   const FileOptions& file, const std::function<void(int)>& started,
                   const std::function<void(double)>& progress, const std::function<bool()>& cancelled);

} // namespace exportdialog
