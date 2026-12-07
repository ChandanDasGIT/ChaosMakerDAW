#include "drumAnalyzerWrap.h"

#include "instruments/drums/groovePanel/drumgroove.h"
#include "instruments/drums/groovePanel/groovestore.h"
#include "instruments/drums/groovePanel/groovechoice.h"
#include "common/session/project.h"
#include "common/session/tracklist.h"
#include "topBar/toolsMenu/common/analysedclip.h"
#include "topBar/toolsMenu/drumAnalyzer/drumplacement.h"
#include "wrapper/common/trackListModelWrap.h"

#include <QFutureWatcher>
#include <QStandardPaths>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrentRun>

namespace {

QString text(std::string_view v) { return QString::fromUtf8(v.data(), qsizetype(v.size())); }

} // namespace

DrumAnalyzerWrap::DrumAnalyzerWrap(QObject* parent) : QObject(parent) {}

DrumAnalyzerWrap::~DrumAnalyzerWrap()
{
    if (m_cancel) m_cancel->store(true);
}

QObject* DrumAnalyzerWrap::trackModel() const { return m_model; }

void DrumAnalyzerWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_model) return;
    if (m_model) disconnect(m_model, nullptr, this, nullptr);
    m_model = tracks;
    if (m_model) connect(m_model, &TrackListModelWrap::clipsChanged, this, &DrumAnalyzerWrap::clipChanged);
    emit trackModelChanged();
    emit clipChanged();
}

void DrumAnalyzerWrap::setClipId(int id)
{
    if (id == m_clipId) return;
    m_clipId = id;
    emit clipChanged();
}

const AudioClip* DrumAnalyzerWrap::clip() const
{
    return m_model ? analysis::findAudioClip(m_model->project(), m_clipId).clip : nullptr;
}

QString DrumAnalyzerWrap::clipLabel() const
{
    return m_model ? QString::fromStdString(analysis::clipLabel(m_model->domain(), m_clipId)) : QString();
}

QString DrumAnalyzerWrap::unavailableReason() const
{
    return QString::fromStdString(analysis::clipProblem(m_model ? &m_model->domain() : nullptr, m_clipId, analysis::MinSeconds,
                                                         analysis::SelectDrumClip));
}

void DrumAnalyzerWrap::setMessage(const QString& message)
{
    m_message = message;
    emit stateChanged();
}

bool DrumAnalyzerWrap::analyse()
{
    if (m_busy) return false;
    if (const auto why = unavailableReason(); !why.isEmpty()) { setMessage(why); return false; }
    const auto* c = clip();
    const double rate = m_model->project().tempo().sampleRate();
    auto audio = m_model->domain().ownerAudio(Project::clipEffectsId(c->id), c->start, c->start + c->length);
    if (audio.empty()) { setMessage(text(analysis::NoAudio)); return false; }
    m_analysedStart = c->start;
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    const int run = ++m_run;
    m_busy = true;
    m_progress = 0.0;
    m_message = text(analysis::Analysing);
    emit stateChanged();
    emit progressChanged();

    QPointer<DrumAnalyzerWrap> self(this);
    auto cancel = m_cancel;
    auto* watcher = new QFutureWatcher<std::optional<analysis::DrumAnalysis>>(this);
    connect(watcher, &QFutureWatcher<std::optional<analysis::DrumAnalysis>>::finished, this, [this, watcher, run] {
        watcher->deleteLater();
        if (run != m_run) return;                          // a later analysis took over
        auto result = watcher->result();
        m_busy = false;
        const bool cancelled = m_cancel && m_cancel->load();
        if (result) {
            m_result = std::move(result);
            m_message.clear();
            m_progress = 1.0;
            emit resultChanged();
        } else {
            m_message = text(cancelled ? analysis::Cancelled : analysis::NoBeatFound);
        }
        emit progressChanged();
        emit stateChanged();
        emit finished(m_result.has_value() && !cancelled);
    });
    watcher->setFuture(QtConcurrent::run([audio = std::move(audio), rate, cancel, self, run]() {
        analysis::Progress progress;
        progress.cancel = cancel.get();
        auto steps = std::make_shared<analysis::ProgressSteps>();
        progress.report = [self, run, steps](double value) {
            if (!steps->due(value)) return;
            QMetaObject::invokeMethod(self, [self, run, value] {
                if (!self || run != self->m_run || !self->m_busy) return;
                self->m_progress = value;
                emit self->progressChanged();
            }, Qt::QueuedConnection);
        };
        return analysis::analyseDrums(audio, rate, progress);
    }));
    return true;
}

void DrumAnalyzerWrap::cancel()
{
    if (m_cancel) m_cancel->store(true);
}

bool DrumAnalyzerWrap::retempo(double factor)
{
    if (!m_result || m_busy) return false;
    auto again = analysis::retempo(*m_result, factor);
    if (!again) { setMessage(text(analysis::TempoOutOfRange)); return false; }
    m_result = std::move(again);
    m_message.clear();
    emit resultChanged();
    emit stateChanged();
    return true;
}

