#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The app's own updates: what GitHub says the newest release is, which of its files this copy of
// the app installs, and whether a download is that file. The network and the install itself are
// the wrapper's (updateDialogWrap).
namespace appupdate {

constexpr const char* LatestUrl = "https://api.github.com/repos/ChandanDasGIT/ChaosMakerDAW/releases/latest";
constexpr const char* ReleasePage = "https://github.com/ChandanDasGIT/ChaosMakerDAW/releases/latest";

struct Asset {
    std::string name;
    std::string url;
    std::int64_t size = 0;
    std::string sha256;     // "" when GitHub gave none: such a file is never installed
};

struct Release {
    std::string version;    // "0.2", from the tag "v0.2"
    std::string pageUrl;
    std::string notes;      // what's new (Markdown, as written on the release)
    std::vector<Asset> assets;

    const Asset* asset(std::string_view suffix) const;   // the file whose name ends so
};

// GitHub's "latest release" answer; nothing when it is not one or its tag is not a version.
std::optional<Release> parseRelease(std::string_view json);

std::string versionOfTag(std::string_view tag);          // "v0.2" -> "0.2"; "" if not a version
bool isNewer(std::string_view version, std::string_view running);   // 0.10 > 0.9, 0.1.0 == 0.1

// How this copy of the app was installed, which decides what an update replaces.
enum class Kind {
    None,       // a build of the source, Flatpak...: only told about updates
    AppImage,   // the AppImage file is swapped
    Tarball,    // install-app.sh's copy in ~/.local/opt/ChaosMaker: the new tarball's installer runs
};
// `appImage`: $APPIMAGE (empty when not one); `programFolder`: where the program is.
Kind installKind(std::string_view appImage, bool appImageFolderWritable, std::string_view programFolder,
                 std::string_view home, bool flatpak);
std::string assetSuffix(Kind kind);                      // "" for None

// Downloads wait as "<version>-<asset name>": a leftover is one for this version or older.
std::string downloadName(std::string_view version, std::string_view assetName);
bool isLeftover(std::string_view fileName, std::string_view running);

// The file is the asset: its size and SHA-256 match (never without a checksum).
bool fileMatches(const std::string& path, const Asset& asset);

} // namespace appupdate
