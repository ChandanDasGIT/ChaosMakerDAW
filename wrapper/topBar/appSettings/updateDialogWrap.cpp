#include "updateDialogWrap.h"

#include "appRestartWrap.h"
#include "topBar/appSettings/appsettings.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <cstdio>

namespace {

QString key(const char* name) { return QString::fromLatin1(name); }

QString stored(const char* name) { return QSettings().value(key(name)).toString(); }

void store(const char* name, const QVariant& value)
{
    QSettings settings;
    if (value.isNull() || (value.typeId() == QMetaType::QString && value.toString().isEmpty())) settings.remove(key(name));
    else settings.setValue(key(name), value);
    settings.sync();
}

appupdate::Kind detectKind()
{
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    return appupdate::installKind(appImage.toStdString(),
                                  !appImage.isEmpty() && QFileInfo(QFileInfo(appImage).path()).isWritable(),
                                  QDir::cleanPath(QCoreApplication::applicationDirPath()).toStdString(),
                                  QDir::homePath().toStdString(), qEnvironmentVariableIsSet("FLATPAK_ID"));
}

// The system's own tools, not the app's bundled libraries: AppRun points LD_LIBRARY_PATH (and
// Qt's paths) at them, and the system's xz or tar would then load the app's older copies.
QProcessEnvironment systemTools()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char* name : {"LD_LIBRARY_PATH", "QT_PLUGIN_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH"})
        env.remove(QString::fromLatin1(name));
    return env;
}

// Installs the checked download; "" when done, else what went wrong. Runs on a worker thread.
QString installFile(appupdate::Kind kind, const QString& file, const QString& folder)
{
    if (kind == appupdate::Kind::AppImage) {
        // The new file next to the old one, then put in its place in one step.
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        const QString next = QFileInfo(appImage).path() + QStringLiteral("/.ChaosMaker-update.AppImage");
        QFile::remove(next);
        if (!QFile::copy(file, next)
            || !QFile::setPermissions(next, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                                | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                                | QFileDevice::ReadOther | QFileDevice::ExeOther)
            || std::rename(QFile::encodeName(next).constData(), QFile::encodeName(appImage).constData()) != 0) {
            QFile::remove(next);
            return QStringLiteral("Could not replace the AppImage (%1).").arg(appImage);
        }
        QFile::remove(file);
        return {};
    }
    if (kind != appupdate::Kind::Tarball) return QStringLiteral("This copy of Chaos Maker cannot install updates.");

    // The tarball: unpacked, then its own installer run (as by hand), the sample kits left as they are.
    QTemporaryDir unpacked(folder + QStringLiteral("/unpacked-XXXXXX"));
    if (!unpacked.isValid()) return QStringLiteral("Could not unpack the update.");
    QProcess tar;
    tar.setProcessEnvironment(systemTools());
    tar.start(QStringLiteral("tar"), {QStringLiteral("-xJf"), file, QStringLiteral("-C"), unpacked.path()});
    if (!tar.waitForFinished(300000) || tar.exitStatus() != QProcess::NormalExit || tar.exitCode() != 0)
        return QStringLiteral("Could not unpack the update.");
    QString script;
    QDirIterator it(unpacked.path(), {QStringLiteral("install-app.sh")}, QDir::Files, QDirIterator::Subdirectories);
    if (it.hasNext()) script = it.next();
    if (script.isEmpty()) return QStringLiteral("The update has no installer.");
    QProcess installer;
    installer.setProcessEnvironment(systemTools());
    installer.setWorkingDirectory(QFileInfo(script).path());
    installer.start(QStringLiteral("bash"), {script, QStringLiteral("--no-kits")});
    if (!installer.waitForFinished(300000) || installer.exitStatus() != QProcess::NormalExit || installer.exitCode() != 0) {
        const QString reason = QString::fromLocal8Bit(installer.readAllStandardError()).trimmed();
        return reason.isEmpty() ? QStringLiteral("The update's installer failed.")
                                : QStringLiteral("The update's installer failed: %1").arg(reason);
    }
    QFile::remove(file);
    return {};
}

} // namespace

