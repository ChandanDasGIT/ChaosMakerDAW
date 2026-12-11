#include "exportdialog.h"

#include "common/audiofile/flacwriter.h"
#include "common/audiofile/mp3writer.h"
#include "common/audiofile/wavwriter.h"
#include "common/session/project.h"

#include <algorithm>
#include <cmath>

#include <exception>
#include <filesystem>

const std::vector<exportdialog::FormatChoice>& exportdialog::formats()
{
    static const std::vector<FormatChoice> list{
        {"wav16", "WAV 16-bit (dithered)", "wav", "WAV audio (*.wav)"},
        {"wav24", "WAV 24-bit", "wav", "WAV audio (*.wav)"},
        {"wav32f", "WAV 32-bit float", "wav", "WAV audio (*.wav)"},
        {"mp3", "MP3", "mp3", "MP3 audio (*.mp3)"},
        {"flac16", "FLAC 16-bit (dithered)", "flac", "FLAC audio (*.flac)"},
        {"flac24", "FLAC 24-bit", "flac", "FLAC audio (*.flac)"},
    };
    return list;
}

bool exportdialog::isFormat(std::string_view format)
{
    const auto& list = formats();
    return std::any_of(list.begin(), list.end(), [&](const FormatChoice& f) { return f.key == format; });
}

std::string exportdialog::fileFilter(std::string_view format)
{
    for (const auto& f : formats()) if (f.key == format) return f.filter;
    return formats().front().filter;
}

std::string exportdialog::baseName(std::string_view projectPath)
{
    const auto slash = projectPath.find_last_of('/');
    const auto name = slash == std::string_view::npos ? projectPath : projectPath.substr(slash + 1);
    if (name.empty()) return "Untitled";
    const auto dot = name.find_last_of('.');
    return std::string(dot == std::string_view::npos ? name : name.substr(0, dot));
}

std::string exportdialog::folder(std::string_view projectPath, std::string_view fallbackFolder)
{
    if (projectPath.empty()) return std::string(fallbackFolder);
    const auto slash = projectPath.find_last_of('/');
    return slash == std::string_view::npos ? std::string() : std::string(projectPath.substr(0, slash));
}

std::string exportdialog::withExtension(std::string_view path, std::string_view extension)
{
    const auto slash = path.find_last_of('/');
    const auto dot = path.find_last_of('.');
    const bool hasDot = dot != std::string_view::npos && (slash == std::string_view::npos || dot > slash);
    return std::string(hasDot ? path.substr(0, dot) : path) + "." + std::string(extension);
}

std::string exportdialog::cannotStartMessage(bool nothingToExport)
{
    return nothingToExport ? "There is nothing to export yet: the song has no clips."
                           : "Export can't start now (recording, or an export is already running).";
}

exportdialog::Result exportdialog::exportSong(std::unique_ptr<EngineSnapshot> snapshot,
                                              const songrender::Options& render, const FileOptions& file,
                                              const std::function<void(double)>& progress,
                                              const std::function<bool()>& cancelled)
{
    Result result;
    try {
        auto channels = songrender::render(std::move(snapshot), render, [&](double done) {
            progress(done);
            return !cancelled();
        });
        if (cancelled() || channels[0].empty()) {
            result.message = "Export cancelled.";
            return result;
        }
        if (file.normalise) songrender::normalise(channels, file.normalisePeakDb);
        if (file.format == "mp3") {
            audiofile::Mp3Options mp3;
            mp3.bitrateKbps = file.mp3Kbps;
            audiofile::writeMp3(file.path, channels, render.sampleRate, mp3);
        } else if (file.format == "flac16" || file.format == "flac24") {
            audiofile::writeFlac(file.path, channels, render.sampleRate, file.format == "flac16" ? 16 : 24);
        } else {
            audiofile::writeWav(file.path, channels, render.sampleRate,
                                file.format == "wav16"   ? audiofile::WavFormat::Int16
                                : file.format == "wav24" ? audiofile::WavFormat::Int24
                                                         : audiofile::WavFormat::Float32);
        }
        result.ok = true;
        result.message = "Exported " + std::filesystem::path(file.path).filename().string() + ".";
    } catch (const std::exception& e) {
        result.message = std::string("Export failed: ") + e.what();
    }
    return result;
}

