#include "acousticWrap.h"
#include "instruments/common/librarystatus.h"
#include "instruments/drums/acoustic/drumkit.h"
#include "instruments/drums/acoustic/drumkitlibrary.h"
#include "instruments/drums/acoustic/drummap.h"
#include "wrapper/common/engine/engineController.h"
#include "wrapper/common/trackListModelWrap.h"

#include <QVariantMap>

AcousticWrap::AcousticWrap(QObject* parent)
    : QObject(parent)
{
    // The kit loads in the background: look again until it is ready or known to be missing.
    m_statusTimer.setInterval(librarystatus::PollMs);
    connect(&m_statusTimer, &QTimer::timeout, this, &AcousticWrap::pollStatus);
    m_statusTimer.start();
    pollStatus();
    m_hitTimer.setInterval(HitWatch::PollMs);
    connect(&m_hitTimer, &QTimer::timeout, this, &AcousticWrap::pollHits);
}

QObject* AcousticWrap::engine() const
{
    return m_engine;
}

void AcousticWrap::setEngine(QObject* engine)
{
    auto* controller = qobject_cast<EngineController*>(engine);
    if (controller == m_engine) return;
    m_engine = controller;
    m_watch.restart();
    emit engineChanged();
}

void AcousticWrap::setWatchHits(bool watch)
{
    if (watch == m_watchHits) return;
    m_watchHits = watch;
    m_watch.restart();                                      // start from the counts as they are
    if (watch) { pollHits(); m_hitTimer.start(); } else { m_hitTimer.stop(); }
    emit watchHitsChanged();
}

QVariantMap AcousticWrap::partKeys() const
{
    QVariantMap keys;
    for (const auto& pad : drummap::pads())
        keys.insert(QString::fromUtf8(pad.id.data(), qsizetype(pad.id.size())), pad.key);
    return keys;
}

QString AcousticWrap::partName(int key) const
{
    const auto name = drummap::nameOf(key);
    return QString::fromUtf8(name.data(), qsizetype(name.size()));
}

void AcousticWrap::play(int key, int velocity)
{
    if (!m_engine || !valid()) return;
    m_engine->sendLiveNoteOn(m_trackId, key, velocity);
    emit played(key, velocity);
}

int AcousticWrap::strike(int key, int rimKey, double distance)
{
    const auto hit = drumkit::pictureHit(key, rimKey, distance);
    play(hit.key, hit.velocity);
    return hit.key;
}

void AcousticWrap::strikePad(int key)
{
    play(key, drumkit::PadVelocity);
}

void AcousticWrap::stop(int key)
{
    if (m_engine && valid()) m_engine->sendLiveNoteOff(m_trackId, key);
}

void AcousticWrap::pollHits()
{
    if (!m_engine || !valid()) return;
    for (const auto& [key, velocity] : m_watch.look(m_engine->trackInstrument(m_trackId))) emit hit(key, velocity);
}

QObject* AcousticWrap::trackModel() const
{
    return m_trackModel;
}

void AcousticWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_trackModel) return;
    if (m_trackModel) disconnect(m_trackModel, nullptr, this, nullptr);
    m_trackModel = tracks;
    if (m_trackModel) {
        connect(m_trackModel, &TrackListModelWrap::drumKitChanged, this, [this](int id) {
            if (id == m_trackId) reload();
        });
        // Loading a project or bringing a track back replaces the settings without a signal.
        connect(m_trackModel, &TrackListModelWrap::projectChanged, this, &AcousticWrap::reload);
        connect(m_trackModel, &QObject::destroyed, this, &AcousticWrap::reload);
    }
    emit trackModelChanged();
    reload();
}

void AcousticWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    m_trackId = id;
    m_watch.restart();                                      // another track's kit: new counts
    emit trackIdChanged();
    reload();
}

bool AcousticWrap::valid() const
{
    return m_trackModel && m_trackModel->drumKit(m_trackId) != nullptr;
}

void AcousticWrap::reload()
{
    const auto* stored = m_trackModel ? m_trackModel->drumKit(m_trackId) : nullptr;
    m_s = stored ? *stored : drumkit::Settings{};
    emit settingsChanged();
}

bool AcousticWrap::commit(const drumkit::Settings& settings)
{
    // setDrumKit sanitises and emits drumKitChanged (reloading every panel on the track). Reload
    // here too: a value clamped back to what was stored emits nothing, but the control that
    // sent it must still snap back.
    const bool ok = m_trackModel->setDrumKit(m_trackId, settings);
    reload();
    return ok;
}

QString AcousticWrap::room() const
{
    return QString::fromUtf8(drumkit::roomName(m_s.room));
}

void AcousticWrap::setRoom(const QString& name)
{
    drumkit::Room room;
    if (!drumkit::roomFromName(name.toStdString(), room)) return;
    edit([room](auto& s) { s.room = room; });
}

bool AcousticWrap::resetToDefaults()
{
    return valid() && commit(drumkit::Settings{});
}

QVariantList AcousticWrap::rooms() const
{
    QVariantList list;
    for (const auto& room : drumkit::roomChoices())
        list.append(QVariantMap{{"id", QString::fromUtf8(room.id.data(), qsizetype(room.id.size()))},
                                {"title", QString::fromUtf8(room.title.data(), qsizetype(room.title.size()))}});
    return list;
}

void AcousticWrap::pollStatus()
{
    const auto page = librarystatus::of(*drumkit::Library::shared());
    const QString status = QString::fromStdString(page.text);
    const bool missing = page.missing;
    if (page.settled) m_statusTimer.stop();
    if (status == m_status && missing == m_missing) return;
    m_status = status;
    m_missing = missing;
    emit kitStatusChanged();
}
