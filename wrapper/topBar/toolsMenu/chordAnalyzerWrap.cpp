#include "chordAnalyzerWrap.h"

#include "common/session/project.h"
#include "common/session/tracklist.h"
#include "topBar/toolsMenu/chordAnalyzer/chordplacement.h"
#include "topBar/toolsMenu/common/analysedclip.h"
#include "wrapper/common/trackListModelWrap.h"

#include <QClipboard>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrentRun>

namespace {

QString text(std::string_view v) { return QString::fromUtf8(v.data(), qsizetype(v.size())); }

} // namespace

ChordAnalyzerWrap::ChordAnalyzerWrap(QObject* parent) : QObject(parent) {}

ChordAnalyzerWrap::~ChordAnalyzerWrap()
{
    if (m_cancel) m_cancel->store(true);
}

QObject* ChordAnalyzerWrap::trackModel() const { return m_model; }

void ChordAnalyzerWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_model) return;
    if (m_model) disconnect(m_model, nullptr, this, nullptr);
    m_model = tracks;
    if (m_model) connect(m_model, &TrackListModelWrap::clipsChanged, this, &ChordAnalyzerWrap::clipChanged);
    emit trackModelChanged();
    emit clipChanged();
}

void ChordAnalyzerWrap::setClipId(int id)
{
    if (id == m_clipId) return;
    m_clipId = id;
    emit clipChanged();
}

const AudioClip* ChordAnalyzerWrap::clip() const
{
    return m_model ? analysis::findAudioClip(m_model->project(), m_clipId).clip : nullptr;
}

QString ChordAnalyzerWrap::clipLabel() const
{
    return m_model ? QString::fromStdString(analysis::clipLabel(m_model->domain(), m_clipId)) : QString();
}

QString ChordAnalyzerWrap::unavailableReason() const
{
    return QString::fromStdString(analysis::clipProblem(m_model ? &m_model->domain() : nullptr, m_clipId, analysis::ChordMinSeconds,
                                                         analysis::SelectSongClip));
}

void ChordAnalyzerWrap::setMessage(const QString& message)
{
    m_message = message;
    emit stateChanged();
}

void ChordAnalyzerWrap::setSevenths(bool on)
{
    if (on == m_sevenths) return;
    m_sevenths = on;
    emit seventhsChanged();
    if (m_result && !m_busy) {
        analysis::ChordOptions options;
        options.sevenths = m_sevenths;
        analysis::decodeChords(*m_result, options);
        emit resultChanged();
    }
}

bool ChordAnalyzerWrap::analyse()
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

    QPointer<ChordAnalyzerWrap> self(this);
    auto cancel = m_cancel;
    analysis::ChordOptions options;
    options.sevenths = m_sevenths;
    auto* watcher = new QFutureWatcher<std::optional<analysis::ChordAnalysis>>(this);
    connect(watcher, &QFutureWatcher<std::optional<analysis::ChordAnalysis>>::finished, this, [this, watcher, run] {
        watcher->deleteLater();
        if (run != m_run) return;                          // a later analysis took over
        auto result = watcher->result();
        m_busy = false;
        const bool cancelled = m_cancel && m_cancel->load();
        if (result) {
            m_result = std::move(result);
            // The option may have changed while it ran.
            analysis::ChordOptions now;
            now.sevenths = m_sevenths;
            analysis::decodeChords(*m_result, now);
            m_message.clear();
            m_progress = 1.0;
            emit resultChanged();
        } else {
            m_message = text(cancelled ? analysis::Cancelled : analysis::NothingRead);
        }
        emit progressChanged();
        emit stateChanged();
        emit finished(m_result.has_value() && !cancelled);
    });
    watcher->setFuture(QtConcurrent::run([audio = std::move(audio), rate, cancel, self, run, options]() {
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
        return analysis::analyseChords(audio, rate, options, progress);
    }));
    return true;
}

void ChordAnalyzerWrap::cancel()
{
    if (m_busy && m_cancel) m_cancel->store(true);
}

