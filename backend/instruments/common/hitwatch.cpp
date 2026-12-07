#include "instruments/common/hitwatch.h"

#include "instruments/drums/acoustic/drumkit.h"
#include "instruments/drums/acoustic/drummap.h"
#include "instruments/drums/electronic/electrodrums.h"
#include "instruments/drums/electronic/electromap.h"

namespace {
template <typename Kit, typename Pads>
void collect(const Kit& kit, const Pads& pads, bool fresh, std::array<std::uint32_t, 128>& seen,
             std::vector<std::pair<int, int>>& out)
{
    for (const auto& pad : pads) {
        const auto hits = kit.hits(pad.key);
        auto& last = seen[std::size_t(pad.key)];
        if (!fresh && hits.count != last) out.emplace_back(pad.key, hits.velocity);
        last = hits.count;
    }
}
} // namespace

std::vector<std::pair<int, int>> HitWatch::look(const std::shared_ptr<Processor>& instrument)
{
    std::vector<std::pair<int, int>> out;
    const auto* acoustic = dynamic_cast<const DrumKit*>(instrument.get());
    const auto* electronic = dynamic_cast<const ElectroDrums*>(instrument.get());
    if (!acoustic && !electronic) return out;
    const bool fresh = m_watched.lock() != instrument;
    m_watched = instrument;
    if (acoustic) collect(*acoustic, drummap::pads(), fresh, m_seen, out);
    if (electronic) collect(*electronic, electromap::pads(), fresh, m_seen, out);
    return out;
}
