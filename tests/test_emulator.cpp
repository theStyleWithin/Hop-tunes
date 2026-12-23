// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/EmuHost.h"
#include "emu/EmuPaths.h"
#include "emu/EmuSession.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using hop::EmuSession;

class EmulatorTest : public QObject {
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
    void initTestCase()
    {
        qputenv("XDG_DATA_HOME", dir.filePath("data").toUtf8());              // the saves of these tests go to the temporary folder
        QCoreApplication::setApplicationName(QStringLiteral("emu_host_main"));   // the helper's name, so both find the same data folder (the real program is one and the same)
    }
    void theMessagesSurviveTheirWayThroughAPipe()
    {
        QByteArray stream = hop::EmuProtocol::encode(hop::EmuProtocol::Message, "hello") + hop::EmuProtocol::encode(hop::EmuProtocol::Alive, {});
        quint8 t; QByteArray p; bool corrupt = false;
        QByteArray half = stream.left(7);
        QVERIFY(!hop::EmuProtocol::take(half, &t, &p, &corrupt));              // not all of it yet
        QVERIFY(hop::EmuProtocol::take(stream, &t, &p, &corrupt));
        QCOMPARE(int(t), int(hop::EmuProtocol::Message));
        QCOMPARE(p, QByteArray("hello"));
        QVERIFY(hop::EmuProtocol::take(stream, &t, &p, &corrupt));
        QCOMPARE(int(t), int(hop::EmuProtocol::Alive));
        QVERIFY(stream.isEmpty());
        QByteArray evil(5, '\xff');                                            // a length of four gigabytes
        QVERIFY(!hop::EmuProtocol::take(evil, &t, &p, &corrupt));
        QVERIFY(corrupt);
    }
    void aGameRunsInTheHelperAndShowsPicturesAndTakesButtons()
    {
        EmuSession s;
        QString why = s.start(QStringLiteral(FAKE_CORE), QStringLiteral("fake"), game("FAKEgame"), QStringLiteral("Fake game"), QStringLiteral(HELPER));
        QVERIFY2(why.isEmpty(), qPrintable(why));
        QVERIFY(s.running());
        QCOMPARE(s.fps(), 50.0);
        QSignalSpy frames(&s, &EmuSession::frameReady);
        QTRY_VERIFY_WITH_TIMEOUT(frames.size() >= 5, 5000);
        QCOMPARE(s.frame().size(), QSize(64, 48));
        s.press(QStringLiteral("a"), true);
        const int before = frames.size();
        QTRY_VERIFY_WITH_TIMEOUT(frames.size() > before + 3, 5000);
        // the button travels to the helper process on its own time (a slow machine can show a few frames before it arrives): wait for it to show
        QTRY_VERIFY_WITH_TIMEOUT(((s.frame().pixel(0, 0) >> 8) & 0xFFFF) & (1u << 8), 5000);   // the "a" button reached the core
        s.stop();
        QVERIFY(!s.running());
        QVERIFY(s.endedBecause().isEmpty());                                   // a normal stop is not a failure
    }
    void aGameTheCoreRefusesGivesAReasonAndNothingKeepsRunning()
    {
        EmuSession s;
        const QString why = s.start(QStringLiteral(FAKE_CORE), QStringLiteral("fake"), game("not a game"), QStringLiteral("x"), QStringLiteral(HELPER));
        QVERIFY(why.contains(QStringLiteral("could not start")));
        QVERIFY(!s.running());
        QVERIFY(!s.start(QStringLiteral("/no/such/core.so"), QStringLiteral("fake"), game("FAKE"), QStringLiteral("x"), QStringLiteral(HELPER)).isEmpty());
        QVERIFY(!s.start(game("not a library", "x.so"), QStringLiteral("fake"), game("FAKE"), QStringLiteral("x"), QStringLiteral(HELPER)).isEmpty());
    }
    void aCoreThatCrashesOnlyClosesTheGame()
    {
        EmuSession s;
        QVERIFY(s.start(QStringLiteral(FAKE_CORE), QStringLiteral("fake"), game("FAKECRASH"), QStringLiteral("x"), QStringLiteral(HELPER)).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!s.running(), 8000);                          // this very test process is still here
        QVERIFY(s.endedBecause().contains(QStringLiteral("crashed")));
        QVERIFY(s.endedBecause().contains(QStringLiteral("Hop-tunes is fine")));
        // and a new game starts normally afterwards
        QVERIFY(s.start(QStringLiteral(FAKE_CORE), QStringLiteral("fake"), game("FAKEok"), QStringLiteral("y"), QStringLiteral(HELPER)).isEmpty());
        QVERIFY(s.running());
        QVERIFY(s.endedBecause().isEmpty());
    }
    void aCoreThatHangsIsClosedAfterAWhile()
    {
        EmuSession s;
        s.setWatchdogMs(1500);
        QVERIFY(s.start(QStringLiteral(FAKE_CORE), QStringLiteral("fake"), game("FAKEHANG"), QStringLiteral("x"), QStringLiteral(HELPER)).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!s.running(), 10000);
        QVERIFY(s.endedBecause().contains(QStringLiteral("stopped responding")));
    }
    void statesAndTheBatterySaveLiveInTheOwnFolderOnly()
    {
        EmuSession s;
        const QString g = game("FAKEsave");
        QVERIFY(s.start(QStringLiteral(FAKE_CORE), QStringLiteral("fake"), g, QStringLiteral("x"), QStringLiteral(HELPER)).isEmpty());
        QTest::qWait(300);
        s.saveState(1);
        const QString path = hop::EmuPaths::savePathFor(QStringLiteral("fake"), g, QStringLiteral(".state1"));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path), 5000);
        QVERIFY(path.startsWith(hop::EmuPaths::saveFolder()));
        QCOMPARE(QFileInfo(path).size(), qint64(4));
        s.stop();
        // a hostile name cannot leave the folder
        const QString evil = hop::EmuPaths::savePathFor(QStringLiteral("../../x"), QStringLiteral("/tmp/../../etc/pass.wd"), QStringLiteral(".srm"));
        QVERIFY(evil.startsWith(hop::EmuPaths::saveFolder() + "/"));
        QVERIFY(!evil.contains(".."));
    }
    void closingTheWindowEndsTheHelper()
    {
        auto *s = new EmuSession;
        QVERIFY(s->start(QStringLiteral(FAKE_CORE), QStringLiteral("fake"), game("FAKEbye"), QStringLiteral("x"), QStringLiteral(HELPER)).isEmpty());
        delete s;                                                              // must not hang or leave the test waiting
    }
};

QTEST_MAIN(EmulatorTest)
#include "test_emulator.moc"
