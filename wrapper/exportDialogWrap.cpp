#include "exportDialogWrap.h"

#include "exportDialog/exportdialog.h"
#include "wrapper/common/engine/engineController.h"

#include <QMetaObject>
#include <QVariantMap>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>
#include <cmath>

ExportDialogWrap::ExportDialogWrap(QObject* parent) : QObject(parent) {}

ExportDialogWrap::ExportDialogWrap(EngineController* engine, QObject* parent) : QObject(parent), m_engine(engine) {}

EngineController* ExportDialogWrap::engine() const
{
    return m_engine ? m_engine.data() : EngineController::instance();
}

double ExportDialogWrap::songEndBeats() const
{
    const auto* controller = engine();
    const auto* model = controller ? controller->projectModel() : nullptr;
    return model ? exportdialog::songEndBeats(model->project()) : 0.0;
}

bool ExportDialogWrap::startExport(const QUrl& file, double startBeat, double endBeat, const QString& format,
                                   int mp3Kbps, double tailSeconds, bool normalise, double normalisePeakDb)
{
    return startJobs(file, exportdialog::Range::Selection, startBeat, endBeat, {}, format, mp3Kbps, tailSeconds,
                     normalise, normalisePeakDb);
}

QVariantList ExportDialogWrap::formats() const
{
    QVariantList list;
    for (const auto& f : exportdialog::formats())
        list << QVariantMap{{"key", QString::fromStdString(f.key)}, {"label", QString::fromStdString(f.label)},
                            {"ext", QString::fromStdString(f.extension)}};
    return list;
}

QStringList ExportDialogWrap::fileFilters(const QString& format) const
{
    return {QString::fromStdString(exportdialog::fileFilter(format.toStdString()))};
}

QStringList ExportDialogWrap::rangeNames(bool hasSelection, bool hasRegions) const
{
    QStringList names;
    for (const auto& name : exportdialog::rangeNames(hasSelection, hasRegions)) names << QString::fromStdString(name);
    return names;
}

int ExportDialogWrap::defaultRange(bool hasSelection) const
{
    return exportdialog::defaultRange(hasSelection);
}

bool ExportDialogWrap::rangeIsRegions(int index, bool hasSelection, bool hasRegions) const
{
    return exportdialog::rangeAt(index, hasSelection, hasRegions) == exportdialog::Range::Regions;
}

QString ExportDialogWrap::rangeMessage(int rangeIndex, bool hasSelection, bool hasRegions, bool stems) const
{
    const auto* controller = engine();
    const auto* model = controller ? controller->projectModel() : nullptr;
    const auto range = exportdialog::rangeAt(rangeIndex, hasSelection, hasRegions);
    return QString::fromStdString(model ? exportdialog::cannotStartMessage(model->project(), range, stems)
                                        : exportdialog::cannotStartMessage(range, true, stems));
}

bool ExportDialogWrap::normaliseApplies(bool stems) const
{
    return exportdialog::normaliseApplies(stems);
}

bool ExportDialogWrap::startRangeExport(const QUrl& file, int rangeIndex, bool hasSelection, bool hasRegions,
                                        double selectionStart, double selectionEnd, const QVariantList& regionIds,
                                        const QString& format, int mp3Kbps, double tailSeconds, bool normalise,
                                        double normalisePeakDb, bool stems)
{
    std::vector<int> ids;
    for (const auto& id : regionIds) ids.push_back(id.toInt());
    return startJobs(file, exportdialog::rangeAt(rangeIndex, hasSelection, hasRegions), selectionStart, selectionEnd,
                     ids, format, mp3Kbps, tailSeconds, normalise, normalisePeakDb, stems);
}

