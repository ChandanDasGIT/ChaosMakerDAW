#include "testkit.h"

#include "common/midi/midievent.h"

#include <algorithm>
#include <vector>

TEST(midibuffer, refuses_events_when_full)
{
    MidiBuffer buffer;
    int added = 0;
    while (buffer.add(MidiEvent{})) ++added;
    CHECK(added == 1024);
    CHECK(buffer.events().size() == 1024);

    buffer.clear();
    CHECK(buffer.events().empty());
}

TEST(midibuffer, sort_gives_the_same_order_as_a_stable_sort)
{
    // The order sort() promises: by offset; at one offset all-notes-off, then note-offs, then the rest;
    // otherwise as added.
    const auto rank = [](const MidiEvent& e) {
        if ((e.status & 0xF0) == 0xB0 && e.data1 == 123) return 3;
        if ((e.status & 0xF0) == 0x80 || ((e.status & 0xF0) == 0x90 && e.data2 == 0)) return 2;
        return 1;
    };
    const std::uint8_t statuses[] = {0x90, 0x80, 0xB0, 0xE0};
    unsigned seed = 12345;
    const auto next = [&seed] { seed = seed * 1103515245u + 12345u; return (seed >> 16) & 0x7fff; };
    for (int round = 0; round < 200; ++round) {
        MidiBuffer buffer;
        std::vector<MidiEvent> expected;
        const int count = round == 0 ? 1024 : int(next() % 64);
        for (int i = 0; i < count; ++i) {
            const auto status = statuses[next() % 4];
            // data1 counts the events, so equal events can be told apart.
            MidiEvent e{int(next() % 8), status, std::uint8_t(status == 0xB0 && next() % 2 ? 123 : i % 128), std::uint8_t(next() % 3 * 60)};
            buffer.add(e);
            expected.push_back(e);
        }
        std::stable_sort(expected.begin(), expected.end(), [&](const MidiEvent& a, const MidiEvent& b) {
            return a.offset != b.offset ? a.offset < b.offset : rank(a) > rank(b);
        });
        buffer.sort();
        const auto sorted = buffer.events();
        bool same = sorted.size() == expected.size();
        for (std::size_t i = 0; same && i < sorted.size(); ++i)
            same = sorted[i].offset == expected[i].offset && sorted[i].status == expected[i].status
                && sorted[i].data1 == expected[i].data1 && sorted[i].data2 == expected[i].data2;
        CHECK(same);
    }
}
