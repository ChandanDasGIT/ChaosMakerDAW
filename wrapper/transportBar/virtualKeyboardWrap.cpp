#include "virtualKeyboardWrap.h"

#include "common/midi/notenames.h"
#include "wrapper/common/engine/audioEngineWrap.h"
#include "common/engine/audioengine.h"

#include <algorithm>

VirtualKeyboardWrap::VirtualKeyboardWrap(QObject* parent)
    : QObject(parent)
{
}

VirtualKeyboardWrap::~VirtualKeyboardWrap()
{
    releaseAll();
}

void VirtualKeyboardWrap::setEngine(QObject* engine)
{
    if (engine == m_engine) return;
    releaseAll();                                           // the old engine gets its note-offs
    m_engine = engine;
    emit engineChanged();
}

void VirtualKeyboardWrap::noteOn(int note, int velocity) { send(m_keys.press(note, velocity)); }
void VirtualKeyboardWrap::noteOff(int note) { send(m_keys.release(note)); }
void VirtualKeyboardWrap::releaseAll() { send(m_keys.releaseAll()); }

QString VirtualKeyboardWrap::noteName(int note) const
{
    return QString::fromStdString(notenames::name(note));
}

void VirtualKeyboardWrap::send(const std::vector<VirtualKeyboard::Note>& notes)
{
    auto* wrapper = qobject_cast<AudioEngineWrap*>(m_engine.data());
    auto* engine = wrapper ? wrapper->engine() : nullptr;
    for (const auto& n : notes) {
        if (engine) engine->sendKeyboardMidi(MidiEvent::note(n.note, n.velocity, n.on));
        emit noteSent(n.note, n.velocity, n.on);
    }
}
