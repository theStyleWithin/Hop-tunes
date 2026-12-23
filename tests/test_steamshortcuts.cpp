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
};

QTEST_GUILESS_MAIN(TestSteamShortcuts)
#include "test_steamshortcuts.moc"
