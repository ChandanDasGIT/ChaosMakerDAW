#include "instruments/common/samplekitsdownload.h"

#include <cctype>
#include <cmath>
#include <regex>

namespace samplekits {

std::string stateName(DownloadState state)
{
    switch (state) {
    case DownloadState::Running: return "running";
    case DownloadState::Done: return "done";
    case DownloadState::Failed: return "failed";
    case DownloadState::Idle: break;
    }
    return "idle";
}

bool canStart(DownloadState state) { return state == DownloadState::Idle || state == DownloadState::Failed; }

std::string notRun(std::string_view script) { return "Could not run " + std::string(script) + "."; }

void keepTail(std::string& output)
{
    if (output.size() > 64 * 1024) output.erase(0, output.size() - 16 * 1024);
}

std::optional<double> progressIn(std::string_view output)
{
    static const std::regex percent(R"((\d{1,3}(?:\.\d+)?)\s*%)");
    const std::string tail(output.size() > 256 ? output.substr(output.size() - 256) : output);
    std::optional<double> latest;
    for (auto it = std::sregex_iterator(tail.begin(), tail.end(), percent); it != std::sregex_iterator(); ++it)
        latest = std::stod((*it)[1].str());
    if (!latest || *latest < 0 || *latest > 100) return std::nullopt;
    return *latest / 100.0;
}

std::string notInstalled(std::string_view output, bool normalExit, int exitCode)
{
    static const std::regex letters("[A-Za-z]{2,}");
    std::string reason;
    std::size_t end = output.size();
    while (end > 0 && reason.empty()) {
        const auto start = output.find_last_of("\r\n", end - 1);
        const std::size_t from = start == std::string_view::npos ? 0 : start + 1;
        const std::string line(output.substr(from, end - from));
        if (std::regex_search(line, letters)) {
            const auto first = line.find_first_not_of(" \t");
            reason = line.substr(first, line.find_last_not_of(" \t") - first + 1);
        }
        if (start == std::string_view::npos) break;
        end = start;
    }
    if (reason.empty())
        reason = normalExit ? "The download stopped (code " + std::to_string(exitCode) + ")." : "The download stopped.";
    return "Not installed: " + reason;
}

Row row(DownloadState state, double progress, std::string_view message)
{
    Row r;
    r.download = canStart(state);
    r.downloadText = state == DownloadState::Failed ? "Try again" : "Download sample kits";
    r.restart = state == DownloadState::Done;
    r.warning = state == DownloadState::Failed;
    r.message = state == DownloadState::Running && progress >= 0
        ? std::string(Downloading) + " " + std::to_string(int(std::lround(progress * 100))) + " %"
        : std::string(message);
    return r;
}

} // namespace samplekits
