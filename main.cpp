#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include "appRestartWrap.h"
#include "updateDialogWrap.h"

int main(int argc, char *argv[])
{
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
