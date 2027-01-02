// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "core/SteamShortcuts.h"

#include <QFile>
#include <QtTest>

using namespace hop;
using namespace hop::SteamShortcuts;

namespace {
// a shortcuts file the way Steam writes it, with one entry that is not ours
QByteArray steamsOwn()
{
    QByteArray d;
    d.append('\0'); d.append("shortcuts"); d.append('\0');
    d.append('\0'); d.append("0"); d.append('\0');
    d.append('\x02'); d.append("appid"); d.append('\0'); d.append("\x01\x02\x03\x80", 4);
    d.append('\x01'); d.append("AppName"); d.append('\0'); d.append("Other Game"); d.append('\0');
    d.append('\x01'); d.append("Exe"); d.append('\0'); d.append("\"/games/other\""); d.append('\0');
    d.append('\x01'); d.append("LaunchOptions"); d.append('\0'); d.append("-x \"y\""); d.append('\0');
    d.append('\0'); d.append("tags"); d.append('\0'); d.append('\x01'); d.append("0"); d.append('\0'); d.append("favorite"); d.append('\0'); d.append('\x08');
    d.append('\x08');
    d.append('\x08');
    d.append('\x08');
    return d;
}

// an entry the way RecompLauncher writes it: its tag, its program, and (older style) `--play <id>`
QByteArray entryBytes(int index, quint32 appid, const QString &name, const QString &exe, const QString &launch, bool recompLauncherTag)
{
    QByteArray d;
    auto str = [&](const char *k, const QString &v) { d.append('\x01'); d.append(k); d.append('\0'); d.append(v.toUtf8()); d.append('\0'); };
    d.append('\0'); d.append(QByteArray::number(index)); d.append('\0');
    d.append('\x02'); d.append("appid"); d.append('\0');
    for (int i = 0; i < 4; ++i) d.append(char((appid >> (8 * i)) & 0xff));
    str("AppName", name); str("Exe", "\"" + exe + "\""); str("StartDir", "\"/rl\""); str("icon", "/rl/icon.png"); str("LaunchOptions", launch);
    d.append('\0'); d.append("tags"); d.append('\0');
    if (recompLauncherTag) { d.append('\x01'); d.append("0"); d.append('\0'); d.append("RecompLauncher"); d.append('\0'); }
    d.append('\x08');
    d.append('\x08');
    return d;
}
QByteArray fileOf(const QList<QByteArray> &entries)
{
    QByteArray d;
    d.append('\0'); d.append("shortcuts"); d.append('\0');
    for (const QByteArray &e : entries) d.append(e);
    d.append('\x08'); d.append('\x08');
    return d;
}
}

class TestSteamShortcuts : public QObject {
    Q_OBJECT
private slots:
    void theIdIsStableAndHasTheTopBitSet()
    {
        const quint32 a = shortcutAppId("/opt/hop-tunes", "Hop-tunes");
        QCOMPARE(a, shortcutAppId("/opt/hop-tunes", "Hop-tunes"));
        QVERIFY(a & 0x80000000u);
        QVERIFY(a != shortcutAppId("/opt/hop-tunes2", "Hop-tunes"));
    }
    void anEntryIsAddedAndTheOthersStayExactlyAsTheyWere()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("config/shortcuts.vdf");
        QDir().mkpath(dir.filePath("config"));
        QFile f(file); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(steamsOwn()); f.close();

