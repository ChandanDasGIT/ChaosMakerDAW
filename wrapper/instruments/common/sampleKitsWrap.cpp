#include "sampleKitsWrap.h"

#include "instruments/common/samplekits.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

namespace {
bool s_restart = false;
}

SampleKitsWrap::SampleKitsWrap(QObject* parent)
    : QObject(parent), m_script(QString::fromStdString(samplekits::downloadScript())) {}

SampleKitsWrap::~SampleKitsWrap()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->disconnect(this);
        m_process->terminate();
        if (!m_process->waitForFinished(2000)) m_process->kill();
    }
}

void SampleKitsWrap::setScript(const QString& script)
{
    if (script == m_script) return;
    m_script = script;
    emit scriptChanged();
}

void SampleKitsWrap::setState(const QString& state, const QString& message)
{
    if (state == m_state && message == m_message) return;
    m_state = state;
    m_message = message;
    emit stateChanged();
}

void SampleKitsWrap::download()
{
    if (m_state == QLatin1String("running") || m_state == QLatin1String("done")) return;
    if (m_script.isEmpty() || !QFileInfo(m_script).isFile()) {
        setState(QStringLiteral("failed"), QStringLiteral("The download script (get-sample-kits.sh) is missing from this copy of Chaos Maker."));
        return;
    }
    m_output.clear();
    m_progress = -1;
    emit progressChanged();
    auto* process = new QProcess(this);
    m_process = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    connect(process, &QProcess::readyRead, this, &SampleKitsWrap::readOutput);
    connect(process, &QProcess::finished, this, &SampleKitsWrap::finish);
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        process->deleteLater();
        setState(QStringLiteral("failed"), QStringLiteral("Could not run %1.").arg(m_script));
    });
    setState(QStringLiteral("running"), QStringLiteral("Downloading the sample kits..."));
    process->start(QStringLiteral("bash"), {m_script});
}

void SampleKitsWrap::readOutput()
{
    if (!m_process) return;
    m_output += QString::fromLocal8Bit(m_process->readAll());
    if (m_output.size() > 64 * 1024) m_output = m_output.right(16 * 1024);
    // curl's bar ("####   42.3%") and wget's (" 42%[==>  ]") both end their figure with %.
    static const QRegularExpression percent(QStringLiteral("(\\d{1,3}(?:\\.\\d+)?)\\s*%"));
    double latest = -1;
    for (auto it = percent.globalMatch(m_output.right(256)); it.hasNext();) latest = it.next().captured(1).toDouble();
    if (latest >= 0 && latest <= 100 && latest / 100.0 != m_progress) {
        m_progress = latest / 100.0;
        emit progressChanged();
    }
}

void SampleKitsWrap::finish(int exitCode, QProcess::ExitStatus status)
{
    readOutput();
    if (m_process) m_process->deleteLater();
    if (status == QProcess::NormalExit && exitCode == 0) {
        setState(QStringLiteral("done"), QStringLiteral("Sample kits installed. Restart Chaos Maker to use them."));
        return;
    }
    // The reason: the script's last line with words in it (not a progress bar).
    static const QRegularExpression lineBreak(QStringLiteral("[\\r\\n]"));
    static const QRegularExpression letters(QStringLiteral("[A-Za-z]{2,}"));
    QString reason;
    const auto lines = m_output.split(lineBreak, Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend() && reason.isEmpty(); ++it)
        if (letters.match(*it).hasMatch()) reason = it->trimmed();
    if (reason.isEmpty()) reason = status == QProcess::NormalExit
        ? QStringLiteral("The download stopped (code %1).").arg(exitCode) : QStringLiteral("The download stopped.");
    setState(QStringLiteral("failed"), QStringLiteral("Not installed: %1").arg(reason));
}

void SampleKitsWrap::requestRestart()
{
    s_restart = true;
    emit restartAsked();
}

void SampleKitsWrap::cancelRestart() { s_restart = false; }

bool SampleKitsWrap::restartRequested() { return s_restart; }

bool SampleKitsWrap::launchRestart()
{
    const QStringList arguments = QCoreApplication::arguments().mid(1);
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty() && QFileInfo(appImage).isExecutable())
        return QProcess::startDetached(appImage, arguments);
    const QString appRun = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("../../AppRun"));
    if (QFileInfo(appRun).isExecutable()) return QProcess::startDetached(QFileInfo(appRun).canonicalFilePath(), arguments);
    return QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments);
}
