#include "exportdialog.h"

#include "common/audiofile/mp3writer.h"
#include "common/audiofile/wavwriter.h"
#include "common/session/project.h"

#include <algorithm>
#include <cmath>

#include <exception>
#include <filesystem>

bool exportdialog::isFormat(std::string_view format)
{
    return format == "wav16" || format == "wav24" || format == "wav32f" || format == "mp3";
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
    render.tail = std::llround(std::clamp(std::isfinite(tailSeconds) ? tailSeconds : 0.0, 0.0, 10.0) * rate);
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

std::vector<Job> jobs(const Project& project, Range range, double startBeat, double endBeat,
                      const std::vector<int>& regionIds, std::string_view path, double tailSeconds, double bpm)
{
    std::vector<Job> out;
    if (range != Range::Regions) {
        if (range == Range::Song) startBeat = endBeat = 0.0;
        if (const auto render = renderOptions(project, startBeat, endBeat, tailSeconds, bpm)) out.push_back({*render, std::string(path)});
        return out;
    }
    const auto slash = path.find_last_of('/');
    const auto dot = path.find_last_of('.');
    const bool hasDot = dot != std::string_view::npos && (slash == std::string_view::npos || dot > slash);
    const std::string base(hasDot ? path.substr(0, dot) : path);
    const std::string extension(hasDot ? path.substr(dot) : std::string_view());   // ".wav", or none
    std::vector<std::string> used;
    for (const auto& region : project.markers().regions) {
        if (std::find(regionIds.begin(), regionIds.end(), region.id) == regionIds.end()) continue;
        const auto render = renderOptions(project, region.startBeat, region.endBeat, tailSeconds, bpm);
        if (!render) continue;
        std::string name = region.name;
        std::replace(name.begin(), name.end(), '/', '-');
        std::string file = base + " - " + name;
        for (int n = 2; std::find(used.begin(), used.end(), file) != used.end(); ++n)
            file = base + " - " + name + " (" + std::to_string(n) + ")";
        used.push_back(file);
        out.push_back({*render, file + extension});
    }
    return out;
}

std::string cannotStartMessage(Range range, bool songEmpty)
{
    if (range == Range::Regions) return "Tick at least one region to export.";
    return cannotStartMessage(range == Range::Song && songEmpty);
}

std::string queueText(int index, int count)
{
    return count > 1 ? "Region " + std::to_string(index + 1) + " of " + std::to_string(count) : std::string();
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
        FileOptions one = file;
        one.path = jobs[std::size_t(i)].path;
        result = exportSong(std::move(snapshot), jobs[std::size_t(i)].render, one,
                            [&](double done) { progress(queueProgress(i, count, done)); }, cancelled);
        if (!result.ok) return result;
    }
    if (count > 1) result.message = "Exported " + std::to_string(count) + " regions.";
    return result;
}

double renderProgress(double rendered) noexcept { return rendered * 0.9; }
double finalProgress(bool ok) noexcept { return ok ? 1.0 : 0.0; }

} // namespace exportdialog
