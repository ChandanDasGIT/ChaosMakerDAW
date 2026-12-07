#pragma once

#include <string>
#include <string_view>
#include <vector>

// The file picker's rules: what a folder's crumb and a drive are called, which mounted disks it
// offers, file name suffixes and the "Audio (*.wav *.mp3)" filters.
namespace filepicker {

// A folder's crumb: a root shows as "/" or "C:", another folder by its name.
std::string crumbName(std::string_view absolutePath, bool root, std::string_view folderName);
// Windows: "Data (D:)", or the letter without a label. Elsewhere: only other disks and USB
// sticks (under /mnt, /media, /run/media), named by their label or their folder.
std::string driveName(std::string_view label, std::string_view root);
bool offersVolume(std::string_view root);
std::string volumeName(std::string_view displayName, std::string_view root);

std::string withSuffix(std::string_view name, std::string_view suffix);   // "song" + "wav" -> "song.wav"
std::vector<std::string> filterPatterns(std::string_view filter);         // "Audio (*.wav *.mp3)" -> *.wav, *.mp3
std::string filterLabel(std::string_view filter);                         // -> "Audio"
bool matchesFilter(std::string_view name, const std::vector<std::string>& patterns);   // * and ?, any case

} // namespace filepicker
