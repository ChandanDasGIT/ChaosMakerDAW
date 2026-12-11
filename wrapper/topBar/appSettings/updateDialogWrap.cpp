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
#include <QTimer>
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

QString qtext(std::string_view v) { return QString::fromUtf8(v.data(), qsizetype(v.size())); }

QString replaceAppImage(const QString& file)
{
    // The new file next to the old one, then put in its place in one step.
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    const QString next = QFileInfo(appImage).path() + QLatin1Char('/') + qtext(appupdate::AppImageNext);
    QFile::remove(next);
    if (!QFile::copy(file, next)
        || !QFile::setPermissions(next, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                            | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                            | QFileDevice::ReadOther | QFileDevice::ExeOther)
        || std::rename(QFile::encodeName(next).constData(), QFile::encodeName(appImage).constData()) != 0) {
        QFile::remove(next);
        return QString::fromStdString(appupdate::appImageNotReplaced(appImage.toStdString()));
    }
    QFile::remove(file);
    return {};
}

// The tarball: unpacked, then its own installer run (as by hand), the sample kits left as they are.
QString runTarballInstaller(const QString& file, const QString& folder)
{
    QTemporaryDir unpacked(folder + QStringLiteral("/unpacked-XXXXXX"));
    if (!unpacked.isValid()) return qtext(appupdate::NotUnpacked);
    QProcess tar;
    tar.setProcessEnvironment(systemTools());
    tar.start(QStringLiteral("tar"), {QStringLiteral("-xJf"), file, QStringLiteral("-C"), unpacked.path()});
    if (!tar.waitForFinished(appupdate::InstallTimeoutMs) || tar.exitStatus() != QProcess::NormalExit || tar.exitCode() != 0)
        return qtext(appupdate::NotUnpacked);
    QString script;
    QDirIterator it(unpacked.path(), {qtext(appupdate::InstallerName)}, QDir::Files, QDirIterator::Subdirectories);
    if (it.hasNext()) script = it.next();
    if (script.isEmpty()) return qtext(appupdate::NoInstaller);
    QProcess installer;
    installer.setProcessEnvironment(systemTools());
    installer.setWorkingDirectory(QFileInfo(script).path());
    installer.start(QStringLiteral("bash"), {script, QStringLiteral("--no-kits")});
    if (!installer.waitForFinished(appupdate::InstallTimeoutMs) || installer.exitStatus() != QProcess::NormalExit
        || installer.exitCode() != 0)
        return QString::fromStdString(appupdate::installerFailed(QString::fromLocal8Bit(installer.readAllStandardError()).trimmed().toStdString()));
    QFile::remove(file);
    return {};
}

QString updateFolder() { return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/update"); }

// Installs the checked download the way this copy was installed; "" when done, else what went
// wrong. Runs on a worker thread.
QString installFile(appupdate::Kind kind, const QString& file, const QString& folder)
{
    switch (kind) {
    case appupdate::Kind::AppImage: return replaceAppImage(file);
    case appupdate::Kind::Tarball: return runTarballInstaller(file, folder);
    case appupdate::Kind::None: break;
    }
    return qtext(appupdate::CannotInstall);
}

} // namespace

UpdateDialogWrap::UpdateDialogWrap(QObject* parent)
    : QObject(parent), m_kind(detectKind()),
      m_folder(updateFolder()),
      m_running(QStringLiteral(DAW_VERSION))
{
    for (auto signal : {&UpdateDialogWrap::stateChanged, &UpdateDialogWrap::progressChanged, &UpdateDialogWrap::checkStateChanged})
        connect(this, signal, this, &UpdateDialogWrap::viewChanged);
}

QString UpdateDialogWrap::installPackage(const QString& file)
{
    const QString folder = updateFolder();
    QDir().mkpath(folder);   // (where a tarball is unpacked; a download would have made it)
    return installFile(detectKind(), file, folder);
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
    return appupdate::canInstall(m_kind, !m_version.isEmpty(), m_hasAsset);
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
    if (m_checkState == appupdate::CheckState::Checking) return;
    if (downloading() || m_installing || m_installed) {
        emit updateAvailable(m_version);     // already under way: the dialog shows it
        return;
    }
    setCheckState(appupdate::CheckState::Checking);
    lookForRelease(true, true);
}

void UpdateDialogWrap::setCheckState(appupdate::CheckState state)
{
    if (m_checkState == state) return;
    m_checkState = state;
    emit checkStateChanged();
}

QVariantMap UpdateDialogWrap::view() const
{
    appupdate::DialogState state;
    state.found = !m_version.isEmpty();
    state.downloading = downloading();
    state.installing = m_installing;
    state.installed = m_installed;
    state.unfinished = m_unfinished;
    state.canInstall = canInstall();
    state.hasNotes = !m_notes.isEmpty();
    state.error = m_error.toStdString();
    state.version = m_version.toStdString();
    state.running = m_running.toStdString();
    state.check = m_checkState;
    state.progress = m_progress;
    const auto d = appupdate::dialog(state);
    return {{QStringLiteral("title"), QString::fromStdString(d.title)},
            {QStringLiteral("text"), QString::fromStdString(d.text)},
            {QStringLiteral("closable"), d.closable},
            {QStringLiteral("notes"), d.notes},
            {QStringLiteral("progress"), d.progress},
            {QStringLiteral("progressFill"), d.progressFill},
            {QStringLiteral("progressText"), QString::fromStdString(d.progressText)},
            {QStringLiteral("error"), d.error},
            {QStringLiteral("skip"), d.skip},
            {QStringLiteral("page"), d.page},
            {QStringLiteral("later"), d.later},
            {QStringLiteral("laterText"), QString::fromStdString(d.laterText)},
            {QStringLiteral("action"), d.action},
            {QStringLiteral("actionText"), QString::fromStdString(d.actionText)}};
}

