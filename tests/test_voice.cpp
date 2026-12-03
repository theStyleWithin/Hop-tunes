// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice/VoiceCommands.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QtTest>

using namespace hop;
using namespace hop::VoiceCommands;

class TestVoice : public QObject {
    Q_OBJECT
private slots:
    void wordsAreTidied()
    {
        QCOMPARE(normalise("Computer, take me to the MOVIES!"), QStringLiteral("computer take me to the movies"));
        QCOMPARE(normalise("scroll down two times"), QStringLiteral("scroll down 2 times"));
        QCOMPARE(normalise("scroll down x5"), QStringLiteral("scroll down 5 times"));
        QCOMPARE(normalise("  what's   playing "), QStringLiteral("whats playing"));
    }
    void withoutTheWakeWordNothingHappens()
    {
        const VoiceIntent v = parse("take me to the movies");
        QVERIFY(!v.ok && !v.heardWake && v.reply.isEmpty());
        QVERIFY(parse("take me to the movies", "computer", false).ok);                   // push to talk needs no wake word
        QVERIFY(!parse("my computer is slow and take me to the movies").ok);              // only at the start
    }
    void aCustomWakeWordWorks()
    {
        QVERIFY(parse("notesy take me to settings", "Notesy").ok);
        QVERIFY(!parse("computer take me to settings", "notesy").ok);
        QCOMPARE(parse("notesy", "notesy").reply, QStringLiteral("yes?"));                // just the wake word: she listens
    }
    void goingPlaces()
    {
        VoiceIntent v = parse("computer take me to the movies");
        QVERIFY(v.ok);
        QCOMPARE(v.action, QStringLiteral("goto"));
        QCOMPARE(v.args.value("tab").toString(), QStringLiteral("videos"));
        QCOMPARE(v.args.value("category").toString(), QStringLiteral("movies"));
        v = parse("Computer, please open settings");
        QCOMPARE(v.args.value("view").toString(), QStringLiteral("settings"));
        v = parse("computer show me the shows");
        QCOMPARE(v.args.value("category").toString(), QStringLiteral("shows"));
        v = parse("computer go to games");
        QCOMPARE(v.args.value("tab").toString(), QStringLiteral("games"));
        v = parse("computer go to now playing");
        QCOMPARE(v.args.value("view").toString(), QStringLiteral("now playing"));
        v = parse("computer take me to narnia");
        QVERIFY(!v.ok);
        QVERIFY(v.reply.contains("narnia"));
    }
    void scrolling()
    {
        VoiceIntent v = parse("computer scroll down");
        QCOMPARE(v.args.value("dir").toString(), QStringLiteral("down"));
        QCOMPARE(v.args.value("times").toInt(), 1);
        v = parse("computer scroll up three times");
        QCOMPARE(v.args.value("dir").toString(), QStringLiteral("up"));
        QCOMPARE(v.args.value("times").toInt(), 3);
        v = parse("computer scroll down x2");
        QCOMPARE(v.args.value("times").toInt(), 2);
        v = parse("computer scroll down 500 times");
        QCOMPARE(v.args.value("times").toInt(), 20);                                      // a mishearing cannot scroll forever
        v = parse("computer scroll all the way to the bottom");
        QCOMPARE(v.args.value("edge").toString(), QStringLiteral("bottom"));
        v = parse("computer scroll to the top");
        QCOMPARE(v.args.value("edge").toString(), QStringLiteral("top"));
    }
    void searchKeepsOnlyTheSearchWords()
    {
        VoiceIntent v = parse("computer search for Star Wars the clone wars");
        QCOMPARE(v.action, QStringLiteral("search"));
        QCOMPARE(v.args.value("term").toString(), QStringLiteral("star wars the clone wars"));
        v = parse("computer look up daft punk");
        QCOMPARE(v.args.value("term").toString(), QStringLiteral("daft punk"));
    }
    void launchingAppsAndPlayback()
    {
        VoiceIntent v = parse("computer launch kick");
        QCOMPARE(v.action, QStringLiteral("launch"));
        QCOMPARE(v.args.value("app").toString(), QStringLiteral("kick"));
        QCOMPARE(parse("computer pause").args.value("what").toString(), QStringLiteral("pause"));
        QCOMPARE(parse("computer skip this song").args.value("what").toString(), QStringLiteral("next"));
        QCOMPARE(parse("computer go back").args.value("what").toString(), QStringLiteral("previous"));    // not "go to back"
        QCOMPARE(parse("computer what can I say").action, QStringLiteral("help"));
    }
    void nonsenseIsSaidOutLoudNotGuessed()
    {
        const VoiceIntent v = parse("computer delete everything");
        QVERIFY(!v.ok);
        QVERIFY(v.heardWake);
        QVERIFY(v.reply.contains("did not understand"));
        QVERIFY(examples().size() >= 5);
    }
    // the voice code never touches the network or writes a recording
    void voiceCodeHasNoNetworkAndNoFiles()
    {
        const QStringList bad = {"QNetwork", "QTcpSocket", "QUdpSocket", "QHostAddress", "QUrl", "QFile", "QSaveFile", "QDir", "QStandardPaths", "QProcess", "QSettings"};
        QDirIterator it(QStringLiteral(HOPTUNES_SOURCE_DIR "/src/voice"), {"*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories);
        int seen = 0;
        while (it.hasNext()) {
            QFile f(it.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(f.readAll());
            for (const QString &w : bad) QVERIFY2(!text.contains(w), qPrintable(f.fileName() + " uses " + w));
            ++seen;
        }
        QVERIFY(seen >= 2);
    }
};

QTEST_APPLESS_MAIN(TestVoice)
#include "test_voice.moc"
