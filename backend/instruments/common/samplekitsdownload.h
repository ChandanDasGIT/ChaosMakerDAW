#pragma once

#include <optional>
#include <string>
#include <string_view>

// The "Download sample kits" button: when it may start, how far get-sample-kits.sh says it is,
// why it stopped, and what the button row shows.
namespace samplekits {

enum class DownloadState { Idle, Running, Done, Failed };
std::string stateName(DownloadState state);          // "idle", "running", "done", "failed"
bool canStart(DownloadState state);

inline constexpr int ScriptStopMs = 2000;
inline constexpr std::string_view ScriptMissing = "The download script (get-sample-kits.sh) is missing from this copy of Chaos Maker.";
inline constexpr std::string_view Downloading = "Downloading the sample kits...";
inline constexpr std::string_view Installed = "Sample kits installed. Restart Chaos Maker to use them.";
std::string notRun(std::string_view script);

// The script's output so far, kept to its end; the last percent its download bar printed
// (curl's "####   42.3%", wget's " 42%[==>  ]") as 0..1.
void keepTail(std::string& output);
std::optional<double> progressIn(std::string_view output);
// Why it stopped: the output's last line with words in it (not a progress bar), else the code.
std::string notInstalled(std::string_view output, bool normalExit, int exitCode);

struct Row {
    bool download = false, restart = false, warning = false;
    std::string downloadText, message;
};
Row row(DownloadState state, double progress, std::string_view message);

} // namespace samplekits
