#include "testkit.h"
#include "wrapper/common/appRestartWrap.h"
#include "wrapper/instruments/common/sampleKitsWrap.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

// The "Download sample kits" button runs the real get-sample-kits.sh, here on a small archive
// made on the spot (file://, never the internet) into a throwaway data folder.
namespace {

void ensureApp()
{
    if (QCoreApplication::instance()) return;
    static int argc = 1; static char name[] = "samplekitstests"; static char* argv[]{name, nullptr};
    static QCoreApplication app(argc, argv);
}

void waitWhileRunning(SampleKitsWrap& kits)
{
    QElapsedTimer clock; clock.start();
    while (kits.state() == QLatin1String("running") && clock.elapsed() < 30000) {
        QEventLoop loop; QTimer::singleShot(20, &loop, &QEventLoop::quit); loop.exec();
    }
}

// sample-kits/Test/hello.txt packed as tar.xz; returns its SHA-256.
QByteArray makeArchive(const QString& folder, const QString& archive)
{
    QDir(folder).mkpath(QStringLiteral("pack/sample-kits/Test"));
    QFile file(folder + QStringLiteral("/pack/sample-kits/Test/hello.txt"));
    if (!file.open(QIODevice::WriteOnly)) return {};
    file.write("kit");
    file.close();
    if (QProcess::execute(QStringLiteral("tar"), {QStringLiteral("-C"), folder + QStringLiteral("/pack"),
                                                  QStringLiteral("-cJf"), archive, QStringLiteral("sample-kits")}) != 0) return {};
    QFile packed(archive);
    if (!packed.open(QIODevice::ReadOnly)) return {};
    return QCryptographicHash::hash(packed.readAll(), QCryptographicHash::Sha256).toHex();
}

struct Environment {
    QByteArray url, sha, data, tmp;
    Environment() : url(qgetenv("KITS_URL")), sha(qgetenv("KITS_SHA256")), data(qgetenv("XDG_DATA_HOME")), tmp(qgetenv("TMPDIR")) {}
    ~Environment()
    {
        const auto put = [](const char* name, const QByteArray& value) { if (value.isNull()) qunsetenv(name); else qputenv(name, value); };
        put("KITS_URL", url); put("KITS_SHA256", sha); put("XDG_DATA_HOME", data); put("TMPDIR", tmp);
    }
};

} // namespace

TEST(qtsamplekits, the_button_downloads_the_kits_reports_failures_and_asks_for_a_restart)
{
    ensureApp();
    const Environment restore;
    QTemporaryDir dir(QStringLiteral("/tmp/chaosmaker-samplekits-XXXXXX"));
    CHECK(dir.isValid());
    const QString archive = dir.path() + QStringLiteral("/kits.tar.xz");
    const QByteArray sha = makeArchive(dir.path(), archive);
    CHECK(!sha.isEmpty());
    qputenv("KITS_URL", ("file://" + archive).toUtf8());
    qputenv("TMPDIR", dir.path().toUtf8());

    {   // Found in the source tree; a good download installs the kits and offers the restart.
        qputenv("XDG_DATA_HOME", (dir.path() + QStringLiteral("/good")).toUtf8());
        qputenv("KITS_SHA256", sha);
        SampleKitsWrap kits;
        CHECK(kits.available() && kits.script().endsWith(QStringLiteral("packaging/linux/get-sample-kits.sh")));
        CHECK(kits.state() == QLatin1String("idle"));
        kits.download();
        CHECK(kits.state() == QLatin1String("running"));
        waitWhileRunning(kits);
        CHECK(kits.state() == QLatin1String("done"));
        CHECK(kits.message().contains(QStringLiteral("Restart")));
        CHECK(QFile::exists(dir.path() + QStringLiteral("/good/ChaosMaker/sample-kits/Test/hello.txt")));
        CHECK(QFile::exists(dir.path() + QStringLiteral("/good/ChaosMaker/sample-kits/.release")));

        int asked = 0;
        QObject::connect(&kits, &SampleKitsWrap::restartAsked, [&asked] { ++asked; });
        CHECK(!appRestartWrap::requested());
        kits.requestRestart();
        CHECK(asked == 1 && appRestartWrap::requested());
        kits.cancelRestart();   // the unsaved-changes question was called off
        CHECK(!appRestartWrap::requested());
    }
    {   // A damaged download: nothing installed, the script's reason shown, it can be tried again.
        qputenv("XDG_DATA_HOME", (dir.path() + QStringLiteral("/bad")).toUtf8());
        qputenv("KITS_SHA256", QByteArray(64, '0'));
        SampleKitsWrap kits;
        kits.download();
        waitWhileRunning(kits);
        CHECK(kits.state() == QLatin1String("failed"));
        CHECK(kits.message().contains(QStringLiteral("damaged")));
        CHECK(!QDir(dir.path() + QStringLiteral("/bad/ChaosMaker/sample-kits")).exists());
        qputenv("KITS_SHA256", sha);
        kits.download();
        waitWhileRunning(kits);
        CHECK(kits.state() == QLatin1String("done"));
    }
    {   // No script in this copy of the app.
        SampleKitsWrap kits;
        kits.setScript(dir.path() + QStringLiteral("/none.sh"));
        kits.download();
        CHECK(kits.state() == QLatin1String("failed") && kits.message().contains(QStringLiteral("missing")));
        kits.setScript(QString());
        CHECK(!kits.available());
    }
}
