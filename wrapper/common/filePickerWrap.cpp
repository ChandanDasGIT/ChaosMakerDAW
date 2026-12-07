#include "filePickerWrap.h"

#include "common/filepicker.h"

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>

namespace {
QVariantMap place(const QString& name, const QString& path)
{
    return {{QStringLiteral("name"), name}, {QStringLiteral("url"), QUrl::fromLocalFile(path)}};
}
}

FilePickerWrap::FilePickerWrap(QObject* parent) : QObject(parent) {}

QString FilePickerWrap::toPath(const QUrl& url) const
{
    if (url.isEmpty()) return {};
    return url.isLocalFile() ? QDir::cleanPath(url.toLocalFile()) : QDir::cleanPath(url.toString());
}

QUrl FilePickerWrap::toUrl(const QString& path) const
{
    return path.isEmpty() ? QUrl() : QUrl::fromLocalFile(QDir::cleanPath(path));
}

QString FilePickerWrap::displayPath(const QUrl& url) const { return QDir::toNativeSeparators(toPath(url)); }

QUrl FilePickerWrap::child(const QUrl& folder, const QString& name) const
{
    return QUrl::fromLocalFile(QDir::cleanPath(QDir(toPath(folder)).filePath(name)));
}

bool FilePickerWrap::isRoot(const QUrl& folder) const { return QDir(toPath(folder)).isRoot(); }

QUrl FilePickerWrap::parentOf(const QUrl& folder) const
{
    QDir dir(toPath(folder));
    if (!dir.isRoot()) dir.cdUp();
    return QUrl::fromLocalFile(dir.absolutePath());
}

QVariantList FilePickerWrap::crumbs(const QUrl& folder) const
{
    QVariantList out;
    QDir dir(toPath(folder));
    for (;;) {
        const QString path = dir.absolutePath();
        const QString name = QString::fromStdString(filepicker::crumbName(path.toStdString(), dir.isRoot(), dir.dirName().toStdString()));
        out.prepend(place(name, path));
        if (dir.isRoot() || !dir.cdUp()) break;
    }
    return out;
}

QVariantList FilePickerWrap::drives() const
{
    QVariantList out;
    for (const QStorageInfo& volume : QStorageInfo::mountedVolumes()) {
        const QString root = volume.rootPath();
        if (!volume.isValid() || !volume.isReady()) continue;
#if defined(Q_OS_WIN)
        out.append(place(QString::fromStdString(filepicker::driveName(volume.name().toStdString(), root.toStdString())), root));
#else
        if (!filepicker::offersVolume(root.toStdString())) continue;
        out.append(place(QString::fromStdString(filepicker::volumeName(volume.displayName().toStdString(), root.toStdString())), root));
#endif
    }
    return out;
}

QString FilePickerWrap::homeFolder() const { return QDir::homePath(); }

bool FilePickerWrap::exists(const QUrl& url) const { return !url.isEmpty() && QFileInfo::exists(toPath(url)); }

bool FilePickerWrap::isFolder(const QUrl& url) const { return !url.isEmpty() && QFileInfo(toPath(url)).isDir(); }

QUrl FilePickerWrap::folderOf(const QUrl& url) const
{
    if (url.isEmpty()) return {};
    const QFileInfo info(toPath(url));
    if (info.isDir()) return QUrl::fromLocalFile(info.absoluteFilePath());
    const QDir folder = info.absoluteDir();
    return folder.exists() ? QUrl::fromLocalFile(folder.absolutePath()) : QUrl();
}

QString FilePickerWrap::fileName(const QUrl& url) const { return QFileInfo(toPath(url)).fileName(); }

QString FilePickerWrap::withSuffix(const QString& name, const QString& suffix) const
{
    return QString::fromStdString(filepicker::withSuffix(name.toStdString(), suffix.toStdString()));
}

QStringList FilePickerWrap::filterPatterns(const QString& filter) const
{
    QStringList out;
    for (const auto& pattern : filepicker::filterPatterns(filter.toStdString())) out.append(QString::fromStdString(pattern));
    return out;
}

QString FilePickerWrap::filterLabel(const QString& filter) const
{
    return QString::fromStdString(filepicker::filterLabel(filter.toStdString()));
}

bool FilePickerWrap::matchesFilter(const QString& name, const QStringList& patterns) const
{
    std::vector<std::string> list;
    for (const auto& pattern : patterns) list.push_back(pattern.toStdString());
    return filepicker::matchesFilter(name.toStdString(), list);
}
