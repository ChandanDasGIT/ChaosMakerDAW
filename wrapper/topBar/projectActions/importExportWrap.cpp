#include "importExportWrap.h"
#include "wrapper/common/trackListModelWrap.h"
#include "topBar/projectActions/audioimport.h"

#include <QFileInfo>
#include <QMetaObject>
#include <QStandardPaths>
#include <QThreadPool>

#include <filesystem>

ImportExportWrap::ImportExportWrap(QObject* parent)
    : QObject(parent),
      m_mediaFolder(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Recordings"))
{
}

ImportExportWrap::~ImportExportWrap()
{
    m_cancel->store(true);
    QThreadPool::globalInstance()->waitForDone();
}

QObject* ImportExportWrap::trackModel() const { return m_model; }

void ImportExportWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_model) return;
    m_model = tracks;
    emit trackModelChanged();
}

void ImportExportWrap::setMediaFolder(const QString& folder)
{
    if (folder == m_mediaFolder) return;
    m_mediaFolder = folder;
    emit mediaFolderChanged();
}

void ImportExportWrap::setState(bool busy, double progress, const QString& status)
{
    m_busy = busy;
    m_progress = progress;
    m_status = status;
    emit stateChanged();
}

void ImportExportWrap::cancel()
{
    if (m_busy) m_cancel->store(true);
}

bool ImportExportWrap::isImportable(const QUrl& file) const
{
    return audioimport::isImportable((file.isLocalFile() ? file.toLocalFile() : file.toString()).toStdString());
}

bool ImportExportWrap::importFiles(const QVariantList& files, double startBeat, int targetTrackId)
{
    if (m_busy || !m_model || files.isEmpty()) return false;
    std::vector<std::string> paths;
    for (const auto& f : files) {
        const QUrl url = f.canConvert<QUrl>() ? f.toUrl() : QUrl();
        const QString path = url.isLocalFile() ? url.toLocalFile() : f.toString();
        if (!path.isEmpty()) paths.push_back(path.toStdString());
    }
    if (paths.empty()) return false;
    m_problems.clear();
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    setState(true, 0.0, QString::fromStdString(audioimport::importing(paths.size())));
    const auto cancelled = m_cancel;
    const std::string folder = m_mediaFolder.toStdString();
    QPointer<ImportExportWrap> self(this);
    QThreadPool::globalInstance()->start([self, paths, folder, cancelled, startBeat, targetTrackId] {
        std::vector<std::shared_ptr<const AudioData>> done;
        QStringList problems;
        for (std::size_t i = 0; i < paths.size() && !cancelled->load(); ++i) {
            const auto name = QString::fromStdString(std::filesystem::path(paths[i]).filename().string());
            if (self) QMetaObject::invokeMethod(self, [self, i, total = paths.size(), name] {
                if (self) self->setState(true, double(i) / double(total), QString::fromStdString(audioimport::reading(name.toStdString())));
            }, Qt::QueuedConnection);
            try {
                const auto audio = audioimport::read(paths[i]);
                if (cancelled->load()) break;
                done.push_back(audioimport::saveAsTake(*audio, folder, std::filesystem::path(paths[i]).filename().string()));
            } catch (const std::exception& e) {
                problems << QString::fromStdString(e.what());
            }
        }
        const bool wasCancelled = cancelled->load();
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, done, problems, wasCancelled, startBeat, targetTrackId] {
            if (!self) return;
            self->m_problems = problems;
            int clips = 0;
            if (!wasCancelled && !done.empty() && self->m_model)
                clips = int(self->m_model->importAudio(done, startBeat, targetTrackId).size());
            const auto status = QString::fromStdString(audioimport::finished(wasCancelled, clips, int(problems.size())));
            self->setState(false, 1.0, status);
            emit self->finished(!wasCancelled && clips > 0, clips);
        }, Qt::QueuedConnection);
    });
    return true;
}
