#include "topBar/appSettings/updateDialog/appupdate.h"

#include "topBar/appSettings/updateDialog/sha256.h"

#include <algorithm>
#include <filesystem>
#include <nlohmann/json.hpp>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace appupdate {
namespace {

// "0.10.2" -> {0, 10, 2}; empty when it is not one
std::vector<long> parts(std::string_view version)
{
    std::vector<long> out;
    long value = -1;
    for (const char c : version) {
        if (c >= '0' && c <= '9') {
            if (value > 100000000) return {};
            value = (value < 0 ? 0 : value * 10) + (c - '0');
        } else if (c == '.' && value >= 0) {
            out.push_back(value);
            value = -1;
        } else {
            return {};
        }
    }
    if (value < 0) return {};
    out.push_back(value);
    return out;
}

std::string text(const json& object, const char* key)
{
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

} // namespace

const Asset* Release::asset(std::string_view suffix) const
{
    for (const Asset& a : assets)
        if (a.name.size() >= suffix.size() && a.name.compare(a.name.size() - suffix.size(), suffix.size(), suffix) == 0)
            return &a;
    return nullptr;
}

std::optional<Release> parseRelease(std::string_view body)
{
    const json release = json::parse(body, nullptr, false);
    if (release.is_discarded() || !release.is_object()) return std::nullopt;
    Release out;
    out.version = versionOfTag(text(release, "tag_name"));
    if (out.version.empty()) return std::nullopt;
    out.pageUrl = text(release, "html_url");
    out.notes = text(release, "body");
    const auto assets = release.find("assets");
    if (assets == release.end() || !assets->is_array()) return out;
    for (const json& item : *assets) {
        if (!item.is_object()) continue;
        Asset a;
        a.name = text(item, "name");
        a.url = text(item, "browser_download_url");
        if (const auto size = item.find("size"); size != item.end() && size->is_number_integer()) a.size = size->get<std::int64_t>();
        const std::string digest = text(item, "digest");                 // "sha256:<hex>"
        if (digest.size() == 7 + 64 && digest.rfind("sha256:", 0) == 0
            && std::all_of(digest.begin() + 7, digest.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))
            a.sha256 = digest.substr(7);
        if (!a.name.empty() && !a.url.empty() && a.size > 0) out.assets.push_back(std::move(a));
    }
    return out;
}

std::string versionOfTag(std::string_view tag)
{
    if (!tag.empty() && tag.front() == 'v') tag.remove_prefix(1);
    return parts(tag).empty() ? std::string() : std::string(tag);
}

bool isNewer(std::string_view version, std::string_view running)
{
    std::vector<long> a = parts(version), b = parts(running);
    if (a.empty() || b.empty()) return false;
    a.resize(std::max(a.size(), b.size()), 0);
    b.resize(a.size(), 0);
    return a > b;
}

Kind installKind(std::string_view appImage, bool appImageFolderWritable, std::string_view programFolder,
                 std::string_view home, bool flatpak)
{
    if (flatpak) return Kind::None;
    if (!appImage.empty()) return appImageFolderWritable ? Kind::AppImage : Kind::None;
    const auto normal = [](const fs::path& path) {               // without a trailing slash
        fs::path out = path.lexically_normal();
        return out.has_filename() ? out : out.parent_path();
    };
    if (!home.empty() && normal(fs::path(programFolder)) == normal(fs::path(home) / ".local/opt/ChaosMaker/usr/bin"))
        return Kind::Tarball;
    return Kind::None;
}

std::string assetSuffix(Kind kind)
{
    switch (kind) {
    case Kind::AppImage: return "-x86_64.AppImage";
    case Kind::Tarball: return "-linux-x86_64.tar.xz";
    case Kind::None: break;
    }
    return {};
}

std::string downloadName(std::string_view version, std::string_view assetName)
{
    return std::string(version) + "-" + std::string(assetName);
}

bool isLeftover(std::string_view fileName, std::string_view running)
{
    const auto dash = fileName.find('-');
    return !isNewer(fileName.substr(0, dash), running);
}

bool fileMatches(const std::string& path, const Asset& asset)
{
    if (asset.sha256.empty()) return false;
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || std::int64_t(size) != asset.size) return false;
    const auto sum = Sha256::ofFile(path);
    return sum && *sum == asset.sha256;
}

} // namespace appupdate