UpdateDialogWrap::UpdateDialogWrap(QObject* parent)
    : QObject(parent), m_kind(detectKind()),
      m_folder(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/update")),
      m_running(QStringLiteral(DAW_VERSION))
{
}

UpdateDialogWrap::~UpdateDialogWrap()
{
    if (m_reply) {
        m_cancelled = true;
        m_reply->abort();
    }
}

bool UpdateDialogWrap::canInstall() const
{
    // (A release without this copy's kind of file: only its page.)
    return m_kind != appupdate::Kind::None && (m_version.isEmpty() || m_hasAsset);
}

bool UpdateDialogWrap::checkAtStartup() const
{
    return QSettings().value(key(AppSettings::KeyUpdateCheck), true).toBool();
}

void UpdateDialogWrap::setCheckAtStartup(bool on)
{
    if (on == checkAtStartup()) return;
    store(AppSettings::KeyUpdateCheck, on);
    emit checkAtStartupChanged();
}

void UpdateDialogWrap::check()
{
    // What earlier updates left: downloads for this version or older.
    const QDir folder(m_folder);
    for (const QFileInfo& file : folder.entryInfoList(QDir::Files))
        if (appupdate::isLeftover(file.fileName().toStdString(), m_running.toStdString())) QFile::remove(file.filePath());

    // An update installed earlier: done if this is that version (or newer).
    const QString pending = stored(AppSettings::KeyUpdatePending);
    if (!pending.isEmpty()) {
        store(AppSettings::KeyUpdatePending, QString());
        if (appupdate::isNewer(pending.toStdString(), m_running.toStdString())) {
            m_version = pending;
            m_unfinished = true;
            emit stateChanged();
            emit updateAvailable(m_version);
            lookForRelease(true, false);     // its file again, for "Try again"
            return;
        }
    }
    if (checkAtStartup()) lookForRelease(false, false);
}

void UpdateDialogWrap::checkNow()
{
    if (m_checkState == QLatin1String("checking")) return;
    if (downloading() || m_installing || m_installed) {
        emit updateAvailable(m_version);     // already under way: the dialog shows it
        return;
    }
    setCheckState(QStringLiteral("checking"));
    lookForRelease(true, true);
}

void UpdateDialogWrap::setCheckState(const QString& state)
{
    if (m_checkState == state) return;
    m_checkState = state;
    emit checkStateChanged();
}

// `anyVersion`: a skipped version too, and one without this copy's kind of file (its page then).
// `report`: from "Check now", which says how it went.
void UpdateDialogWrap::lookForRelease(bool anyVersion, bool report)
{
    QNetworkRequest request{QUrl(m_latestUrl)};
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ChaosMaker/%1").arg(m_running));
    request.setTransferTimeout(15000);
    QNetworkReply* reply = m_net.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, anyVersion, report] {
        reply->deleteLater();
        const auto release = reply->error() == QNetworkReply::NoError
            ? appupdate::parseRelease(reply->readAll().toStdString()) : std::nullopt;
        if (!release) {
            if (report) setCheckState(QStringLiteral("failed"));
            return;                          // at startup: being offline is normal
        }
        if (downloading() || m_installing || m_installed) return;
        const QString version = QString::fromStdString(release->version);
        if (!appupdate::isNewer(release->version, m_running.toStdString())
            || (!anyVersion && version == stored(AppSettings::KeyUpdateSkipped))) {
            if (report) setCheckState(QStringLiteral("latest"));
            return;
        }
        const std::string suffix = appupdate::assetSuffix(m_kind);
        const appupdate::Asset* asset = suffix.empty() ? nullptr : release->asset(suffix);
        if (!suffix.empty() && !asset && !anyVersion) return;   // nothing this copy can install
        if (version != m_version) m_unfinished = false;         // a newer one than the one that didn't take
        m_version = version;
        m_notes = QString::fromStdString(release->notes).trimmed();
        m_pageUrl = QString::fromStdString(release->pageUrl);
        m_hasAsset = asset != nullptr;
        m_asset = asset ? *asset : appupdate::Asset{};
        if (report) setCheckState(QStringLiteral("found"));
        emit stateChanged();
        emit updateAvailable(m_version);
    });
}

void UpdateDialogWrap::failed(const QString& error)
{
    m_error = error;
    emit stateChanged();
}

void UpdateDialogWrap::startUpdate()
{
    if (downloading() || m_installing || m_installed || !canInstall() || !m_hasAsset) return;
    if (m_asset.sha256.empty()) {
        failed(QStringLiteral("This update cannot be checked, so it is not installed. Get it from its page."));
        return;
    }
    if (!QDir().mkpath(m_folder)) {
        failed(QStringLiteral("Could not save the download."));
        return;
    }
    m_error.clear();
    m_unfinished = false;
    m_retried = false;
    const QString target = m_folder + QLatin1Char('/')
        + QString::fromStdString(appupdate::downloadName(m_version.toStdString(), m_asset.name));
    if (QFile::exists(target)) {             // downloaded earlier: checked again before use
        emit stateChanged();
        verifyAndInstall(target);
        return;
    }
    beginDownload();
}

