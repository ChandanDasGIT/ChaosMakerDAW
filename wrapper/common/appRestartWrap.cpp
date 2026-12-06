#include "appRestartWrap.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>

namespace {
bool s_requested = false;
}

void appRestartWrap::request() { s_requested = true; }
void appRestartWrap::cancel() { s_requested = false; }
bool appRestartWrap::requested() { return s_requested; }

bool appRestartWrap::launch()
{
    const QStringList arguments = QCoreApplication::arguments().mid(1);
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty() && QFileInfo(appImage).isExecutable())
        return QProcess::startDetached(appImage, arguments);
    const QString appRun = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("../../AppRun"));
    if (QFileInfo(appRun).isExecutable()) return QProcess::startDetached(QFileInfo(appRun).canonicalFilePath(), arguments);
    return QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments);
}
