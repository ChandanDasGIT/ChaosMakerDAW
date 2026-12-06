#include "samplekits.h"

#include <cstdlib>
#include <filesystem>

namespace fs = std::filesystem;

std::string samplekits::userFolder()
{
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data)
        return (fs::path(data) / "ChaosMaker/sample-kits").string();
    if (const char* home = std::getenv("HOME"); home && *home)
        return (fs::path(home) / ".local/share/ChaosMaker/sample-kits").string();
    return {};
}

namespace {
// The first `relative` that exists in the program's folder or up to three folders above it.
fs::path besideProgram(const fs::path& relative, bool folder)
{
    std::error_code error;
    const fs::path exe = fs::read_symlink("/proc/self/exe", error);
    if (error) return {};
    fs::path dir = exe.parent_path();
    for (int up = 0; up < 4 && !dir.empty(); ++up) {
        const fs::path candidate = dir / relative;
        if (folder ? fs::is_directory(candidate, error) : fs::is_regular_file(candidate, error)) return candidate;
        if (dir == dir.root_path()) break;
        dir = dir.parent_path();
    }
    return {};
}
}

std::string samplekits::folder()
{
    if (const char* env = std::getenv("CHAOSMAKER_SAMPLE_KITS"); env && *env) return env;
    if (const auto inTree = besideProgram("resources/sample-kits", true); !inTree.empty()) return inTree.string();
    std::error_code error;
    const auto user = userFolder();
    return !user.empty() && fs::is_directory(user, error) ? user : std::string();
}

std::string samplekits::downloadScript()
{
    std::error_code error;
    const fs::path exe = fs::read_symlink("/proc/self/exe", error);
    if (!error && fs::is_regular_file(exe.parent_path() / "get-sample-kits.sh", error))
        return (exe.parent_path() / "get-sample-kits.sh").string();
    return besideProgram("packaging/linux/get-sample-kits.sh", false).string();
}
