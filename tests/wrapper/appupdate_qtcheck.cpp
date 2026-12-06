#include "testkit.h"
#include "topBar/appSettings/appsettings.h"
#include "topBar/appSettings/updateDialog/sha256.h"
#include "wrapper/common/appRestartWrap.h"
#include "wrapper/topBar/appSettings/updateDialogWrap.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <map>
#include <memory>

// The updater against a small HTTP server on this machine standing in for GitHub: never the
// internet. Settings and files live in a throwaway folder.
namespace {

void ensureApp()
{
    if (QCoreApplication::instance()) return;
    static int argc = 1; static char name[] = "appupdatetests"; static char* argv[]{name, nullptr};
    static QCoreApplication app(argc, argv);
}

void waitFor(const std::function<bool()>& done, int ms = 20000)
{
    QElapsedTimer clock; clock.start();
    while (!done() && clock.elapsed() < ms) {
        QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec();
    }
}

// Settings in the test's own folder, as the other wrapper tests keep them.
void useSettingsIn(const QString& folder)
{
    QCoreApplication::setOrganizationName(QStringLiteral("ChaosMakerAppUpdateTests"));
    QCoreApplication::setApplicationName(QStringLiteral("Tests"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder);
}

void spin(int ms) { waitFor([] { return false; }, ms); }

// Answers GET <path> with the file set for it, honouring "Range: bytes=N-". `cutAfter`: the next
// answer stops after that many bytes (a dropped connection).
struct Server {
    QTcpServer server;
    std::map<QByteArray, QByteArray> files;
    std::map<QByteArray, int> status;          // other than 200, e.g. 404
    QList<QByteArray> ranges;                  // the Range header of each request ("" for none)
    qint64 cutAfter = -1;

    Server()
    {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, [this] {
            while (QTcpSocket* socket = server.nextPendingConnection()) {
                auto request = std::make_shared<QByteArray>();
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, request] {
                    request->append(socket->readAll());
                    if (!request->contains("\r\n\r\n")) return;
                    const QByteArray asked = *request;
                    request->clear();
                    answer(socket, asked);
                });
            }
        });
    }
    QString url(const char* path) const { return QStringLiteral("http://127.0.0.1:%1%2").arg(server.serverPort()).arg(QLatin1String(path)); }

    void answer(QTcpSocket* socket, const QByteArray& request)
    {
        const QList<QByteArray> lines = request.split('\n');
        const QByteArray path = lines.value(0).split(' ').value(1);
        QByteArray range;
        for (const QByteArray& line : lines)
            if (line.toLower().startsWith("range:")) range = line.mid(6).trimmed();
        ranges << range;
        if (status.count(path) || !files.count(path)) {
            const int code = status.count(path) ? status[path] : 404;
            socket->write("HTTP/1.1 " + QByteArray::number(code) + " No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        QByteArray body = files[path];
        QByteArray head = "HTTP/1.1 200 OK\r\n";
        if (range.startsWith("bytes=")) {
            const qint64 from = range.mid(6).chopped(1).toLongLong();
            if (from >= body.size()) {
                socket->write("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                socket->disconnectFromHost();
                return;
            }
            head = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(from) + "-"
                 + QByteArray::number(body.size() - 1) + "/" + QByteArray::number(body.size()) + "\r\n";
            body = body.mid(from);
        }
        socket->write(head + "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n");
        if (cutAfter >= 0) {
            socket->write(body.left(cutAfter));
            cutAfter = -1;
            socket->flush();
            socket->abort();
            return;
        }
        socket->write(body);
        socket->disconnectFromHost();
    }
};

QByteArray release(const char* tag, const QByteArray& assetName, const QString& assetUrl, const QByteArray& content,
                   const QByteArray& digestOf)
{
    return "{\"tag_name\":\"" + QByteArray(tag) + "\",\"html_url\":\"https://example.invalid/page\",\"body\":\"**New:** strings\","
           "\"assets\":[{\"name\":\"" + assetName + "\",\"browser_download_url\":\"" + assetUrl.toUtf8()
         + "\",\"size\":" + QByteArray::number(content.size()) + ",\"digest\":\"sha256:"
         + QByteArray::fromStdString(Sha256::ofText(digestOf.toStdString())) + "\"}]}";
}

struct Environment {
    QByteArray appImage, ld;
    Environment() : appImage(qgetenv("APPIMAGE")), ld(qgetenv("LD_LIBRARY_PATH")) {}
    ~Environment()
    {
        const auto put = [](const char* name, const QByteArray& value) { if (value.isNull()) qunsetenv(name); else qputenv(name, value); };
        put("APPIMAGE", appImage); put("LD_LIBRARY_PATH", ld);
    }
};

} // namespace

TEST(qtappupdate, a_newer_release_is_offered_unless_skipped_or_turned_off)
{
    ensureApp();
    const Environment restore;
    QTemporaryDir dir(QStringLiteral("/tmp/chaosmaker-appupdate-XXXXXX"));
    useSettingsIn(dir.path());
    Server server;
    const QByteArray content = "new app";
    server.files["/latest"] = release("v9.0", "ChaosMaker-9.0-x86_64.AppImage", server.url("/file"), content, content);

    {   // At startup: offered, with its notes and its file for this kind of copy.
        UpdateDialogWrap updater;
        updater.setLatestUrl(server.url("/latest"));
        updater.setKind(appupdate::Kind::AppImage);
        updater.setDownloadFolder(dir.path() + QStringLiteral("/cache"));
        QString offered;
        QObject::connect(&updater, &UpdateDialogWrap::updateAvailable, [&](const QString& v) { offered = v; });
        CHECK(updater.checkAtStartup());
        updater.check();
        waitFor([&] { return !offered.isEmpty(); });
        CHECK(offered == QStringLiteral("9.0") && updater.version() == offered);
        CHECK(updater.notes().contains(QStringLiteral("strings")) && updater.canInstall());
        CHECK(updater.checkState().isEmpty());                   // a startup check reports nothing
        updater.skipThisVersion();
    }
    {   // Skipped: silent at startup, still found by "Check now".
        UpdateDialogWrap updater;
        updater.setLatestUrl(server.url("/latest"));
        int offers = 0;
        QObject::connect(&updater, &UpdateDialogWrap::updateAvailable, [&] { ++offers; });
        updater.check();
        spin(400);
        CHECK(offers == 0);
        updater.checkNow();
        CHECK(updater.checkState() == QStringLiteral("checking"));
        waitFor([&] { return offers > 0; });
        CHECK(offers == 1 && updater.checkState() == QStringLiteral("found"));
        CHECK(!updater.canInstall());                            // a source build: only its page
    }
    {   // Turned off: no check at all at startup.
        QSettings().clear();
        UpdateDialogWrap updater;
        updater.setLatestUrl(server.url("/latest"));
        updater.setCheckAtStartup(false);
        CHECK(QSettings().value(QString::fromLatin1(AppSettings::KeyUpdateCheck)).toBool() == false);
        const int asked = server.ranges.size();
        updater.check();
        spin(300);
        CHECK(server.ranges.size() == asked);
        updater.setCheckAtStartup(true);
    }
    {   // "Check now": the newest already, GitHub not reached, a release that is not a version.
        UpdateDialogWrap updater;
        updater.setRunningVersion(QStringLiteral("9.0"));
        updater.setLatestUrl(server.url("/latest"));
        updater.checkNow();
        waitFor([&] { return updater.checkState() != QStringLiteral("checking"); });
        CHECK(updater.checkState() == QStringLiteral("latest") && updater.version().isEmpty());
        updater.cancel();
        server.status["/down"] = 503;
        updater.setLatestUrl(server.url("/down"));
        updater.checkNow();
        waitFor([&] { return updater.checkState() != QStringLiteral("checking"); });
        CHECK(updater.checkState() == QStringLiteral("failed"));
        updater.cancel();
        server.files["/kits"] = R"({"tag_name":"sample-kits","assets":[]})";
        updater.setLatestUrl(server.url("/kits"));
        updater.checkNow();
        waitFor([&] { return updater.checkState() != QStringLiteral("checking"); });
        CHECK(updater.checkState() == QStringLiteral("failed"));
    }
}

TEST(qtappupdate, the_appimage_is_swapped_after_a_resumed_and_checked_download)
{
    ensureApp();
    const Environment restore;
    QTemporaryDir dir(QStringLiteral("/tmp/chaosmaker-appupdate-XXXXXX"));
    useSettingsIn(dir.path());
    QDir().mkpath(dir.path() + QStringLiteral("/Apps"));
    const QString appImage = dir.path() + QStringLiteral("/Apps/ChaosMaker.AppImage");
    { QFile f(appImage); CHECK(f.open(QIODevice::WriteOnly)); f.write("old app"); }
    qputenv("APPIMAGE", appImage.toUtf8());
    Server server;
    QByteArray content(300000, 'x');
    for (int i = 0; i < content.size(); ++i) content[i] = char('a' + (i * 7919) % 26);
    server.files["/latest"] = release("v9.0", "ChaosMaker-9.0-x86_64.AppImage", server.url("/file"), content, content);
    server.files["/file"] = content;

    UpdateDialogWrap updater;
    updater.setLatestUrl(server.url("/latest"));
    updater.setKind(appupdate::Kind::AppImage);
    updater.setDownloadFolder(dir.path() + QStringLiteral("/cache"));
    updater.checkNow();
    waitFor([&] { return updater.checkState() == QStringLiteral("found"); });
    CHECK(updater.canInstall());

    // The connection drops part way: the part stays, and "Try again" carries on from it.
    server.cutAfter = 120000;
    updater.startUpdate();
    CHECK(updater.downloading());
    waitFor([&] { return !updater.downloading(); });
    CHECK(updater.error().contains(QStringLiteral("failed")) && !updater.installed());
    const QString part = dir.path() + QStringLiteral("/cache/9.0-ChaosMaker-9.0-x86_64.AppImage.part");
    CHECK(QFileInfo(part).size() == 120000);
    updater.startUpdate();
    waitFor([&] { return updater.installed() || !updater.error().isEmpty(); });
    CHECK(server.ranges.last() == QByteArray("bytes=120000-"));
    CHECK(updater.installed() && updater.error().isEmpty() && updater.progress() == 100);
    QFile swapped(appImage);
    CHECK(swapped.open(QIODevice::ReadOnly) && swapped.readAll() == content);
    CHECK(QFileInfo(appImage).isExecutable());
    CHECK(!QFile::exists(part) && QDir(dir.path() + QStringLiteral("/cache")).entryList(QDir::Files).isEmpty());
    CHECK(QSettings().value(QString::fromLatin1(AppSettings::KeyUpdatePending)).toString() == QStringLiteral("9.0"));

    // "Restart now": the window closes, then main() starts the new one.
    int asked = 0;
    QObject::connect(&updater, &UpdateDialogWrap::restartAsked, [&] { ++asked; });
    updater.restartNow();
    CHECK(asked == 1 && appRestartWrap::requested());
    appRestartWrap::cancel();
}

TEST(qtappupdate, a_damaged_download_is_never_installed)
{
    ensureApp();
    const Environment restore;
    QTemporaryDir dir(QStringLiteral("/tmp/chaosmaker-appupdate-XXXXXX"));
    useSettingsIn(dir.path());
    const QString appImage = dir.path() + QStringLiteral("/ChaosMaker.AppImage");
    { QFile f(appImage); CHECK(f.open(QIODevice::WriteOnly)); f.write("old app"); }
    qputenv("APPIMAGE", appImage.toUtf8());
    Server server;
    const QByteArray content = "the real app";
    server.files["/latest"] = release("v9.0", "ChaosMaker-9.0-x86_64.AppImage", server.url("/file"), content, content);
    server.files["/file"] = "a tampered!!";                      // same size, other bytes

    UpdateDialogWrap updater;
    updater.setLatestUrl(server.url("/latest"));
    updater.setKind(appupdate::Kind::AppImage);
    updater.setDownloadFolder(dir.path() + QStringLiteral("/cache"));
    updater.checkNow();
    waitFor([&] { return updater.checkState() == QStringLiteral("found"); });
    updater.startUpdate();
    waitFor([&] { return updater.installed() || !updater.error().isEmpty(); });
    CHECK(updater.error().contains(QStringLiteral("damaged")) && !updater.installed());
    QFile old(appImage);
    CHECK(old.open(QIODevice::ReadOnly) && old.readAll() == "old app");
    CHECK(QDir(dir.path() + QStringLiteral("/cache")).entryList(QDir::Files).isEmpty());
    CHECK(QSettings().value(QString::fromLatin1(AppSettings::KeyUpdatePending)).toString().isEmpty());
}

TEST(qtappupdate, the_tarball_runs_its_installer_without_the_kits_and_the_next_start_tells_if_it_took)
{
    ensureApp();
    const Environment restore;
    QTemporaryDir dir(QStringLiteral("/tmp/chaosmaker-appupdate-XXXXXX"));
    useSettingsIn(dir.path());
    qputenv("LD_LIBRARY_PATH", "/bundled/lib");                  // as AppRun sets it
    // A tarball whose installer writes down how it was run.
    const QString stage = dir.path() + QStringLiteral("/stage/ChaosMaker-9.0-linux-x86_64");
    QDir().mkpath(stage);
    const QString marker = dir.path() + QStringLiteral("/ran.txt");
    {
        QFile script(stage + QStringLiteral("/install-app.sh"));
        CHECK(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/bash\necho \"args=$* ld=${LD_LIBRARY_PATH:-none}\" > '" + marker.toUtf8() + "'\n");
    }
    const QString tarball = dir.path() + QStringLiteral("/update.tar.xz");
    CHECK(QProcess::execute(QStringLiteral("tar"), {QStringLiteral("-C"), dir.path() + QStringLiteral("/stage"), QStringLiteral("-cJf"),
                                                    tarball, QStringLiteral("ChaosMaker-9.0-linux-x86_64")}) == 0);
    QFile packed(tarball);
    CHECK(packed.open(QIODevice::ReadOnly));
    const QByteArray content = packed.readAll();
    Server server;
    server.files["/latest"] = release("v9.0", "ChaosMaker-9.0-linux-x86_64.tar.xz", server.url("/file"), content, content);
    server.files["/file"] = content;
    const QString cache = dir.path() + QStringLiteral("/cache");

    {
        UpdateDialogWrap updater;
        updater.setLatestUrl(server.url("/latest"));
        updater.setKind(appupdate::Kind::Tarball);
        updater.setDownloadFolder(cache);
        QString offered;
        QObject::connect(&updater, &UpdateDialogWrap::updateAvailable, [&](const QString& v) { offered = v; });
        updater.check();
        waitFor([&] { return !offered.isEmpty(); });
        updater.startUpdate();
        waitFor([&] { return updater.installed() || !updater.error().isEmpty(); });
        CHECK(updater.installed());
        QFile ran(marker);
        CHECK(ran.open(QIODevice::ReadOnly));
        CHECK(ran.readAll().trimmed() == "args=--no-kits ld=none");
        CHECK(QDir(cache).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());   // nothing left behind
    }
    {   // The next start is still the old version: it did not take, and says so.
        QDir().mkpath(cache);
        for (const char* name : {"/0.1-ChaosMaker-0.1-x86_64.AppImage", "/9.0-ChaosMaker-9.0-linux-x86_64.tar.xz.part"}) {
            QFile f(cache + QLatin1String(name)); CHECK(f.open(QIODevice::WriteOnly)); f.write("x");
        }
        server.status["/latest"] = 503;                         // offline this time
        UpdateDialogWrap updater;
        updater.setLatestUrl(server.url("/latest"));
        updater.setKind(appupdate::Kind::Tarball);
        updater.setDownloadFolder(cache);
        int offers = 0;
        QObject::connect(&updater, &UpdateDialogWrap::updateAvailable, [&] { ++offers; });
        updater.check();
        CHECK(updater.unfinished() && updater.version() == QStringLiteral("9.0") && offers == 1);
        CHECK(QSettings().value(QString::fromLatin1(AppSettings::KeyUpdatePending)).toString().isEmpty());
        CHECK(!QFile::exists(cache + QStringLiteral("/0.1-ChaosMaker-0.1-x86_64.AppImage")));       // an old download
        CHECK(QFile::exists(cache + QStringLiteral("/9.0-ChaosMaker-9.0-linux-x86_64.tar.xz.part")));  // kept to resume
        spin(300);
    }
    {   // Updated: nothing to say.
        QSettings().setValue(QString::fromLatin1(AppSettings::KeyUpdatePending), QStringLiteral("9.0"));
        UpdateDialogWrap updater;
        updater.setRunningVersion(QStringLiteral("9.0"));
        updater.setLatestUrl(server.url("/latest"));
        updater.setDownloadFolder(cache);
        updater.check();
        CHECK(!updater.unfinished());
        CHECK(QSettings().value(QString::fromLatin1(AppSettings::KeyUpdatePending)).toString().isEmpty());
        CHECK(!QFile::exists(cache + QStringLiteral("/9.0-ChaosMaker-9.0-linux-x86_64.tar.xz.part")));  // this version's: done with
        spin(300);
    }
}
