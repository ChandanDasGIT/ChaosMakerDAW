#pragma once
#include <cstddef>
#include <optional>
#include <vector>

// The order the engine renders tracks in: a folder after the tracks in it (they
// play into it) and a track after the tracks it listens to (sidechain keys). Among the tracks
// free to go, the list's order. Pure logic over rows.
namespace trackorder {

// parentRow[row]: the row of the folder it is in, or -1. keyRows[row]: the rows it listens to.
// Nothing when the rows wait on each other in a loop.
std::optional<std::vector<std::size_t>> renderOrder(const std::vector<int>& parentRow,
                                                    const std::vector<std::vector<std::size_t>>& keyRows);

} // namespace trackorder
