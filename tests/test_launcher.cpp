// SPDX-License-Identifier: LicenseRef-REE-2.0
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

    // A program from a browser has no "run" permission: it can be marked, but only if it really is a program, belongs to the person, and only for its owner
    void aDownloadedProgramCanBeMarkedButNothingElse()
    {
#if !defined(Q_OS_WIN)
        QTemporaryDir dir;
        auto make = [&](const QString &name, const QByteArray &bytes) {
            const QString path = dir.filePath(name);
            QFile f(path); f.open(QIODevice::WriteOnly); f.write(bytes); f.close();
            f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
            return path;
        };
        const QString elf = make("citra-qt.AppImage", QByteArray("\x7f" "ELF", 4) + QByteArray(64, '\0'));
        const QString script = make("run.sh", "#!/bin/sh\nexit 0\n");
        const QString text = make("notes.txt", "just some words");
        QVERIFY(Launcher::needsExecBit(elf) && Launcher::needsExecBit(text));
        QVERIFY(Launcher::problemWith(elf).contains("not marked as a program"));
        QVERIFY(!Launcher::needsExecBit(dir.filePath("missing")) && !Launcher::needsExecBit(QStringLiteral("relative/path")) && !Launcher::needsExecBit(dir.path()));

        QVERIFY2(Launcher::makeRunnable(elf).isEmpty(), "a compiled program");
        QVERIFY(Launcher::problemWith(elf).isEmpty());
        const QFileDevice::Permissions p = QFileInfo(elf).permissions();
        QVERIFY(p & QFileDevice::ExeOwner);
        QVERIFY(!(p & QFileDevice::ExeGroup) && !(p & QFileDevice::ExeOther));                  // only its owner may run it
        QVERIFY(Launcher::makeRunnable(script).isEmpty());                                       // a script that names its interpreter
        const QString refused = Launcher::makeRunnable(text);                                    // a text file is not made into a program
        QVERIFY2(refused.contains("does not look like a program"), qPrintable(refused));
        QVERIFY(!QFileInfo(text).isExecutable());
        QVERIFY(!Launcher::makeRunnable(dir.filePath("missing")).isEmpty());
        QVERIFY(!Launcher::makeRunnable(QStringLiteral("relative/path")).isEmpty());
        QVERIFY(!Launcher::makeRunnable(dir.path()).isEmpty());                                  // not a folder
        QFile::link(elf, dir.filePath("link"));
        QFile::setPermissions(elf, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QVERIFY(!Launcher::makeRunnable(dir.filePath("link")).isEmpty());                        // not through a link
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

    void templatesSplitLikeWordsAndNothingElse()
    {
        bool ok = false;
        QString why;
        const QString rom = QStringLiteral("/games/my roms/Super Mario; rm -rf ~ $(id).nes");
        // quotes group, {rom} stays one argument whatever the path holds
        QCOMPARE(Launcher::splitTemplate(QStringLiteral("-f \"{rom}\" --fullscreen"), rom, &ok), (QStringList{QStringLiteral("-f"), rom, QStringLiteral("--fullscreen")}));
        QVERIFY(ok);
        QCOMPARE(Launcher::splitTemplate(QStringLiteral("--file={rom}"), rom, &ok), (QStringList{QStringLiteral("--file=") + rom}));
        QCOMPARE(Launcher::splitTemplate(QStringLiteral("'{rom}'"), rom, &ok), (QStringList{rom}));
        QCOMPARE(Launcher::splitTemplate(QStringLiteral("a\\ b {rom}"), QStringLiteral("/r"), &ok), (QStringList{QStringLiteral("a b"), QStringLiteral("/r")}));
        QCOMPARE(Launcher::splitTemplate(QStringLiteral("-x \"\" {rom}"), QStringLiteral("/r"), &ok), (QStringList{QStringLiteral("-x"), QString(), QStringLiteral("/r")}));   // an empty argument stays
        // nothing a shell does happens: these are just characters
        const QStringList lit = Launcher::splitTemplate(QStringLiteral("; rm -rf $(id) `id` | cat > ~/x * {rom} && echo $HOME"), QStringLiteral("/r"), &ok);
        QVERIFY(ok);
        QCOMPARE(lit, (QStringList{QStringLiteral(";"), QStringLiteral("rm"), QStringLiteral("-rf"), QStringLiteral("$(id)"), QStringLiteral("`id`"), QStringLiteral("|"), QStringLiteral("cat"),
                                   QStringLiteral(">"), QStringLiteral("~/x"), QStringLiteral("*"), QStringLiteral("/r"), QStringLiteral("&&"), QStringLiteral("echo"), QStringLiteral("$HOME")}));
        // refused, with a reason, and no arguments at all
        QVERIFY(Launcher::splitTemplate(QStringLiteral("-f --fullscreen"), rom, &ok, &why).isEmpty() && !ok && why.contains("{rom}"));
        QVERIFY(Launcher::splitTemplate(QStringLiteral("-f \"{rom}"), rom, &ok, &why).isEmpty() && !ok && why.contains("quote"));
        QVERIFY(Launcher::splitTemplate(QStringLiteral("{rom} ") + QString(QStringLiteral("a ")).repeated(45), rom, &ok, &why).isEmpty() && !ok);
        QVERIFY(Launcher::splitTemplate(QString(), rom, &ok, &why).isEmpty() && !ok);
    }

    void everyPresetIsAValidTemplateForItsSystems()
    {
        QVERIFY(!Launcher::emulatorPresets(QString()).isEmpty());
        for (const QVariantMap &p : Launcher::emulatorPresets(QString())) {
            bool ok = false;
            QString why;
            QVERIFY2(!Launcher::splitTemplate(p.value("template").toString(), QStringLiteral("/r"), &ok, &why).isEmpty() && ok, qPrintable(p.value("name").toString() + ": " + why));
            QVERIFY(!p.value("systems").toStringList().isEmpty() && !p.value("program").toString().isEmpty());
        }
        bool hasPs2 = false;
        for (const QVariantMap &p : Launcher::emulatorPresets(QStringLiteral("ps2"))) if (p.value("name").toString() == QLatin1String("PCSX2")) hasPs2 = true;
        QVERIFY(hasPs2);
        for (const QVariantMap &p : Launcher::emulatorPresets(QStringLiteral("nes"))) QVERIFY(p.value("systems").toStringList().contains("nes"));   // only what plays it
        QVERIFY(Launcher::emulatorPresets(QStringLiteral("pc")).isEmpty());
    }

    void installedEmulatorsAreFoundInTheApplicationsMenu()
    {
#ifndef Q_OS_WIN
        QTemporaryDir d;
        QVERIFY(d.isValid());
        const QString bin = d.path() + "/bin", apps = d.path() + "/apps";
        QDir().mkpath(bin); QDir().mkpath(apps);
        auto exe = [&](const QString &path) { QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("#!/bin/sh\n"); f.close(); f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); };
        exe(bin + "/flatpak"); exe(bin + "/dolphin-emu"); exe(bin + "/PCSX2-v2.AppImage");
        qputenv("PATH", (bin + ":" + QString::fromLocal8Bit(qgetenv("PATH"))).toLocal8Bit());
        auto desktop = [&](const QString &file, const QString &body) { QFile f(apps + "/" + file); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("[Desktop Entry]\nType=Application\n" + body.toUtf8()); };
        desktop("a.desktop", "Name=Dolphin Emulator\nExec=/usr/bin/flatpak run --branch=stable org.DolphinEmu.dolphin-emu @@u %U @@\nX-Flatpak=org.DolphinEmu.dolphin-emu\n");
        desktop("b.desktop", "Name=Dolphin (package)\nExec=dolphin-emu %f\n");
        desktop("c.desktop", "Name=PCSX2\nExec=\"" + bin + "/PCSX2-v2.AppImage\" %U\n");
        desktop("d.desktop", "Name=Firefox\nExec=firefox %u\n");                                          // not an emulator
        desktop("e.desktop", "Name=Dolphin hidden\nExec=dolphin-emu\nNoDisplay=true\n");                   // not in the menu
        desktop("f.desktop", "Name=Dolphin wrapped\nExec=sh -c 'dolphin-emu && echo x'\n");                 // a wrapper: not guessed at
        desktop("g.desktop", "Name=Dolphin evil\nExec=flatpak run x\nX-Flatpak=--talk-name=evil\n");        // not a valid application id
        const QList<QVariantMap> gc = Launcher::installedEmulators(QStringLiteral("gamecube"), {apps});
        QCOMPARE(gc.size(), 2);
        QCOMPARE(gc.at(0).value("kind").toString(), QStringLiteral("flatpak"));
        QCOMPARE(gc.at(0).value("program").toString(), bin + "/flatpak");
        QCOMPARE(gc.at(0).value("args").toStringList(), (QStringList{QStringLiteral("run"), QStringLiteral("org.DolphinEmu.dolphin-emu")}));
        QVERIFY(gc.at(0).value("label").toString().contains("Flatpak"));
        QVERIFY(gc.at(0).value("template").toString().contains("{rom}"));
        QCOMPARE(gc.at(1).value("kind").toString(), QStringLiteral("menu"));
        QCOMPARE(gc.at(1).value("program").toString(), bin + "/dolphin-emu");
        QVERIFY(gc.at(1).value("args").toStringList().isEmpty());                                         // the field code (%f) is dropped
        const QList<QVariantMap> ps2 = Launcher::installedEmulators(QStringLiteral("ps2"), {apps});      // an integrated AppImage: its own file
        QCOMPARE(ps2.size(), 1);
        QCOMPARE(ps2.first().value("program").toString(), bin + "/PCSX2-v2.AppImage");
        QVERIFY(Launcher::installedEmulators(QStringLiteral("nes"), {apps}).isEmpty());                  // nothing here plays the NES
        QVERIFY(Launcher::validFlatpakId(QStringLiteral("org.DolphinEmu.dolphin-emu")));
        for (const char *bad : {"", "--talk-name=x", "a b.c.d", "dolphin", "org..x", "org.x;rm"}) QVERIFY2(!Launcher::validFlatpakId(QString::fromLatin1(bad)), bad);
#endif
    }

    void steamAddressesAreOnlyDigits()
    {
        QCOMPARE(Launcher::steamUrl(QStringLiteral("620")).toString(), QStringLiteral("steam://rungameid/620"));
        for (const char *bad : {"", "62 0", "620/../x", "620?x=1", "620;rm", "-1", "abc", "1234567890123", "620\n", "\xd9\xa2"})
            QVERIFY2(Launcher::steamUrl(QString::fromUtf8(bad)).isEmpty(), bad);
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
