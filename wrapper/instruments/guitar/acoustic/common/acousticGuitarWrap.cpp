#include "acousticGuitarWrap.h"
#include "instruments/guitar/acoustic/common/acousticlibrary.h"
#include "wrapper/common/trackListModelWrap.h"

AcousticGuitarWrap::AcousticGuitarWrap(QString trackType, std::shared_ptr<acousticguitar::Library> library, QObject* parent)
    : QObject(parent), m_trackType(std::move(trackType)), m_library(std::move(library))
{
    // The guitar loads in the background: look again until it is ready or known to be missing.
    m_statusTimer.setInterval(250);
    connect(&m_statusTimer, &QTimer::timeout, this, &AcousticGuitarWrap::pollStatus);
    m_statusTimer.start();
    pollStatus();
}

QObject* AcousticGuitarWrap::trackModel() const
{
    return m_trackModel;
}

void AcousticGuitarWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_trackModel) return;
    if (m_trackModel) disconnect(m_trackModel, nullptr, this, nullptr);
    m_trackModel = tracks;
    if (m_trackModel) {
        connect(m_trackModel, &TrackListModelWrap::acousticGuitarChanged, this, [this](int id) {
            if (id == m_trackId) reload();
        });
        // Loading a project or bringing a track back replaces the settings without a signal.
        connect(m_trackModel, &TrackListModelWrap::projectChanged, this, &AcousticGuitarWrap::reload);
        connect(m_trackModel, &QObject::destroyed, this, &AcousticGuitarWrap::reload);
    }
    emit trackModelChanged();
    reload();
}

void AcousticGuitarWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    m_trackId = id;
    emit trackIdChanged();
    reload();
}

bool AcousticGuitarWrap::valid() const
{
    if (!m_trackModel || !m_trackModel->acousticGuitar(m_trackId)) return false;
    const auto* track = m_trackModel->domain().project().findTrack(m_trackId);
    return track && QString::fromStdString(track->type) == m_trackType;
}

void AcousticGuitarWrap::reload()
{
    const auto* stored = valid() ? m_trackModel->acousticGuitar(m_trackId) : nullptr;
    m_s = stored ? *stored : acousticguitar::Settings{};
    emit settingsChanged();
}

bool AcousticGuitarWrap::commit(const acousticguitar::Settings& settings)
{
    // setAcousticGuitar sanitises and emits acousticGuitarChanged (reloading every panel on the
    // track). Reload here too: a value clamped back to what was stored emits nothing, but the
    // control that sent it must still snap back.
    const bool ok = m_trackModel->setAcousticGuitar(m_trackId, settings);
    reload();
    return ok;
}

bool AcousticGuitarWrap::resetToDefaults()
{
    return valid() && commit(acousticguitar::Settings{});
}

QString AcousticGuitarWrap::releaseText(double release) const
{
    const double seconds = acousticguitar::releaseSeconds(release);
    return QString::number(seconds, 'f', seconds < 1.0 ? 2 : 1) + QStringLiteral(" s");
}

void AcousticGuitarWrap::pollStatus()
{
    if (!m_library) return;
    const auto state = m_library->state();
    using State = acousticguitar::Library::State;
    const QString status = state == State::Loading || state == State::Missing
                         ? QString::fromStdString(m_library->message()) : QString();
    const bool missing = state == State::Missing;
    if (state == State::Ready || missing) m_statusTimer.stop();
    if (status == m_status && missing == m_missing) return;
    m_status = status;
    m_missing = missing;
    emit statusChanged();
}
