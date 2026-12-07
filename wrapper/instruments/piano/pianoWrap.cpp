#include "pianoWrap.h"
#include "instruments/piano/piano.h"
#include "instruments/piano/pianolibrary.h"
#include "instruments/common/librarystatus.h"
#include "common/midi/notenames.h"
#include "wrapper/common/engine/engineController.h"
#include "wrapper/common/trackListModelWrap.h"

PianoWrap::PianoWrap(QObject* parent)
    : QObject(parent)
{
    // The piano loads in the background: look again until it is ready or known to be missing.
    m_statusTimer.setInterval(librarystatus::PollMs);
    connect(&m_statusTimer, &QTimer::timeout, this, &PianoWrap::pollStatus);
    m_statusTimer.start();
    pollStatus();
    m_keyTimer.setInterval(PianoWatch::PollMs);
    connect(&m_keyTimer, &QTimer::timeout, this, &PianoWrap::pollKeys);
}

QObject* PianoWrap::trackModel() const
{
    return m_trackModel;
}

void PianoWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_trackModel) return;
    if (m_trackModel) disconnect(m_trackModel, nullptr, this, nullptr);
    m_trackModel = tracks;
    if (m_trackModel) {
        connect(m_trackModel, &TrackListModelWrap::pianoChanged, this, [this](int id) {
            if (id == m_trackId) reload();
        });
        // Loading a project or bringing a track back replaces the settings without a signal.
        connect(m_trackModel, &TrackListModelWrap::projectChanged, this, &PianoWrap::reload);
        connect(m_trackModel, &QObject::destroyed, this, &PianoWrap::reload);
    }
    emit trackModelChanged();
    reload();
}

void PianoWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    m_trackId = id;
    m_watch.restart();                                      // another track's piano: new counts
    emit trackIdChanged();
    reload();
}

bool PianoWrap::valid() const
{
    return m_trackModel && m_trackModel->piano(m_trackId) != nullptr;
}

void PianoWrap::reload()
{
    const auto* stored = m_trackModel ? m_trackModel->piano(m_trackId) : nullptr;
    m_s = stored ? *stored : piano::Settings{};
    emit settingsChanged();
}

bool PianoWrap::commit(const piano::Settings& settings)
{
    // setPiano sanitises and emits pianoChanged (reloading every panel on the track). Reload
    // here too: a value clamped back to what was stored emits nothing, but the control that
    // sent it must still snap back.
    const bool ok = m_trackModel->setPiano(m_trackId, settings);
    reload();
    return ok;
}

bool PianoWrap::resetToDefaults()
{
    return valid() && commit(piano::Settings{});
}

QObject* PianoWrap::engine() const
{
    return m_engine;
}

void PianoWrap::setEngine(QObject* engine)
{
    auto* controller = qobject_cast<EngineController*>(engine);
    if (controller == m_engine) return;
    m_engine = controller;
    m_watch.restart();
    emit engineChanged();
}

void PianoWrap::setWatchKeys(bool watch)
{
    if (watch == m_watchKeys) return;
    m_watchKeys = watch;
    m_watch.restart();                                      // start from the counts as they are
    if (watch) { pollKeys(); m_keyTimer.start(); } else { m_keyTimer.stop(); }
    emit watchKeysChanged();
}

void PianoWrap::play(int key, int velocity)
{
    if (!m_engine || !valid()) return;
    m_engine->sendLiveNoteOn(m_trackId, key, velocity);
    emit played(key, velocity);
}

void PianoWrap::stop(int key)
{
    if (m_engine && valid()) m_engine->sendLiveNoteOff(m_trackId, key);
}

void PianoWrap::setPedalDown(bool down)
{
    if (!m_engine || !valid()) return;
    m_engine->sendLiveControl(m_trackId, Piano::SustainController, Piano::pedalValue(down));
    emit pedalSent(down);
}

QString PianoWrap::noteName(int key) const
{
    return QString::fromStdString(notenames::name(key));
}

void PianoWrap::pollKeys()
{
    if (!m_engine || !valid()) return;
    const auto seen = m_watch.look(m_engine->trackInstrument(m_trackId));
    if (!seen.piano) return;
    for (const auto& [key, velocity] : seen.struck) emit struck(key, velocity);
    QVariantMap down;
    for (const auto& [key, velocity] : seen.down) down.insert(QString::number(key), velocity);
    const int pedal = seen.pedal;
    if (down == m_keysDown && pedal == m_pedal) return;
    m_keysDown = down;
    m_pedal = pedal;
    emit keysChanged();
}

void PianoWrap::pollStatus()
{
    const auto page = librarystatus::of(*piano::Library::shared());
    const QString status = QString::fromStdString(page.text);
    const bool missing = page.missing;
    if (page.settled) m_statusTimer.stop();
    if (status == m_status && missing == m_missing) return;
    m_status = status;
    m_missing = missing;
    emit statusChanged();
}