namespace exportdialog {

double songEndBeats(const Project& project)
{
    double end = 0.0;
    for (const auto& track : project.tracks())
        for (const auto& clip : track->audioClips) end = std::max(end, project.tempo().beatAt(clip.start + clip.length));
    return end;
}

std::optional<songrender::Options> renderOptions(const Project& project, double startBeat, double endBeat,
                                                 double tailSeconds, double bpm)
{
    if (!(endBeat > startBeat)) { startBeat = 0.0; endBeat = songEndBeats(project); }
    if (!std::isfinite(startBeat) || !std::isfinite(endBeat) || startBeat < 0 || endBeat <= startBeat) return std::nullopt;
    const auto& tempo = project.tempo();
    const double rate = tempo.sampleRate() > 1000 ? tempo.sampleRate() : 48000.0;
    songrender::Options render;
    render.sampleRate = rate;
    render.start = tempo.sampleAt(startBeat);
    render.length = tempo.sampleAt(endBeat) - render.start;
    render.tail = std::llround(std::clamp(std::isfinite(tailSeconds) ? tailSeconds : MinTailSeconds, MinTailSeconds, MaxTailSeconds) * rate);
    render.bpm = bpm;
    render.masterVolume = project.masterVolume();
    render.masterMuted = project.masterMuted();
    if (render.length <= 0) return std::nullopt;
    return render;
}

std::vector<std::string> rangeNames(bool hasSelection, bool hasRegions)
{
    std::vector<std::string> names{"Whole song"};
    if (hasSelection) names.emplace_back("Time selection");
    if (hasRegions) names.emplace_back("Regions");
    return names;
}

Range rangeAt(int index, bool hasSelection, bool hasRegions)
{
    std::vector<Range> ranges{Range::Song};
    if (hasSelection) ranges.push_back(Range::Selection);
    if (hasRegions) ranges.push_back(Range::Regions);
    return index >= 0 && index < int(ranges.size()) ? ranges[std::size_t(index)] : Range::Song;
}

int defaultRange(bool hasSelection) { return hasSelection ? 1 : 0; }

namespace {
// "<base> - <name>", with "/" in the name made "-" and a name used twice given " (2)", " (3)" ...
std::string uniqueName(const std::string& base, std::string name, std::vector<std::string>& used)
{
    std::replace(name.begin(), name.end(), '/', '-');
    std::string file = base + " - " + name;
    for (int n = 2; std::find(used.begin(), used.end(), file) != used.end(); ++n)
        file = base + " - " + name + " (" + std::to_string(n) + ")";
    used.push_back(file);
    return file;
}

std::pair<std::string, std::string> splitExtension(std::string_view path)
{
    const auto slash = path.find_last_of('/');
    const auto dot = path.find_last_of('.');
    const bool hasDot = dot != std::string_view::npos && (slash == std::string_view::npos || dot > slash);
    return {std::string(hasDot ? path.substr(0, dot) : path), std::string(hasDot ? path.substr(dot) : std::string_view())};
}

std::vector<Job> mixJobs(const Project& project, Range range, double startBeat, double endBeat,
                         const std::vector<int>& regionIds, std::string_view path, double tailSeconds, double bpm);
} // namespace

std::vector<int> stemTracks(const Project& project)
{
    std::vector<int> ids;
    for (const auto& track : project.tracks())
        if (!track->isFolder() && !track->muted && !track->audioClips.empty()) ids.push_back(track->id);
    return ids;
}

void isolateStem(EngineSnapshot& snapshot, int trackId)
{
    auto& tracks = snapshot.tracks;
    std::vector<bool> keep(tracks.size(), false);
    auto at = std::find_if(tracks.begin(), tracks.end(), [&](const TrackRender& t) { return t.trackId == trackId; });
    while (at != tracks.end()) {
        keep[std::size_t(at - tracks.begin())] = true;
        const int bus = at->busOut;
        at = bus < 0 ? tracks.end()
                     : std::find_if(tracks.begin(), tracks.end(), [&](const TrackRender& t) { return t.busIn == bus; });
    }
    for (std::size_t i = 0; i < tracks.size(); ++i) tracks[i].soloed = keep[i];
    snapshot.masterEffects.clear();
}

bool normaliseApplies(bool stems) noexcept { return !stems; }

std::vector<Job> jobs(const Project& project, Range range, double startBeat, double endBeat,
                      const std::vector<int>& regionIds, std::string_view path, double tailSeconds, double bpm,
                      bool stems)
{
    auto mixes = mixJobs(project, range, startBeat, endBeat, regionIds, path, tailSeconds, bpm);
    if (!stems) return mixes;
    std::vector<Job> out;
    const auto ids = stemTracks(project);
    for (const auto& mix : mixes) {
        const auto [base, extension] = splitExtension(mix.path);
        std::vector<std::string> used;
        for (const int id : ids) {
            Job stem = mix;
            stem.stemTrack = id;
            stem.render.masterVolume = 1.0f;
            stem.render.masterMuted = false;
            stem.path = uniqueName(base, project.findTrack(id)->name, used) + extension;
            out.push_back(std::move(stem));
        }
    }
    return out;
}

namespace {
std::vector<Job> mixJobs(const Project& project, Range range, double startBeat, double endBeat,
                         const std::vector<int>& regionIds, std::string_view path, double tailSeconds, double bpm)
{
    std::vector<Job> out;
    if (range != Range::Regions) {
        if (range == Range::Song) startBeat = endBeat = 0.0;
        if (const auto render = renderOptions(project, startBeat, endBeat, tailSeconds, bpm)) out.push_back({*render, std::string(path)});
        return out;
    }
    const auto [base, extension] = splitExtension(path);   // ".wav", or none
    std::vector<std::string> used;
    for (const auto& region : project.markers().regions) {
        if (std::find(regionIds.begin(), regionIds.end(), region.id) == regionIds.end()) continue;
        const auto render = renderOptions(project, region.startBeat, region.endBeat, tailSeconds, bpm);
        if (!render) continue;
        out.push_back({*render, uniqueName(base, region.name, used) + extension});
    }
    return out;
}
} // namespace

std::string cannotStartMessage(Range range, bool songEmpty, bool stems)
{
    if (range == Range::Regions) return "Tick at least one region to export.";
    if (stems && songEmpty) return "There are no tracks to export as stems: none has clips (or they are muted).";
    return cannotStartMessage(range == Range::Song && songEmpty);
}

std::string cannotStartMessage(const Project& project, Range range, bool stems)
{
    return cannotStartMessage(range, stems ? stemTracks(project).empty() : songEndBeats(project) <= 0, stems);
}

std::string queueText(int index, int count, bool stems)
{
    return count > 1 ? std::string(stems ? "Stem " : "Region ") + std::to_string(index + 1) + " of " + std::to_string(count)
                     : std::string();
}

double queueProgress(int index, int count, double rendered) noexcept
{
    if (count <= 0) return 0.0;
    return (double(index) + std::clamp(rendered, 0.0, 1.0)) / double(count);
}

Result exportQueue(std::vector<std::unique_ptr<EngineSnapshot>> snapshots, const std::vector<Job>& jobs,
                   const FileOptions& file, const std::function<void(int)>& started,
                   const std::function<void(double)>& progress, const std::function<bool()>& cancelled)
{
    Result result;
    if (snapshots.size() != jobs.size() || jobs.empty()) { result.message = "Export failed: nothing to render."; return result; }
    const int count = int(jobs.size());
    for (int i = 0; i < count; ++i) {
        if (started) started(i);
        auto& snapshot = snapshots[std::size_t(i)];
        if (snapshot) for (const auto& processor : snapshot->keepProcessors) if (processor) processor->reset();
        const auto& job = jobs[std::size_t(i)];
        if (snapshot && job.stemTrack >= 0) isolateStem(*snapshot, job.stemTrack);
        FileOptions one = file;
        one.path = job.path;
        if (job.stemTrack >= 0) one.normalise = one.normalise && normaliseApplies(true);
        result = exportSong(std::move(snapshot), jobs[std::size_t(i)].render, one,
                            [&](double done) { progress(queueProgress(i, count, done)); }, cancelled);
        if (!result.ok) return result;
    }
    const bool stems = jobs.front().stemTrack >= 0;
    if (count > 1 || stems) result.message = "Exported " + std::to_string(count) + (stems ? (count == 1 ? " stem." : " stems.") : " regions.");
    return result;
}

double renderProgress(double rendered) noexcept { return rendered * 0.9; }
double finalProgress(bool ok) noexcept { return ok ? 1.0 : 0.0; }

} // namespace exportdialog
