#include "testkit.h"
#include "topBar/appSettings/updateDialog/appupdate.h"
#include "topBar/appSettings/updateDialog/sha256.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace appupdate;

TEST(appupdate, sha256_matches_the_standard_vectors)
{
    CHECK(Sha256::ofText("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Sha256::ofText("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Sha256::ofText("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")
          == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // A million "a", fed in uneven pieces across the 64-byte blocks.
    Sha256 hash;
    const std::string piece(997, 'a');
    std::size_t left = 1000000;
    while (left > 0) { const std::size_t n = std::min(left, piece.size()); hash.add(piece.data(), n); left -= n; }
    CHECK(hash.hex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(appupdate, versions_compare_by_number)
{
    CHECK(versionOfTag("v0.2") == "0.2" && versionOfTag("1.10.3") == "1.10.3");
    CHECK(versionOfTag("sample-kits").empty() && versionOfTag("v0.2-rc1").empty() && versionOfTag("v").empty()
          && versionOfTag("v1..2").empty() && versionOfTag("").empty());
    CHECK(isNewer("0.10", "0.9") && isNewer("0.2", "0.1") && isNewer("1.0.1", "1"));
    CHECK(!isNewer("0.1", "0.1") && !isNewer("0.1.0", "0.1") && !isNewer("0.1", "0.2") && !isNewer("", "0.1")
          && !isNewer("0.2", "abc"));
}

TEST(appupdate, a_release_gives_its_version_notes_and_checked_files)
{
    const std::string answer = R"({"tag_name":"v0.2","html_url":"https://example.invalid/v0.2","body":"New: strings",
        "assets":[{"name":"ChaosMaker-0.2-x86_64.AppImage","browser_download_url":"https://example.invalid/a","size":1234,
                   "digest":"sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
                  {"name":"ChaosMaker-0.2-linux-x86_64.tar.xz","browser_download_url":"https://example.invalid/t","size":99},
                  {"name":"broken","size":5},
                  {"name":"ChaosMaker-0.2-other","browser_download_url":"https://example.invalid/o","size":7,"digest":"sha256:XYZ"}]})";
    const auto release = parseRelease(answer);
    CHECK(release.has_value());
    if (!release) return;
    CHECK(release->version == "0.2" && release->notes == "New: strings" && release->pageUrl == "https://example.invalid/v0.2");
    CHECK(release->assets.size() == 3);
    const Asset* appImage = release->asset(assetSuffix(Kind::AppImage));
    CHECK(appImage && appImage->size == 1234 && appImage->sha256.size() == 64);
    const Asset* tarball = release->asset(assetSuffix(Kind::Tarball));
    CHECK(tarball && tarball->sha256.empty());                   // no digest: never installed
    CHECK(release->asset("-other")->sha256.empty());             // not a SHA-256
    CHECK(!release->asset(".exe"));

    CHECK(!parseRelease(R"({"tag_name":"sample-kits","assets":[]})"));      // a kit release
    CHECK(!parseRelease("not json") && !parseRelease("[]") && !parseRelease(R"({"tag_name":5})"));
    CHECK(parseRelease(R"({"tag_name":"v1.0"})")->assets.empty());
}

TEST(appupdate, the_kind_of_copy_decides_what_is_replaced)
{
    CHECK(installKind("/home/u/Apps/ChaosMaker.AppImage", true, "/tmp/.mount_x/usr/bin", "/home/u", false) == Kind::AppImage);
    CHECK(installKind("/opt/ChaosMaker.AppImage", false, "/tmp/.mount_x/usr/bin", "/home/u", false) == Kind::None);
    CHECK(installKind("", false, "/home/u/.local/opt/ChaosMaker/usr/bin", "/home/u", false) == Kind::Tarball);
    CHECK(installKind("", false, "/home/u/.local/opt/ChaosMaker/usr/bin/", "/home/u/", false) == Kind::Tarball);
    CHECK(installKind("", false, "/home/u/src/ProjectDAW/build", "/home/u", false) == Kind::None);
    CHECK(installKind("", false, "/home/u/.local/opt/ChaosMaker/usr/bin", "/home/u", true) == Kind::None);
    CHECK(installKind("", false, "/home/u/.local/opt/ChaosMaker/usr/bin", "", false) == Kind::None);
    CHECK(assetSuffix(Kind::None).empty());
}

TEST(appupdate, downloads_are_checked_and_old_ones_cleared)
{
    CHECK(downloadName("0.2", "ChaosMaker-0.2-x86_64.AppImage") == "0.2-ChaosMaker-0.2-x86_64.AppImage");
    CHECK(isLeftover("0.1-ChaosMaker-0.1-x86_64.AppImage", "0.1") && isLeftover("0.0.9-x", "0.1"));
    CHECK(!isLeftover("0.2-ChaosMaker-0.2-x86_64.AppImage", "0.1") && !isLeftover("0.2-ChaosMaker-0.2-x86_64.AppImage.part", "0.1"));
    CHECK(isLeftover("junk", "0.1"));

    const fs::path folder = fs::temp_directory_path() / ("chaosmaker-appupdate-" + std::to_string(::getpid()));
    fs::create_directories(folder);
    const std::string path = (folder / "file").string();
    { std::ofstream(path, std::ios::binary) << "abc"; }
    Asset asset{"file", "u", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"};
    CHECK(fileMatches(path, asset));
    Asset wrongSize = asset; wrongSize.size = 4;
    Asset wrongSum = asset; wrongSum.sha256[0] = 'c';
    Asset noSum = asset; noSum.sha256.clear();
    CHECK(!fileMatches(path, wrongSize) && !fileMatches(path, wrongSum) && !fileMatches(path, noSum));
    CHECK(!fileMatches((folder / "missing").string(), asset));
    fs::remove_all(folder);
}
