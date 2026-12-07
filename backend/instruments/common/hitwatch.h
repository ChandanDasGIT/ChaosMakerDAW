#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

class Processor;

// A drum kit's pads hit since the last look (the acoustic kit or the electronic one), to light
// them; a new kit (a new track, a buffer change) is taken as it is, without lighting anything.
class HitWatch {
public:
    static constexpr int PollMs = 33;
    std::vector<std::pair<int, int>> look(const std::shared_ptr<Processor>& instrument);   // key, velocity
    void restart() { m_watched.reset(); }   // the next look starts from the counts as they are

private:
    std::weak_ptr<Processor> m_watched;
    std::array<std::uint32_t, 128> m_seen{};
};
