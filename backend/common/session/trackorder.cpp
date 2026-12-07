#include "common/session/trackorder.h"

namespace trackorder {

std::optional<std::vector<std::size_t>> renderOrder(const std::vector<int>& parentRow,
                                                    const std::vector<std::vector<std::size_t>>& keyRows)
{
    const std::size_t n = parentRow.size();
    std::vector<std::vector<std::size_t>> before(n);       // before[row]: rows that wait for it
    std::vector<int> waits(n, 0);
    const auto edge = [&](std::size_t first, std::size_t then) {
        if (first >= n || then >= n || first == then) return;
        before[first].push_back(then);
        ++waits[then];
    };
    for (std::size_t row = 0; row < n; ++row) {
        if (parentRow[row] >= 0) edge(row, std::size_t(parentRow[row]));
        if (row < keyRows.size()) for (const auto key : keyRows[row]) edge(key, row);
    }
    std::vector<std::size_t> order;
    std::vector<bool> done(n, false);
    while (order.size() < n) {
        std::size_t next = n;
        for (std::size_t row = 0; row < n; ++row)
            if (!done[row] && waits[row] == 0) { next = row; break; }
        if (next == n) return std::nullopt;                // a loop
        done[next] = true;
        order.push_back(next);
        for (const auto then : before[next]) --waits[then];
    }
    return order;
}

} // namespace trackorder
