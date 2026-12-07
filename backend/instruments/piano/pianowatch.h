#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

class Processor;

// What the piano page lights: the keys struck since the last look (a key struck twice in
// between still shows), the keys held with their velocity, and the pedal. The live piano is a
// Piano track's own or the one a Chords track plays through; a new one (a new track, a buffer
// change) is taken as it is, without striking anything.
class PianoWatch {
public:
    static constexpr int PollMs = 33;
    struct Seen {
        bool piano = false;                          // the instrument plays a piano
        std::vector<std::pair<int, int>> struck;     // key, velocity (at least 1)
        std::vector<std::pair<int, int>> down;       // key, velocity
        int pedal = 0;
    };
    Seen look(const std::shared_ptr<Processor>& instrument);
    void restart() { m_watched.reset(); }   // the next look starts from the counts as they are

private:
    std::weak_ptr<Processor> m_watched;
    std::array<std::uint32_t, 128> m_seen{};
};
