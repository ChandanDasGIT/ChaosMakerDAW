#pragma once

#include "topBar/appSettings/updateDialog/appupdate.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The update dialog's rules: whether a release is offered, how a download carries on or starts
// over, what the dialog says and offers at each point, and the texts of what went wrong.
namespace appupdate {

std::string userAgent(std::string_view running);
constexpr int CheckTimeoutMs = 15000, DownloadTimeoutMs = 30000, InstallTimeoutMs = 300000;

bool canInstall(Kind kind, bool found, bool hasAsset);   // false: only the release's page

// "Check now": not asked, under way, this is the newest, GitHub not reached, a newer one found.
enum class CheckState { None, Checking, Latest, Failed, Found };
std::string checkStateName(CheckState state);

// GitHub's answer: `anyVersion` also offers a skipped version and one without this copy's kind
// of file (its page then). Nothing changes while an update is under way.
enum class Answer { NotReached, Busy, Latest, NothingToInstall, Offer };
Answer releaseAnswer(const std::optional<Release>& release, bool busy, std::string_view running, bool anyVersion,
                     std::string_view skipped, Kind kind);
const Asset* installAsset(const Release& release, Kind kind);   // nullptr when none
// What "Check now" then says (`report`), or the state left as it is (a startup check).
CheckState checkStateAfter(Answer answer, bool report, CheckState current);

std::string startProblem(const Asset& asset);            // "" when it can be downloaded
bool restartPart(std::int64_t partSize, std::int64_t assetSize);       // longer than the file
bool serverSentWhole(std::int64_t offset, int httpStatus);             // the whole file, not the rest
int percent(std::int64_t done, std::int64_t size);
enum class DownloadEnd { Done, Retry, Failed };
DownloadEnd downloadEnd(bool networkOk, int httpStatus, std::int64_t size, std::int64_t expected, bool retried);

inline constexpr std::string_view NotSaved = "Could not save the download.";
inline constexpr std::string_view DownloadFailed = "The download failed. Try again.";
inline constexpr std::string_view Damaged = "The download was damaged. Try again.";
inline constexpr std::string_view CannotInstall = "This copy of Chaos Maker cannot install updates.";
inline constexpr std::string_view NotUnpacked = "Could not unpack the update.";
inline constexpr std::string_view NoInstaller = "The update has no installer.";
inline constexpr std::string_view InstallerName = "install-app.sh";
inline constexpr std::string_view AppImageNext = ".ChaosMaker-update.AppImage";
inline constexpr std::string_view PartSuffix = ".part";
std::string installerFailed(std::string_view reason);
std::string appImageNotReplaced(std::string_view appImage);

// What the dialog shows.
struct DialogState {
    bool found = false, downloading = false, installing = false, installed = false, unfinished = false;
    bool canInstall = false, hasNotes = false;
    std::string error, version, running;
    CheckState check = CheckState::None;
    int progress = 0;
};
enum class Action { Update, Restart, CheckAgain };
struct Dialog {
    std::string title, text, progressText, laterText, actionText;
    bool closable = true, notes = false, progress = false, error = false;
    bool skip = false, page = false, later = true, action = false;
    double progressFill = 0.0;
    Action act = Action::Update;
};
Dialog dialog(const DialogState& state);

} // namespace appupdate