void UpdateDialogWrap::act()
{
    appupdate::DialogState state;
    state.found = !m_version.isEmpty();
    state.installed = m_installed;
    state.check = m_checkState;
    switch (appupdate::dialog(state).act) {
    case appupdate::Action::CheckAgain: checkNow(); return;
    case appupdate::Action::Restart: restartNow(); return;
    case appupdate::Action::Update: startUpdate(); return;
    }
}

// `anyVersion`: a skipped version too, and one without this copy's kind of file (its page then).
// `report`: from "Check now", which says how it went.
void UpdateDialogWrap::lookForRelease(bool anyVersion, bool report)
{
    QNetworkRequest request{QUrl(m_latestUrl)};
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromStdString(appupdate::userAgent(m_running.toStdString())));
    request.setTransferTimeout(appupdate::CheckTimeoutMs);
    QNetworkReply* reply = m_net.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, anyVersion, report] {
        reply->deleteLater();
        closeIdleConnection();
        const auto release = reply->error() == QNetworkReply::NoError
            ? appupdate::parseRelease(reply->readAll().toStdString()) : std::nullopt;
        const auto answer = appupdate::releaseAnswer(release, downloading() || m_installing || m_installed,
                                                     m_running.toStdString(), anyVersion,
                                                     stored(AppSettings::KeyUpdateSkipped).toStdString(), m_kind);
        const auto checked = appupdate::checkStateAfter(answer, report, m_checkState);
        if (answer != appupdate::Answer::Offer) { setCheckState(checked); return; }
        const QString version = QString::fromStdString(release->version);
        const appupdate::Asset* asset = appupdate::installAsset(*release, m_kind);
        m_unfinished = m_unfinished && version == m_version;    // a newer one than the one that didn't take
        m_version = version;
        m_notes = QString::fromStdString(release->notes).trimmed();
        m_pageUrl = QString::fromStdString(release->pageUrl);
        m_hasAsset = asset != nullptr;
        m_asset = asset ? *asset : appupdate::Asset{};
        setCheckState(checked);
        emit stateChanged();
        emit updateAvailable(m_version);
    });
}

// Qt keeps the connection to the server open for reuse; when the server later closes it, Qt
// reads the closed socket and logs "QIODevice::read (QSslSocket): device not open". Nothing is
// reused between checks, so close it once the reply is done (after Qt has finished with it).
void UpdateDialogWrap::closeIdleConnection()
{
    QTimer::singleShot(0, this, [this] { m_net.clearConnectionCache(); });
}

void UpdateDialogWrap::failed(const QString& error)
{
    m_error = error;
    emit stateChanged();
}

void UpdateDialogWrap::startUpdate()
{
    if (downloading() || m_installing || m_installed || !canInstall() || !m_hasAsset) return;
    if (const auto problem = appupdate::startProblem(m_asset); !problem.empty()) {
        failed(QString::fromStdString(problem));
        return;
    }
    if (!QDir().mkpath(m_folder)) {
        failed(qtext(appupdate::NotSaved));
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
    m_part.setFileName(target + qtext(appupdate::PartSuffix));
    if (!m_part.open(QIODevice::WriteOnly | QIODevice::Append)) {
        failed(qtext(appupdate::NotSaved));
        return;
    }
    if (appupdate::restartPart(m_part.size(), m_asset.size)) m_part.resize(0);
    m_offset = m_part.size();
    m_cancelled = false;
    m_firstData = true;
    m_progress = appupdate::percent(m_offset, m_asset.size);
    emit progressChanged();

    QNetworkRequest request{QUrl(QString::fromStdString(m_asset.url))};
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromStdString(appupdate::userAgent(m_running.toStdString())));
    request.setTransferTimeout(appupdate::DownloadTimeoutMs);
    if (m_offset > 0) request.setRawHeader("Range", "bytes=" + QByteArray::number(m_offset) + "-");
    m_reply = m_net.get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (m_firstData) {
            m_firstData = false;
            // The server sent the whole file instead of the rest: start the file over.
            const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (appupdate::serverSentWhole(m_offset, status)) { m_part.resize(0); m_offset = 0; }
        }
        m_part.write(m_reply->readAll());
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64) {
        const int percent = appupdate::percent(m_offset + received, m_asset.size);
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
    closeIdleConnection();
    if (reply->error() == QNetworkReply::NoError) m_part.write(reply->readAll());
    m_part.close();
    const QString part = m_part.fileName();
    const QString target = part.chopped(qsizetype(appupdate::PartSuffix.size()));
    if (m_cancelled) {                       // kept, for next time
        emit stateChanged();
        return;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const qint64 size = QFileInfo(part).size();
    switch (appupdate::downloadEnd(reply->error() == QNetworkReply::NoError, status, size, m_asset.size, m_retried)) {
    case appupdate::DownloadEnd::Retry:
        m_retried = true;
        QFile::remove(part);
        beginDownload();
        return;
    case appupdate::DownloadEnd::Failed:
        failed(qtext(appupdate::DownloadFailed));
        return;
    case appupdate::DownloadEnd::Done: break;
    }
    QFile::remove(target);
    if (!QFile::rename(part, target)) {
        failed(qtext(appupdate::NotSaved));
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
            return qtext(appupdate::Damaged);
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
    setCheckState(appupdate::CheckState::None);
    emit stateChanged();
}
