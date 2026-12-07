#include "topBar/appSettings/updateDialog/updateflow.h"

#include <algorithm>

namespace appupdate {

std::string userAgent(std::string_view running) { return "ChaosMaker/" + std::string(running); }

bool canInstall(Kind kind, bool found, bool hasAsset) { return kind != Kind::None && (!found || hasAsset); }

std::string checkStateName(CheckState state)
{
    switch (state) {
    case CheckState::Checking: return "checking";
    case CheckState::Latest: return "latest";
    case CheckState::Failed: return "failed";
    case CheckState::Found: return "found";
    case CheckState::None: break;
    }
    return {};
}

const Asset* installAsset(const Release& release, Kind kind)
{
    const std::string suffix = assetSuffix(kind);
    return suffix.empty() ? nullptr : release.asset(suffix);
}

Answer releaseAnswer(const std::optional<Release>& release, bool busy, std::string_view running, bool anyVersion,
                     std::string_view skipped, Kind kind)
{
    if (!release) return Answer::NotReached;
    if (busy) return Answer::Busy;
    if (!isNewer(release->version, running) || (!anyVersion && release->version == skipped)) return Answer::Latest;
    if (!assetSuffix(kind).empty() && !installAsset(*release, kind) && !anyVersion) return Answer::NothingToInstall;
    return Answer::Offer;
}

CheckState checkStateAfter(Answer answer, bool report, CheckState current)
{
    if (!report) return current;
    switch (answer) {
    case Answer::NotReached: return CheckState::Failed;
    case Answer::Latest: return CheckState::Latest;
    case Answer::Offer: return CheckState::Found;
    case Answer::Busy:
    case Answer::NothingToInstall: break;
    }
    return current;
}

std::string startProblem(const Asset& asset)
{
    return asset.sha256.empty() ? "This update cannot be checked, so it is not installed. Get it from its page." : "";
}

bool restartPart(std::int64_t partSize, std::int64_t assetSize) { return partSize > assetSize; }
bool serverSentWhole(std::int64_t offset, int httpStatus) { return offset > 0 && httpStatus == 200; }
int percent(std::int64_t done, std::int64_t size)
{
    return size > 0 ? int(std::min<std::int64_t>(100, done * 100 / size)) : 0;
}

DownloadEnd downloadEnd(bool networkOk, int httpStatus, std::int64_t size, std::int64_t expected, bool retried)
{
    if (networkOk && size == expected) return DownloadEnd::Done;
    // A part the server cannot carry on from (too long, or another file): once more from the start.
    if (!retried && (httpStatus == 416 || networkOk)) return DownloadEnd::Retry;
    return DownloadEnd::Failed;
}

std::string installerFailed(std::string_view reason)
{
    return reason.empty() ? "The update's installer failed." : "The update's installer failed: " + std::string(reason);
}
std::string appImageNotReplaced(std::string_view appImage)
{
    return "Could not replace the AppImage (" + std::string(appImage) + ").";
}

Dialog dialog(const DialogState& s)
{
    Dialog d;
    const bool busy = s.downloading || s.installing;
    const bool failed = !s.error.empty() || s.unfinished;
    const bool checkFailed = s.check == CheckState::Failed;
    const bool checkOnly = !s.found || s.check == CheckState::Checking || s.check == CheckState::Latest || checkFailed;
    const std::string available = "Version " + s.version + " is available. You have version " + s.running + ".";
    const std::string notInstalled = "Version " + s.version + " did not install: this is still version " + s.running + ".";

    d.closable = !busy;
    d.title = checkOnly ? "Updates"
        : s.installed ? "Version " + s.version + " is installed"
        : s.installing ? "Installing version " + s.version
        : s.downloading ? "Downloading version " + s.version
        : s.unfinished ? "The update did not finish"
        : "Update available";
    d.text = s.check == CheckState::Checking ? "Looking for a new version..."
        : s.check == CheckState::Latest ? "Chaos Maker " + s.running + " is the newest version."
        : checkFailed ? "Could not reach GitHub. Check the internet connection and try again."
        : !s.found ? ""
        : s.installed ? "Restart Chaos Maker to use it. Unsaved changes are asked about first."
        : busy ? ""
        : s.unfinished ? notInstalled + (s.canInstall ? " Try again, or get it from its page." : " Get it from its page.")
        : s.canInstall ? available
        : available + " Get it from its page.";
    d.notes = s.hasNotes && !checkOnly && !busy && !s.installed && !s.unfinished;
    d.progress = busy && !checkOnly;
    d.progressFill = s.installing ? 1.0 : s.progress / 100.0;
    d.progressText = s.installing ? "Checking and installing..." : std::to_string(s.progress) + " %";
    d.error = !s.error.empty() && !checkOnly;
    d.skip = !checkOnly && !failed && !busy && !s.installed;
    d.page = !checkOnly && !busy && !s.installed && (failed || !s.canInstall);
    d.later = !s.installing;
    d.laterText = s.downloading ? "Cancel" : checkOnly ? "Close" : "Later";
    d.action = checkFailed || (!checkOnly && !busy && (s.installed || s.canInstall));
    d.act = checkFailed ? Action::CheckAgain : s.installed ? Action::Restart : Action::Update;
    d.actionText = checkFailed ? "Try again" : s.installed ? "Restart now" : failed ? "Try again" : "Update";
    return d;
}

} // namespace appupdate
