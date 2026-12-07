#pragma once

#include <array>
#include <vector>

// The on-screen keyboard's held notes: a key pressed again restarts its note, a release ends
// only a held note, and everything held can be let go at once. Each call gives the notes to send.
class VirtualKeyboard {
public:
    struct Note {
        int note = 0, velocity = 0;
        bool on = false;
    };
    std::vector<Note> press(int note, int velocity);
    std::vector<Note> release(int note);
    std::vector<Note> releaseAll();
    bool held(int note) const noexcept;

private:
    std::array<bool, 128> m_held{};
};
