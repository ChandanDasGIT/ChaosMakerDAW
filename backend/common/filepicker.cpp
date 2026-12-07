#include "common/filepicker.h"

#include <cctype>

namespace filepicker {

namespace {
char lower(char c) { return char(std::tolower(static_cast<unsigned char>(c))); }
bool startsWith(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
bool endsWithNoCase(std::string_view s, std::string_view p)
{
    if (s.size() < p.size()) return false;
    for (std::size_t i = 0; i < p.size(); ++i)
        if (lower(s[s.size() - p.size() + i]) != lower(p[i])) return false;
    return true;
}
std::string trimmed(std::string_view s)
{
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    return std::string(s.substr(first, s.find_last_not_of(" \t") - first + 1));
}
bool wildcard(std::string_view name, std::string_view pattern)
{
    std::size_t n = 0, p = 0, star = std::string_view::npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || lower(pattern[p]) == lower(name[n]))) { ++n; ++p; }
        else if (p < pattern.size() && pattern[p] == '*') { star = p++; mark = n; }
        else if (star != std::string_view::npos) { p = star + 1; n = ++mark; }
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}
} // namespace

std::string crumbName(std::string_view path, bool root, std::string_view folderName)
{
    if (!root) return std::string(folderName);
    if (path == "/") return "/";
    return std::string(!path.empty() && path.back() == '/' ? path.substr(0, path.size() - 1) : path);
}

std::string driveName(std::string_view label, std::string_view root)
{
    const std::string letter(root.substr(0, 2));
    return label.empty() ? letter : std::string(label) + " (" + letter + ")";
}

bool offersVolume(std::string_view root)
{
    return startsWith(root, "/mnt/") || startsWith(root, "/media/") || startsWith(root, "/run/media/");
}

std::string volumeName(std::string_view displayName, std::string_view root)
{
    if (!displayName.empty() && displayName != root) return std::string(displayName);
    const auto slash = root.rfind('/');
    return std::string(slash == std::string_view::npos ? root : root.substr(slash + 1));
}

std::string withSuffix(std::string_view name, std::string_view suffix)
{
    const std::string_view clean = !suffix.empty() && suffix.front() == '.' ? suffix.substr(1) : suffix;
    if (name.empty() || clean.empty() || endsWithNoCase(name, "." + std::string(clean))) return std::string(name);
    return std::string(name) + "." + std::string(clean);
}

std::vector<std::string> filterPatterns(std::string_view filter)
{
    std::string_view list = filter;
    if (const auto open = filter.find('('); open != std::string_view::npos)
        if (const auto close = filter.find(')', open); close != std::string_view::npos)
            list = filter.substr(open + 1, close - open - 1);
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= list.size()) {
        const auto end = list.find(' ', start);
        const auto part = list.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (!part.empty()) out.emplace_back(part);
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return out;
}

std::string filterLabel(std::string_view filter)
{
    const auto bracket = filter.find('(');
    return trimmed(bracket != std::string_view::npos && bracket > 0 ? filter.substr(0, bracket) : filter);
}

bool matchesFilter(std::string_view name, const std::vector<std::string>& patterns)
{
    for (const auto& pattern : patterns)
        if (wildcard(name, pattern)) return true;
    return false;
}

} // namespace filepicker