bool ExportDialogWrap::startJobs(const QUrl& file, exportdialog::Range range, double startBeat, double endBeat,
                                 const std::vector<int>& regionIds, const QString& format, int mp3Kbps,
                                 double tailSeconds, bool normalise, double normalisePeakDb, bool stems)
{
    auto* controller = engine();
    auto* model = controller ? controller->projectModel() : nullptr;
    if (!model || m_exporting || controller->takeBusy() || controller->recording() || !file.isLocalFile()) return false;
    if (!exportdialog::isFormat(format.toStdString())) return false;
    const auto jobs = exportdialog::jobs(model->project(), range, startBeat, endBeat, regionIds,
                                         file.toLocalFile().toStdString(), tailSeconds, controller->bpm(), stems);
    if (jobs.empty()) return false;
    auto snapshots = controller->suspendForOfflineRenders(int(jobs.size()));
    m_exporting = true;
    m_exportProgress = 0.0;
    m_exportStatus = QString::fromStdString(exportdialog::queueText(0, int(jobs.size()), stems));
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    emit exportChanged();
    controller->showTransportMessage(QString::fromUtf8(exportdialog::Exporting.data(), qsizetype(exportdialog::Exporting.size())));

    exportdialog::FileOptions options;
    options.format = format.toStdString();
    options.mp3Kbps = mp3Kbps;
    options.normalise = normalise;
    options.normalisePeakDb = float(normalisePeakDb);
    const auto cancel = m_cancel;
    QPointer<ExportDialogWrap> self(this);
    auto work = std::make_shared<std::vector<std::unique_ptr<EngineSnapshot>>>(std::move(snapshots));
    const int count = int(jobs.size());
    QThreadPool::globalInstance()->start([self, work, jobs, options, cancel, count, stems] {
        const auto result = exportdialog::exportQueue(
            std::move(*work), jobs, options,
            [self, count, stems](int index) {
                const auto text = QString::fromStdString(exportdialog::queueText(index, count, stems));
                if (self) QMetaObject::invokeMethod(self, [self, text] {
                    if (!self) return;
                    self->m_exportStatus = text;
                    emit self->exportChanged();
                }, Qt::QueuedConnection);
            },
            [self](double done) {
                if (self) QMetaObject::invokeMethod(self, [self, done] {
                    if (!self) return;
                    self->m_exportProgress = exportdialog::renderProgress(done);
                    emit self->exportChanged();
                }, Qt::QueuedConnection);
            },
            [cancel] { return cancel->load(); });
        if (!self) return;
        const bool ok = result.ok;
        const QString message = QString::fromStdString(result.message);
        QMetaObject::invokeMethod(self, [self, ok, message] {
            if (!self) return;
            if (auto* controller = self->engine()) controller->resumeAfterOfflineRender(message);
            self->m_exporting = false;
            self->m_exportStatus.clear();
            self->m_exportProgress = exportdialog::finalProgress(ok);
            emit self->exportChanged();
            emit self->exportFinished(ok, message);
        }, Qt::QueuedConnection);
    });
    return true;
}

void ExportDialogWrap::cancelExport()
{
    if (m_cancel) m_cancel->store(true);
}

QUrl ExportDialogWrap::folder(const QUrl& projectFile) const
{
    const auto music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation).toStdString();
    return QUrl::fromLocalFile(QString::fromStdString(
        exportdialog::folder(projectFile.toLocalFile().toStdString(), music)));
}

QUrl ExportDialogWrap::defaultFile(const QUrl& projectFile, const QString& extension) const
{
    const auto name = exportdialog::baseName(projectFile.toLocalFile().toStdString());
    return QUrl::fromLocalFile(folder(projectFile).toLocalFile() + "/" + QString::fromStdString(name) + "." + extension);
}

QUrl ExportDialogWrap::withExtension(const QUrl& file, const QString& extension) const
{
    return QUrl::fromLocalFile(QString::fromStdString(
        exportdialog::withExtension(file.toLocalFile().toStdString(), extension.toStdString())));
}

QString ExportDialogWrap::fileLabel(const QUrl& file) const
{
    return file.toLocalFile();
}

QString ExportDialogWrap::cannotStartMessage(bool selection) const
{
    return QString::fromStdString(exportdialog::cannotStartMessage(songEndBeats() <= 0 && !selection));
}