QString ChordAnalyzerWrap::keyName() const { return m_result ? QString::fromStdString(chords::keyName(m_result->key)) : QString(); }
bool ChordAnalyzerWrap::hasBeat() const { return m_result && m_result->hasBeat; }
double ChordAnalyzerWrap::bpm() const { return m_result ? m_result->bpm : 0.0; }
int ChordAnalyzerWrap::numerator() const { return m_result ? m_result->numerator : 4; }
int ChordAnalyzerWrap::denominator() const { return m_result ? m_result->denominator : 4; }
double ChordAnalyzerWrap::tuningCents() const { return m_result ? m_result->tuningCents : 0.0; }
double ChordAnalyzerWrap::seconds() const { return m_result ? m_result->seconds : 0.0; }

QVariantList ChordAnalyzerWrap::chords() const
{
    QVariantList list;
    if (!m_result) return list;
    for (const auto& c : m_result->chords)
        list.append(QVariantMap{{"name", QString::fromStdString(c.name)}, {"from", c.fromSeconds}, {"to", c.toSeconds},
                                {"beats", c.slotCount}, {"sure", double(c.sureness)}});
    return list;
}

QStringList ChordAnalyzerWrap::commonChords() const
{
    QStringList list;
    if (!m_result) return list;
    for (const auto& name : analysis::commonChords(*m_result)) list.append(QString::fromStdString(name));
    return list;
}

QVariantList ChordAnalyzerWrap::targets() const
{
    QVariantList list;
    for (const auto& t : analysis::chordTargets(m_model ? &m_model->project() : nullptr))
        list.append(QVariantMap{{"id", t.id}, {"name", QString::fromStdString(t.name)}});
    return list;
}

bool ChordAnalyzerWrap::alignSong()
{
    if (!m_result || !m_model || m_busy || !m_result->hasBeat) return false;
    // Where the clip is now: it may have been moved since it was analysed.
    const auto found = analysis::findAudioClip(m_model->project(), m_clipId);
    if (!found.clip) return false;
    const double rate = m_model->project().tempo().sampleRate();
    const auto moved = m_model->alignClipToBars(found.trackId, m_clipId, analysis::barLineSample(found.clip->start, m_result->firstBarSeconds, rate));
    if (!moved) return false;
    m_analysedStart = analysis::findAudioClip(m_model->project(), m_clipId).clip->start;   // where it sits now
    m_songMovedSeconds += double(*moved) / rate;
    return true;
}

QString ChordAnalyzerWrap::songMovedText()
{
    const double by = m_songMovedSeconds;
    m_songMovedSeconds = 0.0;
    return QString::fromStdString(analysis::songMovedText(by));
}

int ChordAnalyzerWrap::putOnTrack(int target, bool withClip)
{
    if (!m_model || m_busy) { setMessage(text(analysis::AnalyseFirst)); return -1; }
    const auto problem = analysis::chordTargetProblem(m_result ? &*m_result : nullptr, m_model->project(), target);
    if (!problem.empty()) { setMessage(QString::fromStdString(problem)); return -1; }
    int trackId = target;
    if (const auto type = analysis::newChordsTrackType(target); !type.empty()) {
        trackId = m_model->addInstrumentTrackOfType(QString::fromStdString(type));
        if (trackId < 0) { setMessage(text(analysis::ChordsTrackNotAdded)); return -1; }
    }
    const auto* current = m_model->chords(trackId);
    const auto strips = analysis::chordStrips(*m_result, current ? *current : chords::Settings{});
    m_model->setChords(trackId, strips);
    const std::string moved = songMovedText().toStdString();
    auto plan = withClip ? analysis::chordClipPlan(*m_result, strips, m_model->project(), m_analysedStart) : analysis::ChordClipPlan{};
    const bool hadNotes = !plan.notes.empty();
    const bool made = hadNotes && m_model->addPatternClipAtBeat(trackId, plan.start, plan.length, std::move(plan.notes)) >= 0;
    setMessage(QString::fromStdString(analysis::chordsPlacedText(*m_result, withClip, hadNotes, made, moved)));
    return trackId;
}

QString ChordAnalyzerWrap::chartText() const
{
    return QString::fromStdString(analysis::chartText(m_result ? &*m_result : nullptr));
}

void ChordAnalyzerWrap::copyChart() const
{
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance())) return;   // no screen (tests)
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(chartText());
}
