#include "groovePanelWrap.h"
#include "instruments/drums/groovePanel/drumgroove.h"
#include "instruments/common/instrumentcatalog.h"
#include "wrapper/common/engine/engineController.h"
#include "wrapper/common/trackListModelWrap.h"

#include <QStandardPaths>
#include <QVariantMap>

#include <algorithm>
#include <cmath>


GroovePanelWrap::GroovePanelWrap(QObject* parent)
    : QObject(parent)
{
}

QObject* GroovePanelWrap::engine() const { return m_engine; }

void GroovePanelWrap::setEngine(QObject* engine)
{
    auto* controller = qobject_cast<EngineController*>(engine);
    if (controller == m_engine) return;
    if (m_engine) disconnect(m_engine, nullptr, this, nullptr);
    m_engine = controller;
    if (m_engine) connect(m_engine, &EngineController::meterChanged, this, &GroovePanelWrap::groovesChanged);
    emit engineChanged();
    emit groovesChanged();
}

groovechoice::Meter GroovePanelWrap::meter() const
{
    return groovechoice::meterAt(m_trackModel && m_engine ? &m_trackModel->project().tempo() : nullptr,
                                 m_engine ? m_engine->positionBeats() : 0.0,
                                 m_engine ? m_engine->numerator() : 4, m_engine ? m_engine->denominator() : 4);
}

GroovePanelWrap::~GroovePanelWrap() = default;

QObject* GroovePanelWrap::trackModel() const { return m_trackModel; }

void GroovePanelWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_trackModel) return;
    if (m_trackModel) disconnect(m_trackModel, nullptr, this, nullptr);
    m_trackModel = tracks;
    if (m_trackModel) {
        connect(m_trackModel, &TrackListModelWrap::clipsChanged, this, &GroovePanelWrap::trackChanged);
        connect(m_trackModel, &TrackListModelWrap::selectedClipChanged, this, &GroovePanelWrap::trackChanged);
    }
    emit trackModelChanged();
    emit trackChanged();
}

void GroovePanelWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    m_trackId = id;
    emit trackIdChanged();
    emit trackChanged();
}

bool GroovePanelWrap::valid() const
{
    if (!m_trackModel) return false;
    const auto* track = m_trackModel->project().findTrack(m_trackId);
    return track && instrumentcatalog::isDrumKit(track->type);
}

QString GroovePanelWrap::folder() const
{
    if (!m_folder.isEmpty()) return m_folder;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QLatin1Char('/') + QString::fromUtf8(groovechoice::FolderName.data(), qsizetype(groovechoice::FolderName.size()));
}

void GroovePanelWrap::setFolder(const QString& folder)
{
    if (folder == m_folder) return;
    m_folder = folder;
    m_store.reset();
    emit groovesChanged();
}

GrooveStore& GroovePanelWrap::store() const
{
    if (!m_store) m_store = std::make_unique<GrooveStore>(folder().toStdString());
    return *m_store;
}

QString GroovePanelWrap::projectMeter() const
{
    return QString::fromStdString(meter().text());
}

QVariantList GroovePanelWrap::grooves() const
{
    const auto m = meter();
    QVariantList list;
    for (const auto& g : groovechoice::listed(store().all(), m)) {
        list.append(QVariantMap{
            {QStringLiteral("name"), QString::fromStdString(g.name)},
            {QStringLiteral("meter"), QString::fromStdString(g.meterText())},
            {QStringLiteral("numerator"), g.numerator},
            {QStringLiteral("denominator"), g.denominator},
            {QStringLiteral("bars"), g.bars},
            {QStringLiteral("factory"), g.factory},
            {QStringLiteral("matchesProject"), groovechoice::matches(g, m)},
        });
    }
    return list;
}

int GroovePanelWrap::selectedClipOnTrack() const
{
    if (!valid()) return -1;
    return groovechoice::savableClip(m_trackModel->domain(), m_trackId);
}

bool GroovePanelWrap::canSaveClip() const { return selectedClipOnTrack() >= 0; }

bool GroovePanelWrap::fail(const QString& message)
{
    m_lastError = message;
    emit lastErrorChanged();
    return false;
}

void GroovePanelWrap::succeed()
{
    if (m_lastError.isEmpty()) return;
    m_lastError.clear();
    emit lastErrorChanged();
}

int GroovePanelWrap::addToTrack(const QString& name, int bars)
{
    const auto groove = valid() ? store().find(name.toStdString()) : std::nullopt;
    if (const auto problem = groovechoice::insertProblem(valid(), groove.has_value(), name.toStdString(), bars); !problem.empty()) {
        fail(QString::fromStdString(problem));
        return -1;
    }
    const double start = groovechoice::insertBeat(m_trackModel->project().tempo(), m_engine ? m_engine->positionBeats() : 0.0);
    const int clip = m_trackModel->addPatternClipAtBeat(m_trackId, start, bars * groove->barBeats(),
                                                        drumgroove::repeated(*groove, bars));
    if (clip < 0) { fail(QString::fromUtf8(groovechoice::NotAdded.data(), qsizetype(groovechoice::NotAdded.size()))); return -1; }
    succeed();
    return clip;
}

bool GroovePanelWrap::saveSelectedClip(const QString& name, bool replace)
{
    const int clip = selectedClipOnTrack();
    if (clip < 0) return fail(QString::fromUtf8(groovechoice::SelectClip.data(), qsizetype(groovechoice::SelectClip.size())));
    const auto& tracks = m_trackModel->domain();
    const auto m = meter();
    std::string error;
    auto groove = drumgroove::fromClip(name.toStdString(), tracks.clipNotes(m_trackId, clip),
                                       tracks.clipLengthBeats(m_trackId, clip), m.numerator, m.denominator, error);
    if (!groove) return fail(QString::fromStdString(error));
    if (!store().save(std::move(*groove), replace, error)) return fail(QString::fromStdString(error));
    succeed();
    emit groovesChanged();
    return true;
}

bool GroovePanelWrap::renameGroove(const QString& name, const QString& newName)
{
    std::string error;
    if (!store().rename(name.toStdString(), newName.toStdString(), error)) return fail(QString::fromStdString(error));
    succeed();
    emit groovesChanged();
    return true;
}

bool GroovePanelWrap::removeGroove(const QString& name)
{
    std::string error;
    if (!store().remove(name.toStdString(), error)) return fail(QString::fromStdString(error));
    succeed();
    emit groovesChanged();
    return true;
}

bool GroovePanelWrap::exists(const QString& name) const
{
    return store().find(name.toStdString()).has_value();
}

void GroovePanelWrap::refresh() { emit groovesChanged(); }
