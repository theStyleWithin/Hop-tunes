// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice/VoiceCommands.h"
#include "voice/VoskEngine.h"

#include <QDir>
#include <array>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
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
    void aSpeechEngineDropsLittleWordsSoTheyAreOptional()
    {
        QCOMPARE(parse("computer take me the movies").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse("computer go games").args.value("tab").toString(), QStringLiteral("games"));
        QCOMPARE(parse("computer scroll the bottom").args.value("edge").toString(), QStringLiteral("bottom"));
        QCOMPARE(parse("computer take me two the movies").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse("computer search four star wars").args.value("term").toString(), QStringLiteral("star wars"));
        QCOMPARE(parse("computer scroll bottom").args.value("edge").toString(), QStringLiteral("bottom"));
        QCOMPARE(parse("computer open the games").args.value("tab").toString(), QStringLiteral("games"));
    }
    // What the real Vosk recogniser handed the parser for "computer, take me to the movies" and friends (spoken with synthetic voices): small words
    // dropped or garbled, "[unk]" for a word it could not make out. These used to be "sorry, I did not understand".
    void realRecogniserOutputStillGoesToThePlace()
    {
        const QList<std::array<QString, 3>> heard = {      // heard, tab, category
            {"computer take [unk] movies", "videos", "movies"},
            {"computer take me two the movies", "videos", "movies"},
            {"computer take me movies", "videos", "movies"},
            {"computer take mute cartoons", "videos", "cartoons"},
            {"computer take me two cartoon", "videos", "cartoons"},
            {"computer go shows", "videos", "shows"},
            {"computer shows", "videos", "shows"},
            {"computer take me ten the podcasts", "podcasts", ""},
            {"computer go top podcasts", "podcasts", ""},
            {"computer go to game", "games", ""},
            {"computer take [unk] ebooks", "ebooks", ""},
            {"computer go time videos", "videos", ""},
            {"computer the movies", "videos", "movies"},
            {"computer open the games menu", "games", ""},
            {"hey computer take me to the music", "music", ""},
            {"computer take me to the vidios section", "videos", ""},      // one letter wrong on a longer word
        };
        for (const auto &h : heard) {
            const VoiceIntent v = parse(h[0]);
            QVERIFY2(v.ok, qPrintable(h[0]));
            QCOMPARE(v.action, QStringLiteral("goto"));
            QCOMPARE(v.args.value("tab").toString(), h[1]);
            QCOMPARE(v.args.value("category").toString(), h[2]);
        }
    }
    void aLostPlaceAsksWhereToInsteadOfGuessing()
    {
        for (const char *h : {"computer take [unk]", "computer show [unk]", "computer go"}) {
            const VoiceIntent v = parse(h);
            QVERIFY2(!v.ok, h);
            QVERIFY(v.heardWake);
            QVERIFY2(v.reply.startsWith("where to"), h);
        }
        QVERIFY(!parse("computer take me to narnia").ok);                                            // a place that does not exist is still said out loud
        QVERIFY(parse("computer take me to narnia").reply.contains("narnia"));
        QVERIFY(!parse("computer [unk]").ok);                                                          // nothing made out at all: not a command
    }
    void aPlaceWordInsideAnotherCommandIsNotATripThere()
    {
        for (const char *h : {"computer pause music", "computer play the music", "computer search for movies", "computer launch games", "computer next song"}) {
            const VoiceIntent v = parse(h);
            QVERIFY2(v.action != QLatin1String("goto"), h);
        }
        QCOMPARE(parse("computer search for movies").action, QStringLiteral("search"));
        QCOMPARE(parse("computer show me the anime").args.value("category").toString(), QStringLiteral("anime"));   // "show" is a word for going, not the shows
    }
    void wakeWordSurvivesAStrayWordInFront()
    {
        QVERIFY(parse("[unk] computer take me to the movies").ok);
        QVERIFY(parse("okay computer open settings").ok);
        QVERIFY(!parse("take me to the movies").ok);                                                  // still needs the wake word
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
    // The AppImage (and every Debian-style build) puts libvosk in lib/<architecture>-linux-gnu: the loader must look there, not only in lib
    // (it did not, so voice commands never started from the released AppImage: "the speech engine library (libvosk) is not installed").
    void theEngineLibraryIsFoundWhereADistributionStyleBuildPutsIt()
    {
        QTemporaryDir root;
        QDir().mkpath(root.filePath("usr/bin"));
        QDir().mkpath(root.filePath("usr/lib/x86_64-linux-gnu"));
        const QStringList c = SpeechModel::libraryCandidates(root.filePath("usr/bin"));
        QVERIFY(c.contains(root.filePath("usr/lib/x86_64-linux-gnu/libvosk")));
        QVERIFY(c.indexOf(root.filePath("usr/lib/x86_64-linux-gnu/libvosk")) > c.indexOf(root.filePath("usr/bin/libvosk")));
        QVERIFY(c.contains(root.filePath("usr/lib/libvosk")));
        QCOMPARE(c.last(), QStringLiteral("vosk"));                                              // the system's own search is the last resort
        QVERIFY(c.contains("/app/lib/libvosk"));                                                  // the Flatpak
    }
    // The real speech engine, when it is given: HOPTUNES_SPEECH_MODEL=/path/to/model (and libvosk on LD_LIBRARY_PATH), with espeak-ng and sox installed to make
    // test speech. Synthetic speech is not a person: this shows the whole path works (sound in, command out), not how well it hears a real voice.
    void theRealEngineHearsCommandsFromSpeech()
    {
        const QString model = qEnvironmentVariable("HOPTUNES_SPEECH_MODEL");
        if (model.isEmpty()) QSKIP("set HOPTUNES_SPEECH_MODEL (and LD_LIBRARY_PATH for libvosk) to try the real speech engine");
        VoskEngine e;
        QString why;
        QVERIFY2(e.load(model, &why), qPrintable(why));
        QVERIFY(e.knowsWord("movies"));
        QVERIFY(!e.knowsWord("zzqxv"));
        e.setVocabulary(vocabulary());
        QTemporaryDir tmp;
        struct Case { const char *say, *action, *key, *value; };
        const Case cases[] = {
            {"computer take me to the movies", "goto", "category", "movies"}, {"computer open settings", "goto", "view", "settings"},
            {"computer scroll to the bottom", "scroll", "edge", "bottom"}, {"computer launch kick", "launch", "app", "kick"},
            {"computer pause", "playback", "what", "pause"}, {"computer next song", "playback", "what", "next"},
            {"computer search for star wars", "search", "term", "star wars"}};
        int right = 0, total = 0;
        for (const char *voice : {"en-us", "en-gb", "en-us+f3"})
        for (const Case &c : cases) {
            const QString raw = tmp.filePath("raw.wav"), wav = tmp.filePath("t.wav");
            QProcess::execute("espeak-ng", {"-v", voice, "-s", "160", "-w", raw, c.say});
            QProcess::execute("sox", {raw, "-r", "16000", "-c", "1", "-b", "16", wav, "pad", "0", "1.2"});     // the pause after the sentence ends it
            QFile f(wav);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray pcm = f.readAll().mid(44);
            QSignalSpy heard(&e, &SpeechEngine::heard);
            for (int i = 0; i < pcm.size(); i += 3200) e.feed(pcm.mid(i, 3200));
            const VoiceIntent v = heard.isEmpty() ? VoiceIntent() : parse(heard.last().first().toString());
            const bool ok = v.ok && v.action == c.action && v.args.value(c.key).toString() == c.value;
            qInfo().noquote() << (ok ? "heard right:" : "MISSED:") << c.say << "->" << (heard.isEmpty() ? QString("(nothing)") : heard.last().first().toString());
            right += ok; ++total;
            e.reset();
        }
        qInfo() << right << "of" << total << "synthetic commands came out right";
        QVERIFY2(right * 10 >= total * 7, qPrintable(QString("only %1 of %2 commands came out right").arg(right).arg(total)));
    }

    // the voice code never touches the network and never writes a recording
    void voiceCodeHasNoNetworkAndNoFileWriting()
    {
        const QStringList bad = {"QNetwork", "QTcpSocket", "QUdpSocket", "QSslSocket", "QHostAddress", "QUrl", "QSaveFile", "QTemporaryFile", "QTemporaryDir", "QStandardPaths",
                                 "QProcess", "QSettings", "WriteOnly", "Append", "ReadWrite", "filesink", "wavenc", "splitmuxsink", "QMediaRecorder", "QAudioSource"};
        QDirIterator it(QStringLiteral(HOPTUNES_SOURCE_DIR "/src/voice"), {"*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories);
        int seen = 0;
        while (it.hasNext()) {
            QFile f(it.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(f.readAll());
            for (const QString &w : bad) QVERIFY2(!text.contains(w), qPrintable(f.fileName() + " uses " + w));
            ++seen;
        }
        QVERIFY(seen >= 6);
    }
    void theVocabularyHasTheCommandWordsAndTheWakeWord()
    {
        const QStringList v = vocabulary("hey buddy");
        QVERIFY(v.contains("movies") && v.contains("scroll") && v.contains("computer") == false);
        QVERIFY(v.contains("hey") && v.contains("buddy") && v.contains("two"));
        QVERIFY(vocabulary().contains("computer"));
    }
};

QTEST_GUILESS_MAIN(TestVoice)
#include "test_voice.moc"
