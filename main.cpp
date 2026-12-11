#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include "appRestartWrap.h"
#include "updateDialogWrap.h"

#include <cstdio> // (--install-update's messages)
#include <cstring>

int main(int argc, char *argv[])
{
    // For the release's update test (.github/workflows/release.yml): installs a downloaded
    // package as the in-app updater does, without a window, then quits. (Started like the app,
    // so the launcher's environment is the real one.)
    if (argc == 3 && std::strcmp(argv[1], "--install-update") == 0) {
        QCoreApplication app(argc, argv);
        QCoreApplication::setOrganizationName("ChaosMaker");
        QCoreApplication::setApplicationName("ChaosMaker");
        const QString error = UpdateDialogWrap::installPackage(QFile::decodeName(argv[2]));
        if (!error.isEmpty()) {
            std::fprintf(stderr, "%s\n", qPrintable(error));
            return 1;
        }
        std::printf("Installed.\n");
        return 0;
    }

    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName("ChaosMaker");
    QCoreApplication::setApplicationName("ChaosMaker");
    // The desktop matches the window to its launcher entry and icon by this id.
    QGuiApplication::setDesktopFileName("io.github.chandandasgit.ChaosMaker");
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/icon.svg")));

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    engine.loadFromModule("ChaosMaker", "Main");
    if (auto* updater = engine.singletonInstance<UpdateDialogWrap*>("ChaosMaker", "AppUpdater")) updater->check();

    const int result = QGuiApplication::exec();
    // "Restart" after the sample kits were downloaded or an update installed: the window has closed.
    if (result == 0 && appRestartWrap::requested()) appRestartWrap::launch();
    return result;
}
