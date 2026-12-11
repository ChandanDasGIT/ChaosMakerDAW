#pragma once

#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include "topBar/appSettings/updateDialog/updateflow.h"

#include <QVariantMap>

class QNetworkReply;

// Asks GitHub at startup whether a newer Chaos Maker is out and, when asked to, downloads it and
// installs it the way this copy was installed: the AppImage's file is swapped, or the tarball's
// install-app.sh is run (without the sample kits); then the app restarts. Other copies (a build
// of the source...) only tell, with the release's page. A failed check at startup stays silent:
// being offline is normal. "Check now" says how it went (checkState). A download carries on
// from where it stopped and is installed only when its size and SHA-256 match GitHub's. An
// update that did not take (still the older version at the next start) says so.
class UpdateDialogWrap : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(AppUpdater)
    QML_SINGLETON
    Q_PROPERTY(QString version READ version NOTIFY stateChanged)                 // the newer one found
    Q_PROPERTY(QString runningVersion READ runningVersion CONSTANT)
    Q_PROPERTY(QString notes READ notes NOTIFY stateChanged)                     // what's new (Markdown)
    Q_PROPERTY(bool canInstall READ canInstall NOTIFY stateChanged)              // false: only its page
    Q_PROPERTY(bool downloading READ downloading NOTIFY stateChanged)
    Q_PROPERTY(bool installing READ installing NOTIFY stateChanged)
    Q_PROPERTY(bool installed READ installed NOTIFY stateChanged)                // restart to use it
    Q_PROPERTY(bool unfinished READ unfinished NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)                // percent
    // "Check now": "" (not asked), "checking", "latest", "failed" (GitHub not reached) or "found".
    Q_PROPERTY(QString checkState READ checkState NOTIFY checkStateChanged)
    // What the dialog says and offers now (appupdate::Dialog).
    Q_PROPERTY(QVariantMap view READ view NOTIFY viewChanged)
    Q_PROPERTY(bool checkAtStartup READ checkAtStartup WRITE setCheckAtStartup NOTIFY checkAtStartupChanged)

public:
    explicit UpdateDialogWrap(QObject* parent = nullptr);
    // The release's update test (main.cpp's --install-update): installs a package file the way
    // this copy was installed, as the in-app update does. "" when done, else what went wrong.
    static QString installPackage(const QString& file);
    ~UpdateDialogWrap() override;

    // At startup (main): what an earlier update left, then GitHub, unless turned off.
    void check();

    QString version() const { return m_version; }
    QString runningVersion() const { return m_running; }
    QString notes() const { return m_notes; }
    bool canInstall() const;
    bool downloading() const { return m_reply != nullptr; }
    bool installing() const { return m_installing; }
    bool installed() const { return m_installed; }
    bool unfinished() const { return m_unfinished; }
    QString error() const { return m_error; }
    int progress() const { return m_progress; }
    QString checkState() const { return QString::fromStdString(appupdate::checkStateName(m_checkState)); }
    QVariantMap view() const;
    bool checkAtStartup() const;
    void setCheckAtStartup(bool on);

    Q_INVOKABLE void checkNow();          // a skipped version too
    Q_INVOKABLE void startUpdate();
    Q_INVOKABLE void openDownloadPage();
    Q_INVOKABLE void restartNow();        // the window closes, then main() starts the new version
    Q_INVOKABLE void skipThisVersion();   // until a newer one comes out
    Q_INVOKABLE void cancel();            // what was downloaded stays, for next time
    Q_INVOKABLE void act();               // the dialog's main button

    // Tests: another server, kind of copy, download folder and running version.
    void setLatestUrl(const QString& url) { m_latestUrl = url; }
    void setKind(appupdate::Kind kind) { m_kind = kind; }
    void setDownloadFolder(const QString& folder) { m_folder = folder; }
    void setRunningVersion(const QString& version) { m_running = version; }
    appupdate::Kind kind() const { return m_kind; }
    QString downloadFolder() const { return m_folder; }

signals:
    void updateAvailable(const QString& version);
    void stateChanged();
    void progressChanged();
    void checkStateChanged();
    void checkAtStartupChanged();
    void viewChanged();
    void restartAsked();

private:
    void lookForRelease(bool anyVersion, bool report);
    void beginDownload();
    void downloadFinished();
    void verifyAndInstall(const QString& file);
    void failed(const QString& error);
    void closeIdleConnection();
    void setCheckState(appupdate::CheckState state);

    QNetworkAccessManager m_net;
    QString m_latestUrl = QString::fromLatin1(appupdate::LatestUrl);
    appupdate::Kind m_kind;
    QString m_folder;
    QString m_running;
    QString m_version, m_notes, m_pageUrl;
    appupdate::Asset m_asset;
    bool m_hasAsset = false;
    QString m_error;
    appupdate::CheckState m_checkState = appupdate::CheckState::None;
    int m_progress = 0;
    bool m_installing = false, m_installed = false, m_unfinished = false;
    bool m_checking = false;
    // The download in progress: its reply, the .part file, where it carried on from.
    QPointer<QNetworkReply> m_reply;
    QFile m_part;
    qint64 m_offset = 0;
    bool m_cancelled = false, m_retried = false, m_firstData = true;
};
