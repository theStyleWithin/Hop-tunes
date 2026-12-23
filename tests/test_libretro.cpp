// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/LibretroCore.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using hop::LibretroCore;

class LibretroTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    QString game(const QByteArray &bytes, const QString &name = QStringLiteral("g.fake"))
    {
        const QString p = dir.filePath(name);
        QFile f(p);
        f.open(QIODevice::WriteOnly);
        f.write(bytes);
        return p;
    }
private slots:
    void aCoreIsLoadedAndDescribed()
    {
        LibretroCore c;
        QString why;
        QVERIFY2(c.load(QStringLiteral(FAKE_CORE), &why), qPrintable(why));
        QCOMPARE(c.name(), QStringLiteral("Fake core"));
        QCOMPARE(c.extensions(), (QStringList{QStringLiteral("fake"), QStringLiteral("fake2")}));
        QVERIFY(!c.needsFullPath());
    }
    void somethingThatIsNotACoreIsRefused()
    {
        LibretroCore c;
        QString why;
        QVERIFY(!c.load(game("not a library", "x.so"), &why));
        QVERIFY(!why.isEmpty());
        QVERIFY(!c.load(dir.filePath("missing.so"), &why));
    }
    void aGameRunsAndGivesPictureAndSound()
    {
        LibretroCore c;
        QVERIFY(c.load(QStringLiteral(FAKE_CORE), nullptr));
        QString why;
        QVERIFY2(c.loadGame(game("FAKEdata"), &why), qPrintable(why));
        QCOMPARE(c.fps(), 50.0);
        QCOMPARE(c.sampleRate(), 32000.0);
        c.run();
        c.run();
        QCOMPARE(c.frame().size(), QSize(64, 48));
        QCOMPARE(c.frame().pixel(3, 3) & 0xFF, 2u);                         // the second frame
        QCOMPARE(c.takeAudio().size(), 2 * 640 * 4);                        // two frames of 16-bit stereo
        QVERIFY(c.takeAudio().isEmpty());
    }
    void aWrongGameIsRefusedWithAReason()
    {
        LibretroCore c;
        QVERIFY(c.load(QStringLiteral(FAKE_CORE), nullptr));
        QString why;
        QVERIFY(!c.loadGame(game("nope"), &why));
        QVERIFY(why.contains(QStringLiteral("could not start")));
        QVERIFY(!c.loadGame(dir.filePath("none.fake"), &why));
        QVERIFY(!c.loadGame(QString(), &why));                              // this core needs a game
    }
    void buttonsReachTheCore()
    {
        LibretroCore c;
        QVERIFY(c.load(QStringLiteral(FAKE_CORE), nullptr));
        QVERIFY(c.loadGame(game("FAKE"), nullptr));
        c.setPad(0, LibretroCore::padBit(QStringLiteral("a")) | LibretroCore::padBit(QStringLiteral("start")));
        c.run();
        const unsigned held = (c.frame().pixel(0, 0) >> 8) & 0xFFFF;
        QVERIFY(held & LibretroCore::padBit(QStringLiteral("a")));
        QVERIFY(held & LibretroCore::padBit(QStringLiteral("start")));
        QVERIFY(!(held & LibretroCore::padBit(QStringLiteral("up"))));
        QCOMPARE(LibretroCore::padBit(QStringLiteral("nonsense")), 0u);
    }
    void statesAndSavesComeBack()
    {
        LibretroCore c;
        QVERIFY(c.load(QStringLiteral(FAKE_CORE), nullptr));
        QVERIFY(c.loadGame(game("FAKE"), nullptr));
        for (int i = 0; i < 5; ++i) c.run();
        const QByteArray s = c.saveState();
        QVERIFY(!s.isEmpty());
        for (int i = 0; i < 5; ++i) c.run();
        QVERIFY(c.loadState(s));
        c.run();
        QCOMPARE(c.frame().pixel(0, 0) & 0xFF, 6u);                         // back at frame 5, then one more
        c.setSaveRam(QByteArray("0123456789abcdef"));
        QCOMPARE(c.saveRam(), QByteArray("0123456789abcdef"));
    }
    void aRealCoreRunsWhenOneIsGiven()                                      // HOPTUNES_TEST_CORE=/path/2048_libretro.so (a core that needs no game)
    {
        const QString path = qEnvironmentVariable("HOPTUNES_TEST_CORE");
        if (path.isEmpty()) QSKIP("no real core given");
        LibretroCore c;
        QString why;
        QVERIFY2(c.load(path, &why), qPrintable(why));
        QVERIFY2(c.loadGame(QString(), &why), qPrintable(why));
        for (int i = 0; i < 30; ++i) c.run();
        QVERIFY(!c.frame().isNull());
        qInfo() << c.name() << c.version() << c.frame().size() << c.fps();
    }
};

QTEST_MAIN(LibretroTest)
#include "test_libretro.moc"
