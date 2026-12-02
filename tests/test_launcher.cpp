// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Launcher.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace hop;

class TestLauncher : public QObject {
    Q_OBJECT

    static QString makeProgram(const QString &dir, const QString &name, bool executable)
    {
        const QString path = dir + QLatin1Char('/') + name;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) return {};
        f.write("#!/bin/sh\nexit 0\n");
        f.close();
        f.setPermissions(executable ? QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner : QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        return path;
    }

private slots:
    void problemsAreSaidInPlainWords()
    {
        QTemporaryDir d;
        QVERIFY(d.isValid());
        QVERIFY(!Launcher::problemWith(QString()).isEmpty());                                 // nothing
        QVERIFY(!Launcher::problemWith(QStringLiteral("firefox")).isEmpty());                 // never looked up on PATH
        QVERIFY(!Launcher::problemWith(QStringLiteral("./run.sh")).isEmpty());
        QVERIFY(Launcher::problemWith(d.path() + "/nope").contains(QLatin1String("not there")));
        QVERIFY(Launcher::problemWith(d.path()).contains(QLatin1String("folder")));
#ifndef Q_OS_WIN
        const QString plain = makeProgram(d.path(), QStringLiteral("plain.AppImage"), false);
        QVERIFY(Launcher::problemWith(plain).contains(QLatin1String("allow executing")));    // and hop-tunes does not make it executable for them
        QVERIFY(!QFileInfo(plain).isExecutable());
        const QString good = makeProgram(d.path(), QStringLiteral("good.AppImage"), true);
        QCOMPARE(Launcher::problemWith(good), QString());
#endif
    }

    void anAppImagesEnvironmentIsNotPassedOn()
    {
        const QString app = QStringLiteral("/tmp/.mount_hopXYZ");
        const QStringList env = {
            QStringLiteral("HOME=/home/me"),
            QStringLiteral("APPIMAGE=/home/me/hop-tunes.AppImage"), QStringLiteral("APPDIR=") + app, QStringLiteral("ARGV0=hop-tunes"), QStringLiteral("OWD=/home/me"),
            QStringLiteral("LD_LIBRARY_PATH=") + app + QStringLiteral("/usr/lib:/opt/mine/lib"),
            QStringLiteral("PATH=") + app + QStringLiteral("/usr/bin:/usr/bin:/bin"),
            QStringLiteral("QT_PLUGIN_PATH=") + app + QStringLiteral("/usr/plugins"),
            QStringLiteral("NOTHING=at all"), QStringLiteral("LOOKALIKE=") + app + QStringLiteral("x/keep")};
        const QStringList clean = Launcher::cleanEnvironment(env, app);
        QVERIFY(clean.contains(QStringLiteral("HOME=/home/me")));
        QVERIFY(clean.contains(QStringLiteral("NOTHING=at all")));
        QVERIFY(clean.contains(QStringLiteral("LD_LIBRARY_PATH=/opt/mine/lib")));             // their own part stays
        QVERIFY(clean.contains(QStringLiteral("PATH=/usr/bin:/bin")));
        QVERIFY(clean.contains(QStringLiteral("LOOKALIKE=") + app + QStringLiteral("x/keep")));   // a folder that only starts the same is not inside the AppImage
        for (const QString &e : clean) {
            QVERIFY2(!e.startsWith(QLatin1String("APPIMAGE=")) && !e.startsWith(QLatin1String("APPDIR=")) && !e.startsWith(QLatin1String("ARGV0="))
                         && !e.startsWith(QLatin1String("OWD=")) && !e.startsWith(QLatin1String("QT_PLUGIN_PATH=")), qPrintable(e));
        }
        QCOMPARE(Launcher::cleanEnvironment(env, QString()), env);                              // outside an AppImage nothing is touched
    }

    void theBackendGetsExactlyTheProgramAndItsArguments()
    {
#ifndef Q_OS_WIN
        QTemporaryDir d;
        const QString prog = makeProgram(d.path(), QStringLiteral("run me; rm -rf ~ $(whoami).sh"), true);   // a hostile-looking name is only a name
        QVERIFY(!prog.isEmpty());
        Launcher::Request seen;
        int calls = 0;
        const QString err = Launcher::launch(Launcher::Request{prog, {QStringLiteral("a b"), QStringLiteral(";"), QStringLiteral("$(id)")}, {}},
                                             [&](const Launcher::Request &r, QString *) { seen = r; ++calls; return true; });
        QCOMPARE(err, QString());
        QCOMPARE(calls, 1);
        QCOMPARE(seen.program, prog);
        QCOMPARE(seen.args, (QStringList{QStringLiteral("a b"), QStringLiteral(";"), QStringLiteral("$(id)")}));   // no splitting, no expansion
        // a problem stops it before the backend is asked
        calls = 0;
        QVERIFY(!Launcher::launch(Launcher::Request{d.path() + "/gone", {}, {}}, [&](const Launcher::Request &, QString *) { ++calls; return true; }).isEmpty());
        QCOMPARE(calls, 0);
        // a backend that fails gives its reason
        QCOMPARE(Launcher::launch(Launcher::Request{prog, {}, {}}, [](const Launcher::Request &, QString *e) { *e = QStringLiteral("boom"); return false; }), QStringLiteral("boom"));
#endif
    }

    void aRealProgramReallyStartsDetached()
    {
#ifndef Q_OS_WIN
        if (Launcher::inSandbox()) QSKIP("no host programs from a sandbox");
        QTemporaryDir d;
        const QString marker = d.path() + "/ran.txt";
        const QString prog = d.path() + "/touch.sh";
        QFile f(prog);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\necho \"$PWD\" > \"$1\"\n");
        f.close();
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        QCOMPARE(Launcher::launch(Launcher::Request{prog, {marker}, {}}), QString());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(marker), 5000);
        QFile m(marker);
        QVERIFY(m.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(m.readAll()).trimmed(), QFileInfo(d.path()).canonicalFilePath());   // it started in its own folder
#endif
    }
};

QTEST_MAIN(TestLauncher)
#include "test_launcher.moc"
