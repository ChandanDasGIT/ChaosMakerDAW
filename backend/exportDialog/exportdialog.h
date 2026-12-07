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

// "wav16", "wav24", "wav32f" or "mp3".
bool isFormat(std::string_view format);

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
// What to render: the time selection, or (none) the whole song, plus a tail of 0..10 s.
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

// One file of an export: what to render and where it goes.
struct Job {
    songrender::Options render;
    std::string path;
};
// The files a Range choice makes. Song / Selection: one, at `path` (startBeat..endBeat is the
// selection). Regions: one per region id that exists, each at "<path without extension> -
// <region name>.<extension>" (a name used twice gets " (2)", and "/" in a name becomes "-").
// Empty when there is nothing to render.
std::vector<Job> jobs(const Project& project, Range range, double startBeat, double endBeat,
                      const std::vector<int>& regionIds, std::string_view path, double tailSeconds, double bpm);
// Why Export did not start for that choice.
std::string cannotStartMessage(Range range, bool songEmpty);
// "Region 2 of 5" while a queue of several files runs; "" for one file.
std::string queueText(int index, int count);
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
