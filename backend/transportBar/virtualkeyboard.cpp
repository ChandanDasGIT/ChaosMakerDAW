#include "transportBar/virtualkeyboard.h"

#include <algorithm>

namespace {
bool midi(int note) { return note >= 0 && note <= 127; }
}

std::vector<VirtualKeyboard::Note> VirtualKeyboard::press(int note, int velocity)
{
    std::vector<Note> out;
    if (!midi(note)) return out;
    if (m_held[std::size_t(note)]) out.push_back({note, 0, false});
    m_held[std::size_t(note)] = true;
    out.push_back({note, std::clamp(velocity, 1, 127), true});
    return out;
}

std::vector<VirtualKeyboard::Note> VirtualKeyboard::release(int note)
{
    if (!held(note)) return {};
    m_held[std::size_t(note)] = false;
    return {{note, 0, false}};
}

std::vector<VirtualKeyboard::Note> VirtualKeyboard::releaseAll()
{
    std::vector<Note> out;
    for (int note = 0; note < 128; ++note)
        for (const auto& n : release(note)) out.push_back(n);
    return out;
}

bool VirtualKeyboard::held(int note) const noexcept { return midi(note) && m_held[std::size_t(note)]; }
