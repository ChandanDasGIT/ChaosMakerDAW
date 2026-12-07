#include "sampleKitsWrap.h"

#include "appRestartWrap.h"
#include "instruments/common/samplekits.h"

#include <QFileInfo>

namespace {
QString text(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
}

SampleKitsWrap::SampleKitsWrap(QObject* parent)
    : QObject(parent), m_script(QString::fromStdString(samplekits::downloadScript()))
{
    connect(this, &SampleKitsWrap::stateChanged, this, &SampleKitsWrap::viewChanged);
    connect(this, &SampleKitsWrap::progressChanged, this, &SampleKitsWrap::viewChanged);
}

SampleKitsWrap::~SampleKitsWrap()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->disconnect(this);
        m_process->terminate();
        if (!m_process->waitForFinished(samplekits::ScriptStopMs)) m_process->kill();
    }
}

void SampleKitsWrap::setScript(const QString& script)
{
    if (script == m_script) return;
    m_script = script;
    emit scriptChanged();
}

void SampleKitsWrap::setState(samplekits::DownloadState state, const QString& message)
{
    if (state == m_state && message == m_message) return;
    m_state = state;
    m_message = message;
    emit stateChanged();
}

QVariantMap SampleKitsWrap::view() const
{
    const auto r = samplekits::row(m_state, m_progress, m_message.toStdString());
    return {{QStringLiteral("download"), r.download},
            {QStringLiteral("downloadText"), QString::fromStdString(r.downloadText)},
            {QStringLiteral("restart"), r.restart},
            {QStringLiteral("warning"), r.warning},
            {QStringLiteral("message"), QString::fromStdString(r.message)}};
}

void SampleKitsWrap::download()
{
    using samplekits::DownloadState;
    if (!samplekits::canStart(m_state)) return;
    if (m_script.isEmpty() || !QFileInfo(m_script).isFile()) {
        setState(DownloadState::Failed, text(samplekits::ScriptMissing));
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
        setState(DownloadState::Failed, QString::fromStdString(samplekits::notRun(m_script.toStdString())));
    });
    setState(DownloadState::Running, text(samplekits::Downloading));
    process->start(QStringLiteral("bash"), {m_script});
}

void SampleKitsWrap::readOutput()
{
    if (!m_process) return;
    m_output += m_process->readAll().toStdString();
    samplekits::keepTail(m_output);
    const auto latest = samplekits::progressIn(m_output);
    if (latest && *latest != m_progress) {
        m_progress = *latest;
        emit progressChanged();
    }
}

void SampleKitsWrap::finish(int exitCode, QProcess::ExitStatus status)
{
    using samplekits::DownloadState;
    readOutput();
    if (m_process) m_process->deleteLater();
    const bool normal = status == QProcess::NormalExit;
    if (normal && exitCode == 0) {
        setState(DownloadState::Done, text(samplekits::Installed));
        return;
    }
    setState(DownloadState::Failed, QString::fromStdString(samplekits::notInstalled(m_output, normal, exitCode)));
}

void SampleKitsWrap::requestRestart()
{
    appRestartWrap::request();
    emit restartAsked();
}

void SampleKitsWrap::cancelRestart() { appRestartWrap::cancel(); }
