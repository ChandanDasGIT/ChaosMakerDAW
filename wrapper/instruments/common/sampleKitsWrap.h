#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QVariantMap>

#include "instruments/common/samplekitsdownload.h"
#include <QtQml/qqmlregistration.h>

// The "Download sample kits" button on the pages of instruments that play the kits: runs
// get-sample-kits.sh (the same download, checksum check and safe replace as the installer) and,
// once the kits are in, asks the window to close so main() can start the app again.
class SampleKitsWrap : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(SampleKits)
    QML_SINGLETON
    // The script to run; found next to the program or in the source tree. Tests set their own.
    Q_PROPERTY(QString script READ script WRITE setScript NOTIFY scriptChanged)
    Q_PROPERTY(bool available READ available NOTIFY scriptChanged)
    // "idle", "running", "done" (installed: restart to use them) or "failed".
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // While running: 0..1, or -1 when the download has not reported any yet.
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    // What the button row shows (samplekits::Row).
    Q_PROPERTY(QVariantMap view READ view NOTIFY viewChanged)

public:
    explicit SampleKitsWrap(QObject* parent = nullptr);
    ~SampleKitsWrap() override;

    QString script() const { return m_script; }
    void setScript(const QString& script);
    bool available() const { return !m_script.isEmpty(); }
    QString state() const { return QString::fromStdString(samplekits::stateName(m_state)); }
    QVariantMap view() const;
    double progress() const { return m_progress; }
    QString message() const { return m_message; }

    Q_INVOKABLE void download();
    // The restart is wanted (appRestartWrap): the window closes, then main() starts the app again.
    // cancelRestart(): the close was called off.
    Q_INVOKABLE void requestRestart();
    Q_INVOKABLE void cancelRestart();

signals:
    void scriptChanged();
    void stateChanged();
    void progressChanged();
    void restartAsked();
    void viewChanged();

private:
    void readOutput();
    void finish(int exitCode, QProcess::ExitStatus status);
    void setState(samplekits::DownloadState state, const QString& message);

    QString m_script;
    samplekits::DownloadState m_state = samplekits::DownloadState::Idle;
    QString m_message;
    double m_progress = -1;
    std::string m_output;     // what the script printed, for the reason when it fails
    QPointer<QProcess> m_process;
};
