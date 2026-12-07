#include "typingKeyWrap.h"
#include "wrapper/common/engine/audioEngineWrap.h"
#include "common/engine/audioengine.h"

#include <QGuiApplication>
#include <QInputMethodQueryEvent>
#include <QKeyEvent>
#include <QWindow>

#include <array>

namespace {

// The layout's character for a key event, or 0.
char layoutKey(const QKeyEvent* event)
{
    const int key = event->key();
    char c = 0;
    if (key >= Qt::Key_A && key <= Qt::Key_Z) c = char('a' + (key - Qt::Key_A));
    else if (key >= Qt::Key_0 && key <= Qt::Key_9) c = char('0' + (key - Qt::Key_0));
    else switch (key) {
        case Qt::Key_Tab: c = '\t'; break;
        case Qt::Key_Backspace: c = '\b'; break;
        case Qt::Key_Minus: c = '-'; break;
        case Qt::Key_Equal: c = '='; break;
        case Qt::Key_BracketLeft: c = '['; break;
        case Qt::Key_BracketRight: c = ']'; break;
        case Qt::Key_Backslash: c = '\\'; break;
        default: break;
    }
    return c;
}

bool playable(const QKeyEvent* event)
{
    return !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
}

// A text field (TextInput, TextEdit...) has the focus: typing must reach it.
bool typingIntoText()
{
    QObject* focus = QGuiApplication::focusObject();
    if (!focus) return false;
    QInputMethodQueryEvent query(Qt::ImEnabled);
    QCoreApplication::sendEvent(focus, &query);
    return query.value(Qt::ImEnabled).toBool();
}

} // namespace

TypingKeyWrap::TypingKeyWrap(QObject* parent)
    : QObject(parent)
{
    // Leaving the window (another app, a dialog elsewhere): nothing may keep sounding.
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::focusWindowChanged, this, [this](QWindow* window) {
            if (!window) releaseAll();
        });
}

TypingKeyWrap::~TypingKeyWrap()
{
    setEnabled(false);
}

void TypingKeyWrap::setEnabled(bool enabled)
{
    if (enabled == m_enabled) return;
    m_enabled = enabled;
    if (auto* app = QCoreApplication::instance()) {
        if (enabled) app->installEventFilter(this);
        else app->removeEventFilter(this);
    }
    if (!enabled) releaseAll();
    emit enabledChanged();
}

void TypingKeyWrap::setEngine(QObject* engine)
{
    if (engine == m_engine) return;
    releaseAll();                                           // the old engine gets its note-offs
    m_engine = engine;
    emit engineChanged();
}

void TypingKeyWrap::send(int note, int velocity, bool on)
{
    if (auto* wrapper = qobject_cast<AudioEngineWrap*>(m_engine.data()))
        if (auto* engine = wrapper->engine())
            engine->sendKeyboardMidi(MidiEvent::note(note, velocity, on));
    emit noteSent(note, velocity, on);
}

bool TypingKeyWrap::keysPlayChords() const
{
    const auto* wrapper = qobject_cast<AudioEngineWrap*>(m_engine.data());
    const auto* engine = wrapper ? wrapper->engine() : nullptr;
    return engine && engine->keysPlayChords();
}

void TypingKeyWrap::releaseAll()
{
    std::array<int, 128> notes{};
    const int count = m_keys.releaseAll(notes);
    for (int i = 0; i < count; ++i) send(notes[std::size_t(i)], 0, false);
}

bool TypingKeyWrap::eventFilter(QObject* watched, QEvent* event)
{
    const auto type = event->type();
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease && type != QEvent::ShortcutOverride)
        return false;
    const auto* key = static_cast<QKeyEvent*>(event);
    using Type = TypingKeyboard::KeyEvent::Type;
    TypingKeyboard::KeyEvent e;
    e.type = type == QEvent::KeyRelease ? Type::Release : type == QEvent::ShortcutOverride ? Type::ShortcutCheck : Type::Press;
    e.key = layoutKey(key);
    e.modifier = !playable(key);
    e.typingInText = e.key && typingIntoText();
    e.atWindow = watched->isWindowType();
    e.autoRepeat = key->isAutoRepeat();
    e.chords = keysPlayChords();
    const auto handled = m_keys.handle(e);
    switch (handled.action.kind) {
    case TypingKeyboard::Action::Kind::NoteOn: send(handled.action.note, handled.action.velocity, true); break;
    case TypingKeyboard::Action::Kind::NoteOff: send(handled.action.note, 0, false); break;
    case TypingKeyboard::Action::Kind::Changed: emit layoutChanged(); break;
    case TypingKeyboard::Action::Kind::None: break;
    }
    if (handled.taken && e.type == Type::ShortcutCheck) event->accept();
    return handled.taken;
}