double DrumAnalyzerWrap::bpm() const { return analysis::drumSummary(m_result ? &*m_result : nullptr).bpm; }
int DrumAnalyzerWrap::numerator() const { return analysis::drumSummary(m_result ? &*m_result : nullptr).numerator; }
int DrumAnalyzerWrap::denominator() const { return analysis::drumSummary(m_result ? &*m_result : nullptr).denominator; }
int DrumAnalyzerWrap::bars() const { return analysis::drumSummary(m_result ? &*m_result : nullptr).bars; }
int DrumAnalyzerWrap::kicks() const { return analysis::drumSummary(m_result ? &*m_result : nullptr).kicks; }
int DrumAnalyzerWrap::snares() const { return analysis::drumSummary(m_result ? &*m_result : nullptr).snares; }
int DrumAnalyzerWrap::hats() const { return analysis::drumSummary(m_result ? &*m_result : nullptr).hats; }
int DrumAnalyzerWrap::columnsPerBeat() const { return analysis::columnsPerBeat(m_result ? &*m_result : nullptr); }
int DrumAnalyzerWrap::previewColumns() const { return analysis::previewColumns(m_result ? &*m_result : nullptr); }

QVariantList DrumAnalyzerWrap::preview() const
{
    QVariantList cells;
    for (const auto& c : analysis::previewCells(m_result ? &*m_result : nullptr))
        cells.append(QVariantMap{{"row", c.row}, {"column", c.column}, {"velocity", c.velocity}});
    return cells;
}

QVariantList DrumAnalyzerWrap::targets() const
{
    QVariantList list;
    for (const auto& t : analysis::drumTargets(m_model ? &m_model->project() : nullptr))
        list.append(QVariantMap{{"id", t.id}, {"name", QString::fromStdString(t.name)}});
    return list;
}

bool DrumAnalyzerWrap::alignSong()
{
    if (!m_result || !m_model || m_busy) return false;
    // Where the clip is now: it may have been moved since it was analysed.
    const auto found = analysis::findAudioClip(m_model->project(), m_clipId);
    if (!found.clip) return false;
    const double rate = m_model->project().tempo().sampleRate();
    const auto moved = m_model->alignClipToBars(found.trackId, m_clipId,
                                                analysis::barLineSample(found.clip->start, m_result->pattern.firstBarSeconds, rate));
    if (!moved) return false;
    m_analysedStart = analysis::findAudioClip(m_model->project(), m_clipId).clip->start;   // where it sits now
    m_songMovedSeconds += double(*moved) / rate;
    return true;
}

QString DrumAnalyzerWrap::songMovedText()
{
    const double by = m_songMovedSeconds;
    m_songMovedSeconds = 0.0;
    return QString::fromStdString(analysis::songMovedText(by));
}

int DrumAnalyzerWrap::makeClip(int target)
{
    if (!m_model || m_busy) { setMessage(text(analysis::AnalyseFirst)); return -1; }
    auto plan = analysis::drumClipPlan(m_result ? &*m_result : nullptr, m_model->project(), m_analysedStart, target);
    if (!plan.error.empty()) { setMessage(QString::fromStdString(plan.error)); return -1; }
    int trackId = target;
    if (!plan.newTrackType.empty()) {
        trackId = m_model->addInstrumentTrackOfType(QString::fromStdString(plan.newTrackType));
        if (trackId < 0) { setMessage(text(analysis::DrumTrackNotAdded)); return -1; }
    }
    const int id = m_model->addPatternClipAtBeat(trackId, plan.start, plan.length, std::move(plan.notes));
    if (id < 0) { setMessage(text(analysis::DrumClipNotMade)); return -1; }
    setMessage(text(analysis::DrumClipMade) + songMovedText());
    return id;
}

QString DrumAnalyzerWrap::grooveFolder() const
{
    if (!m_grooveFolder.isEmpty()) return m_grooveFolder;
    // The drum pages' folder (GroovePanelWrap::folder).
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QLatin1Char('/') + QString::fromUtf8(groovechoice::FolderName.data(), qsizetype(groovechoice::FolderName.size()));
}

void DrumAnalyzerWrap::setGrooveFolder(const QString& folder)
{
    if (folder == m_grooveFolder) return;
    m_grooveFolder = folder;
    emit grooveFolderChanged();
}

QString DrumAnalyzerWrap::suggestedGrooveName() const
{
    return QString::fromStdString(analysis::suggestedGrooveName(clipLabel().toStdString()));
}

bool DrumAnalyzerWrap::saveGroove(const QString& name)
{
    const auto plan = analysis::groovePlan(m_result ? &*m_result : nullptr, name.toStdString());
    if (!plan.groove) { setMessage(QString::fromStdString(plan.error)); return false; }
    GrooveStore store(grooveFolder().toStdString());
    std::string error;
    if (!store.save(*plan.groove, false, error)) { setMessage(QString::fromStdString(error)); return false; }
    setMessage(QString::fromStdString(analysis::grooveSavedText(plan.groove->name)));
    return true;
}