        bool already = true;
        const QString err = addTo(file, {"Hop-tunes", "/home/me/My Apps/Hop-tunes.AppImage", QString(), QString(), QString()}, &already);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QVERIFY(!already);
        QFile r(file); QVERIFY(r.open(QIODevice::ReadOnly)); const QByteArray after = r.readAll();
        bool ok = false;
        const auto list = read(after, &ok);
        QVERIFY(ok);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].value("name").toString(), QStringLiteral("Other Game"));
        QCOMPARE(list[0].value("launchOptions").toString(), QStringLiteral("-x \"y\""));
        QCOMPARE(list[1].value("name").toString(), QStringLiteral("Hop-tunes"));
        QCOMPARE(list[1].value("exe").toString(), QStringLiteral("\"/home/me/My Apps/Hop-tunes.AppImage\""));
        QCOMPARE(list[1].value("startDir").toString(), QStringLiteral("\"/home/me/My Apps\""));
        QVERIFY(after.contains(QByteArray("favorite")));                                  // Steam's own entry, tags included, is kept
        // the file as it was is kept
        QFile b(file + ".hoptunes-backup"); QVERIFY(b.open(QIODevice::ReadOnly)); QCOMPARE(b.readAll(), steamsOwn());

        // the second time nothing is written
        const QByteArray before = after;
        const QString again = addTo(file, {"Hop-tunes", "/home/me/My Apps/Hop-tunes.AppImage", QString(), QString(), QString()}, &already);
        QVERIFY(again.isEmpty() && already);
        QFile r2(file); QVERIFY(r2.open(QIODevice::ReadOnly)); QCOMPARE(r2.readAll(), before);
    }
    void aMissingFileIsMadeAndAnUnknownFileIsLeftAlone()
    {
        QTemporaryDir dir;
        const QString fresh = dir.filePath("userdata/1234/config/shortcuts.vdf");
        QVERIFY(addTo(fresh, {"Hop-tunes", "/opt/Hop-tunes", QString(), QString(), QString()}).isEmpty());
        bool ok = false;
        QFile r(fresh); QVERIFY(r.open(QIODevice::ReadOnly));
        QCOMPARE(read(r.readAll(), &ok).size(), 1); QVERIFY(ok);

        const QString odd = dir.filePath("odd.vdf");
        QFile f(odd); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("this is not a shortcuts file"); f.close();
        const QString err = addTo(odd, {"Hop-tunes", "/opt/Hop-tunes", QString(), QString(), QString()});
        QVERIFY2(err.contains("left alone"), qPrintable(err));
        QFile o(odd); QVERIFY(o.open(QIODevice::ReadOnly)); QCOMPARE(o.readAll(), QByteArray("this is not a shortcuts file"));
        QVERIFY(!QFileInfo::exists(odd + ".hoptunes-backup"));

        QVERIFY(!addTo(fresh, {"Hop-tunes", "relative/path", QString(), QString(), QString()}).isEmpty());   // never a guessed path
    }
    void everyAccountIsFoundButNotTheZeroPlaceholder()
    {
        QTemporaryDir dir;
        for (const char *id : {"0", "1111", "2222", "notanumber"}) QDir().mkpath(dir.filePath(QString("userdata/%1/config").arg(id)));
        const QStringList files = shortcutFiles({dir.path(), dir.path()});                 // the same folder twice is one
        QCOMPARE(files.size(), 2);
        QVERIFY(files[0].contains("/userdata/1111/") && files[1].contains("/userdata/2222/"));
        QVERIFY(shortcutFiles({dir.filePath("none")}).isEmpty());
    }
    // one program can be several games in Steam (one entry per recomp, all started by hop-tunes with different launch options)
    void sameProgramWithDifferentLaunchOptionsAreDifferentEntries()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("userdata/1111/config/shortcuts.vdf");
        bool again = true;
        QCOMPARE(addTo(file, {"Hop-tunes", "/opt/hop-tunes", "/opt", QString(), QString()}, &again), QString());
        QVERIFY(!again);
        QCOMPARE(addTo(file, {"Zelda 64", "/opt/hop-tunes", "/opt", QString(), "--play-recomp '/r' zelda64"}, &again), QString());
        QVERIFY(!again);                                                                   // not taken for the "Hop-tunes" entry
        QCOMPARE(addTo(file, {"Zelda 64", "/opt/hop-tunes", "/opt", QString(), "--play-recomp '/r' zelda64"}, &again), QString());
        QVERIFY(again);                                                                    // the same game again is recognised, nothing added
        QCOMPARE(addTo(file, {"Other", "/opt/hop-tunes", "/opt", QString(), "--play-recomp '/r' other"}, &again), QString());
        QVERIFY(!again);
        QFile f(file); QVERIFY(f.open(QIODevice::ReadOnly));
        const auto entries = read(f.readAll());
        QCOMPARE(entries.size(), 3);
        QCOMPARE(entries[1].value("launchOptions").toString(), QString("--play-recomp '/r' zelda64"));
        QCOMPARE(entries[0].value("launchOptions").toString(), QString());
    }
    // a game RecompLauncher already put in Steam is pointed at hop-tunes (not added a second time), and nothing else is touched
    void recompLauncherEntriesForTheGameArePointedAtHopTunes()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("userdata/1111/config/shortcuts.vdf");
        QDir().mkpath(QFileInfo(file).absolutePath());
        { QFile f(file); QVERIFY(f.open(QIODevice::WriteOnly));
          f.write(fileOf({entryBytes(0, 0x80001111, "Xenoblade X", "/opt/recomplauncher", "--play xcx", true),        // RecompLauncher's, started with --play
                          entryBytes(1, 0x80002222, "Majora", "/rl/launch-majora.sh", QString(), true),               // RecompLauncher's, a launch script, found by its name
                          entryBytes(2, 0x80003333, "Xenoblade X", "/home/me/my-own-script", QString(), false),        // the person's own shortcut with the same name: never touched
                          entryBytes(3, 0x80004444, "Other Game", "/opt/recomplauncher", "--play other", true)})); }   // RecompLauncher's, another game
        const Entry to{"Xenoblade X", "/opt/hop-tunes", "/opt", QString(), "--play-recomp '/r' xcx"};
        QCOMPARE(countRecompLauncherEntries(file, "xcx", {"Xenoblade X"}), 1);                                       // (the untagged one is not counted)
        QCOMPARE(countRecompLauncherEntries(file, "majora", {"Majora", "Zelda 64"}), 1);
        QCOMPARE(countRecompLauncherEntries(file, "nothere", {"Nothing"}), 0);
        QCOMPARE(countRecompLauncherEntries(dir.filePath("none.vdf"), "xcx", {"Xenoblade X"}), 0);
        int changed = 0;
        QCOMPARE(retargetRecompLauncher(file, "xcx", {"Xenoblade X"}, to, &changed), QString());
        QCOMPARE(changed, 1);
        QFile f(file); QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray after = f.readAll();
        const auto e = read(after);
        QCOMPARE(e.size(), 4);                                                                                       // nobody was added or removed
        QCOMPARE(e[0].value("exe").toString(), QString("\"/opt/hop-tunes\""));
        QCOMPARE(e[0].value("launchOptions").toString(), QString("--play-recomp '/r' xcx"));
        QCOMPARE(e[0].value("startDir").toString(), QString("\"/opt\""));
        QCOMPARE(e[0].value("name").toString(), QString("Xenoblade X"));
        QVERIFY(after.contains(QByteArray("appid\0\x11\x11\x00\x80", 9)));                                        // Steam's id for it is kept (its pictures and play time go with the id)
        QVERIFY(after.contains("/rl/icon.png"));                                                                     // and its icon, and its tag
        QCOMPARE(e[1].value("exe").toString(), QString("\"/rl/launch-majora.sh\""));                                 // the others stay exactly as they were
        QCOMPARE(e[2].value("exe").toString(), QString("\"/home/me/my-own-script\""));
        QCOMPARE(e[3].value("launchOptions").toString(), QString("--play other"));
        QVERIFY(QFileInfo::exists(file + ".hoptunes-backup"));
        // done: the entry is now hop-tunes' own, so it is not found again, and a second try changes nothing
        QCOMPARE(countRecompLauncherEntries(file, "xcx", {"Xenoblade X"}), 0);
        QCOMPARE(retargetRecompLauncher(file, "xcx", {"Xenoblade X"}, to, &changed), QString());
        QCOMPARE(changed, 0);
        // a relative program is refused, an unknown file is left alone
        QVERIFY(!retargetRecompLauncher(file, "majora", {"Majora"}, {"Majora", "hop-tunes", QString(), QString(), QString()}, &changed).isEmpty());
        { QFile g(dir.filePath("odd.vdf")); QVERIFY(g.open(QIODevice::WriteOnly)); g.write("not steam's file"); }
        QVERIFY(!retargetRecompLauncher(dir.filePath("odd.vdf"), "xcx", {"Xenoblade X"}, to, &changed).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestSteamShortcuts)
#include "test_steamshortcuts.moc"
