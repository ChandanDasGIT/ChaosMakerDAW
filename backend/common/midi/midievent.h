#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

struct MidiEvent {
    int offset = 0;                                       // sample inside this block
    std::uint8_t status = 0, data1 = 0, data2 = 0;

    // A note on (channel 1, velocity as given) or off.
    static MidiEvent note(int note, int velocity, bool on) noexcept
    {
        return {0, std::uint8_t(on ? 0x90 : 0x80), std::uint8_t(note), std::uint8_t(velocity)};
    }
};

// Fixed size, so it never allocates. Processors may read and rewrite it: ChordPlayer does.
class MidiBuffer {
public:
    void clear() noexcept { m_count = 0; }
    bool add(const MidiEvent& event) noexcept {
        if (m_count == m_events.size()) return false;
        m_events[m_count++] = event;
        return true;
    }
    std::span<const MidiEvent> events() const noexcept { return {m_events.data(), m_count}; }
    std::span<MidiEvent> events() noexcept { return {m_events.data(), m_count}; }

    // Stable, in place: std::stable_sort would take heap memory on the audio thread.
    void sort() noexcept {
        const auto before = [](const MidiEvent& a, const MidiEvent& b) {
            if (a.offset != b.offset) return a.offset < b.offset;
            auto priority = [](const MidiEvent& e) {
                if ((e.status & 0xF0) == 0xB0 && e.data1 == 123) return 3; // all notes off first
                if ((e.status & 0xF0) == 0x80 || ((e.status & 0xF0) == 0x90 && e.data2 == 0)) return 2; // note-off
                return 1; // note-on and others
            };
            return priority(a) > priority(b);
        };
        for (std::size_t i = 1; i < m_count; ++i) {
            const MidiEvent event = m_events[i];
            std::size_t j = i;
            for (; j > 0 && before(event, m_events[j - 1]); --j) m_events[j] = m_events[j - 1];
            m_events[j] = event;
        }
    }

private:
    std::array<MidiEvent, 1024> m_events{};
    std::size_t m_count = 0;
};