void UpdateDialogWrap::beginDownload()
{
    const QString target = m_folder + QLatin1Char('/')
        + QString::fromStdString(appupdate::downloadName(m_version.toStdString(), m_asset.name));
    m_part.setFileName(target + QStringLiteral(".part"));
    if (!m_part.open(QIODevice::WriteOnly | QIODevice::Append)) {
        failed(QStringLiteral("Could not save the download."));
        return;
    }
    if (m_part.size() > m_asset.size) m_part.resize(0);
    m_offset = m_part.size();
    m_cancelled = false;
    m_firstData = true;
    m_progress = int(m_offset * 100 / m_asset.size);
    emit progressChanged();

    QNetworkRequest request{QUrl(QString::fromStdString(m_asset.url))};
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ChaosMaker/%1").arg(m_running));
    request.setTransferTimeout(30000);
    if (m_offset > 0) request.setRawHeader("Range", "bytes=" + QByteArray::number(m_offset) + "-");
    m_reply = m_net.get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (m_firstData) {
            m_firstData = false;
            // The server sent the whole file instead of the rest: start the file over.
            const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (m_offset > 0 && status == 200) { m_part.resize(0); m_offset = 0; }
        }
        m_part.write(m_reply->readAll());
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64) {
        const int percent = int(std::min<qint64>(100, (m_offset + received) * 100 / m_asset.size));
        if (percent == m_progress) return;
        m_progress = percent;
        emit progressChanged();
    });
    connect(m_reply, &QNetworkReply::finished, this, &UpdateDialogWrap::downloadFinished);
    emit stateChanged();
}

void UpdateDialogWrap::downloadFinished()
{
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();
    if (reply->error() == QNetworkReply::NoError) m_part.write(reply->readAll());
    m_part.close();
    const QString part = m_part.fileName();
    const QString target = part.chopped(5);
    if (m_cancelled) {                       // kept, for next time
        emit stateChanged();
        return;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const qint64 size = QFileInfo(part).size();
    if (reply->error() != QNetworkReply::NoError || size != m_asset.size) {
        // A part the server cannot carry on from (too long, or another file): once more from the start.
        if (!m_retried && (status == 416 || (reply->error() == QNetworkReply::NoError && size != m_asset.size))) {
            m_retried = true;
            QFile::remove(part);
            beginDownload();
            return;
        }
        failed(QStringLiteral("The download failed. Try again."));
        return;
    }
    QFile::remove(target);
    if (!QFile::rename(part, target)) {
        failed(QStringLiteral("Could not save the download."));
        return;
    }
    verifyAndInstall(target);
}

void UpdateDialogWrap::verifyAndInstall(const QString& file)
{
    m_installing = true;
    emit stateChanged();
    const appupdate::Asset asset = m_asset;
    const appupdate::Kind kind = m_kind;
    const QString folder = m_folder;
    const QString version = m_version;
    store(AppSettings::KeyUpdatePending, version);     // still older at the next start = it didn't take
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        watcher->deleteLater();
        const QString error = watcher->result();
        m_installing = false;
        if (!error.isEmpty()) {
            store(AppSettings::KeyUpdatePending, QString());
            failed(error);
            return;
        }
        m_installed = true;
        emit stateChanged();
    });
    watcher->setFuture(QtConcurrent::run([asset, kind, file, folder]() -> QString {
        // Also a copy from an earlier start: a damaged one is never installed.
        if (!appupdate::fileMatches(file.toStdString(), asset)) {
            QFile::remove(file);
            return QStringLiteral("The download was damaged. Try again.");
        }
        return installFile(kind, file, folder);
    }));
}

void UpdateDialogWrap::openDownloadPage()
{
    QDesktopServices::openUrl(QUrl(m_pageUrl.isEmpty() ? QString::fromLatin1(appupdate::ReleasePage) : m_pageUrl));
}

void UpdateDialogWrap::restartNow()
{
    if (!m_installed) return;
    appRestartWrap::request();
    emit restartAsked();
}

void UpdateDialogWrap::skipThisVersion()
{
    store(AppSettings::KeyUpdateSkipped, m_version);
}

void UpdateDialogWrap::cancel()
{
    if (m_reply) {
        m_cancelled = true;
        m_reply->abort();
    }
    m_unfinished = false;
    m_error.clear();
    setCheckState(QString());
    emit stateChanged();
}
