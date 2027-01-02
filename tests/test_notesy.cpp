// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/LlamaBackend.h"
#include "apps/LoopbackHttp.h"
#include "apps/Notesy.h"
#include "core/NotesyModels.h"
#include "core/NotesyPersona.h"
#include "net/AppNet.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace hop;

namespace {

void touch(const QString &path, qint64 bytes = 10)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray(int(bytes), 'x'));
}

// a gateway that answers from memory: a file of `blob`, with HTTP Range slices
class BlobTransport : public NetTransport {
public:
    QByteArray blob;
    QStringList hosts;
    int fail416At = -1;
    int calls = 0;
    void get(const QUrl &url, const QByteArray &, const QByteArray &, NetLimits l, Done done) override
    {
        ++calls;
        hosts << url.host();
        NetReply r;
        if (l.rangeStart >= blob.size()) { r.status = 416; r.error = QStringLiteral("the site answered 416"); }
        else {
            r.status = 206;
            r.body = blob.mid(l.rangeStart, l.rangeLength);
            r.total = blob.size();
        }
        QTimer::singleShot(0, this, [done, r] { done(r); });
    }
    void abortAll() override {}
};

class FakeBackend : public LlmBackend {
public:
    QString server = QStringLiteral("/bin/sh");
    bool failStart = false;
    int starts = 0, stops = 0, chats = 0;
    QString model;
    bool up = false;
    QJsonArray lastMessages;
    QString findServer(const QString &) const override { return server; }
    void start(const QString &, const QString &m, int) override
    {
        ++starts;
        QTimer::singleShot(0, this, [this, m] { if (failStart) emit startFailed(QStringLiteral("no memory")); else { up = true; model = m; emit ready(); } });
    }
    bool running() const override { return up; }
    QString runningModel() const override { return up ? model : QString(); }
    void chat(const QJsonArray &m) override { ++chats; lastMessages = m; }
    int cancels = 0;
    void cancelChat() override { ++cancels; }
    void stop() override { ++stops; up = false; }
};

} // namespace

class TestNotesy : public QObject {
    Q_OBJECT
    QTemporaryDir m_tmp;

private slots:
    void initTestCase()
    {
        QVERIFY(m_tmp.isValid());
        qputenv("XDG_DATA_HOME", (m_tmp.path() + "/xdg").toUtf8());
        qputenv("HOPTUNES_DATA_DIR", (m_tmp.path() + "/data").toUtf8());
        qputenv("HOME", (m_tmp.path() + "/home").toUtf8());
    }

    // ---- models ----
    void theDormsFolderIsFoundWhereDormsKeepsIt()
    {
        QCOMPARE(NotesyModels::dormsDir(), QDir::cleanPath(m_tmp.path() + "/xdg/io.github.thestylewithin.dorms/models"));
        touch(NotesyModels::dormsDir() + "/Llama-3.2-3B-Instruct-Q4_K_M.gguf", 300);
        touch(NotesyModels::dormsDir() + "/notes.txt");
        const QStringList dirs = NotesyModels::searchDirs({});
        QVERIFY(dirs.contains(NotesyModels::dormsDir()));
        const auto models = NotesyModels::list(dirs);
        QCOMPARE(models.size(), 1);                                                     // only .gguf files
        QCOMPARE(models.first().where, QStringLiteral("dorms"));
    }
    void aCustomFolderAddsModelsAndTheSameNameIsListedOnce()
    {
        const QString mine = m_tmp.path() + "/mymodels";
        touch(mine + "/Other-7B.GGUF", 500);
        touch(mine + "/Llama-3.2-3B-Instruct-Q4_K_M.gguf", 999);                        // same name as Dorms': the first folder wins
        const auto models = NotesyModels::list(NotesyModels::searchDirs({mine}));
        QCOMPARE(models.size(), 2);
        QCOMPARE(models.first().where, QStringLiteral("dorms"));
        QCOMPARE(models.last().where, QStringLiteral("folder"));
    }
    void fileNamesAreSafe()
    {
        QVERIFY(NotesyModels::fileNameProblem("model.gguf").isEmpty());
        QVERIFY(!NotesyModels::fileNameProblem("../x.gguf").isEmpty());
        QVERIFY(!NotesyModels::fileNameProblem("a/b.gguf").isEmpty());
        QVERIFY(!NotesyModels::fileNameProblem(".hidden.gguf").isEmpty());
        QVERIFY(!NotesyModels::fileNameProblem("model.exe").isEmpty());
    }
    void aDownloadIsCheckedAgainstItsSizeAndChecksum()
    {
        const QString p = m_tmp.path() + "/dl.part";
        touch(p, 100);
        bool discard = true;
        QVERIFY(NotesyModels::verify(p, 0, {}, &discard).isEmpty());                    // nothing known: accepted
        QVERIFY(!NotesyModels::verify(p, 200, {}, &discard).isEmpty());                 // stopped early: kept, to carry on
        QVERIFY(!discard);
        QVERIFY(!NotesyModels::verify(p, 50, {}, &discard).isEmpty());                  // too long: damaged
        QVERIFY(discard);
        const QString sha = QString::fromLatin1(QCryptographicHash::hash(QByteArray(100, 'x'), QCryptographicHash::Sha1).toHex());
        QVERIFY(NotesyModels::verify(p, 100, sha, &discard).isEmpty());
        QVERIFY(!NotesyModels::verify(p, 100, QString(40, '0'), &discard).isEmpty());
        QVERIFY(discard);
    }
    void thePickFitsTheMemory()
    {
        QCOMPARE(NotesyModels::recommendedFor(4), QStringLiteral("llama-3.2-1b"));
        QCOMPARE(NotesyModels::recommendedFor(8), QStringLiteral("llama-3.2-3b"));
        QCOMPARE(NotesyModels::recommendedFor(32), QStringLiteral("mistral-nemo-12b"));
        QCOMPARE(NotesyModels::recommendedFor(0), QStringLiteral("llama-3.2-3b"));       // unknown: the middle one
        for (const auto &p : NotesyModels::presets()) QVERIFY2(p.url.startsWith("https://huggingface.co/"), qPrintable(p.id));
    }

    // ---- who she is ----
    void herCardHasHerSpiritAndHerHonesty()
    {
        const QString c = NotesyPersona::systemPrompt();
        QVERIFY(c.contains("Notesy"));
        QVERIFY(c.contains("bubbly") && c.contains("energetic") && c.contains("chatty"));
        QVERIFY(c.contains("Star Wars") && c.contains("video games"));
        QVERIFY(c.contains("always say you are an AI"));
        QVERIFY(c.contains("cannot see or change their files"));
        QVERIFY(c.contains("emergency"));
        QVERIFY(c.size() < 3500);                                                        // short: small models follow a short card
        QVERIFY(NotesyPersona::greeting(0) != NotesyPersona::greeting(1));
        QCOMPARE(NotesyPersona::greeting(NotesyPersona::greetingCount()), NotesyPersona::greeting(0));
        QVERIFY(!NotesyPersona::greeting(-3).isEmpty());
    }

    // ---- talking to the engine: only this computer ----
    void streamedAnswersAreReadChunkByChunk()
    {
        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        QByteArray gotRequest;
        connect(&srv, &QTcpServer::newConnection, &srv, [&] {
            QTcpSocket *s = srv.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&gotRequest, s] {
                gotRequest += s->readAll();
                if (!gotRequest.contains("\r\n\r\n") || !gotRequest.contains("}")) return;
                auto chunk = [&](const QByteArray &d) { return QByteArray::number(d.size(), 16) + "\r\n" + d + "\r\n"; };
                s->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\n\r\n");
                s->write(chunk("data: {\"choices\":[{\"delta\":{\"content\":\"Hi\"}}]}\n\ndata: {\"choices\":[{\"delta\":{\"cont"));
                s->flush();
                QTimer::singleShot(30, s, [s, chunk] {
                    s->write(chunk("ent\":\" there!\"}}]}\n\ndata: [DONE]\n\n"));
                    s->write("0\r\n\r\n");
                    s->flush();
                    s->disconnectFromHost();
                });
            });
        });
        LlamaServerBackend b;
        b.attachForTest(srv.serverPort(), "/m/model.gguf");
        QVERIFY(b.running());
        QString text;
        bool done = false;
        connect(&b, &LlmBackend::token, &b, [&](const QString &t) { text += t; });
        connect(&b, &LlmBackend::replyDone, &b, [&] { done = true; });
        b.chat(QJsonArray{QJsonObject{{"role", "user"}, {"content", "hello"}}});
        QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
        QCOMPARE(text, QStringLiteral("Hi there!"));                                     // a word split across two chunks is whole
        QVERIFY(gotRequest.startsWith("POST /v1/chat/completions HTTP/1.1"));
        QVERIFY(gotRequest.contains("Host: 127.0.0.1"));
        QVERIFY(gotRequest.contains("\"stream\":true"));
        QVERIFY(gotRequest.contains("hello"));
    }
    void anEngineThatIsNotThereIsAPlainSentence()
    {
        QTcpServer srv; QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        const quint16 port = srv.serverPort();
        srv.close();                                                                      // nothing listens there now
        LoopbackHttp h;
        QString err; int status = -1; bool done = false;
        h.request(port, "GET", "/health", {}, nullptr, [&](int s, const QString &e) { status = s; err = e; done = true; }, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
        QCOMPARE(status, 0);
        QVERIFY(!err.isEmpty());
    }
    void anErrorAnswerSaysWhy()
    {
        QTcpServer srv; QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        connect(&srv, &QTcpServer::newConnection, &srv, [&] {
            QTcpSocket *s = srv.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [s] {
                s->readAll();
                const QByteArray body = "{\"error\":{\"message\":\"context is full\"}}";
                s->write("HTTP/1.1 400 Bad Request\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->flush(); s->disconnectFromHost();
            });
        });
        LlamaServerBackend b;
        b.attachForTest(srv.serverPort(), "/m/model.gguf");
        QString why; bool failed = false;
        connect(&b, &LlmBackend::replyFailed, &b, [&](const QString &w) { why = w; failed = true; });
        b.chat(QJsonArray{});
        QTRY_VERIFY_WITH_TIMEOUT(failed, 5000);
        QCOMPARE(why, QStringLiteral("context is full"));
    }
    void theEngineIsStartedWithoutAShellAndOnlyOnThisComputer()
    {
        const QStringList a = LlamaServerBackend::arguments("/m/my model.gguf", 43210, 4096);
        QCOMPARE(a, (QStringList{"-m", "/m/my model.gguf", "--host", "127.0.0.1", "--port", "43210", "-c", "4096"}));   // one argument each, even with a space
        // a program that never gets ready: it is started with those words, and the wait ends with a sentence
        const QString script = m_tmp.path() + "/fake-engine.sh";
        QFile f(script); QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\necho \"$@\" > \"" + (m_tmp.path() + "/engine-args.txt").toUtf8() + "\"\nexec sleep 30\n");
        f.close();
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        touch(m_tmp.path() + "/model.gguf", 50);
        LlamaServerBackend b;
        b.setLoadTimeoutMs(1500);
        QSignalSpy failed(&b, &LlmBackend::startFailed);
        b.start(script, m_tmp.path() + "/model.gguf", 2048);
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 8000);
        QVERIFY(failed.first().first().toString().contains("too long"));
        QFile args(m_tmp.path() + "/engine-args.txt"); QVERIFY(args.open(QIODevice::ReadOnly));
        const QString line = QString::fromUtf8(args.readAll());
        QVERIFY(line.contains("--host 127.0.0.1") && line.contains("-c 2048") && line.contains("model.gguf"));
        QVERIFY(!b.running());
    }
    void aProgramThatIsNotThereIsRefused()
    {
        LlamaServerBackend b;
        QSignalSpy failed(&b, &LlmBackend::startFailed);
        b.start("/no/such/engine", "/m.gguf", 2048);
        QCOMPARE(failed.size(), 1);
    }

    // The real engine, when one is given: NOTESY_TEST_ENGINE=/path/to/llama-server NOTESY_TEST_MODEL=/path/to/model.gguf. Skipped otherwise
    // (CI has no engine). Starts it as the app does, waits for the model to load, and streams one real answer.
    void theRealEngineAnswers()
    {
        const QString engine = qEnvironmentVariable("NOTESY_TEST_ENGINE"), model = qEnvironmentVariable("NOTESY_TEST_MODEL");
        if (engine.isEmpty() || model.isEmpty()) QSKIP("set NOTESY_TEST_ENGINE and NOTESY_TEST_MODEL to try the real engine");
        LlamaServerBackend b;
        QSignalSpy ready(&b, &LlmBackend::ready), failed(&b, &LlmBackend::startFailed), done(&b, &LlmBackend::replyDone), bad(&b, &LlmBackend::replyFailed);
        QStringList pieces;
        connect(&b, &LlmBackend::token, this, [&](const QString &t) { pieces << t; });
        b.start(engine, model, 2048);
        QVERIFY2(ready.wait(120000), qPrintable(failed.isEmpty() ? QStringLiteral("not ready") : failed.first().first().toString()));
        QVERIFY(b.running());
        QJsonArray msgs;
        msgs.append(QJsonObject{{"role", "user"}, {"content", "Say hello."}});
        b.chat(msgs);
        QVERIFY2(done.wait(120000), qPrintable(bad.isEmpty() ? QStringLiteral("no answer") : bad.first().first().toString()));
        QVERIFY(!pieces.isEmpty());
        b.stop();
        QVERIFY(!b.running());
    }

    void shePlaysOneLineForAnotherPlaceWithoutTouchingTheSavedChat()
    {
        AppNet net;
        const QString prof = m_tmp.path() + "/profile-quick";
        QDir().mkpath(prof);
        auto *fake = new FakeBackend;
        Notesy n(&net);
        n.setBackend(fake);
        n.setProfileDir(prof);
        QSignalSpy done(&n, &Notesy::quickDone);
        QCOMPARE(n.quick("a song is playing", "   "), 0);                                  // nothing to answer
        const int id = n.quick("a video is playing: \"Casablanca\"; 1942", "who directed this?");
        QVERIFY(id > 0);
        QCOMPARE(n.quick("x", "again"), 0);                                                // one at a time
        QVERIFY(n.busy());
        QTRY_COMPARE(fake->chats, 1);
        QCOMPARE(fake->lastMessages.size(), 2);
        const QString card = fake->lastMessages.first().toObject().value("content").toString();
        QVERIFY(card.contains("Casablanca") && card.contains("ONE short chat line"));
        QCOMPARE(fake->lastMessages.last().toObject().value("content").toString(), QStringLiteral("who directed this?"));
        emit fake->token("great question!! ");
        emit fake->token("i do not know, sorry\nsecond line");
        emit fake->replyDone();
        QCOMPARE(done.size(), 1);
        QCOMPARE(done.first().at(0).toInt(), id);
        QCOMPARE(done.first().at(1).toString(), QStringLiteral("great question!! i do not know, sorry"));   // one line only
        QVERIFY(done.first().at(2).toString().isEmpty());
        QVERIFY(!n.busy());
        QCOMPARE(n.messages().size(), 1);                                                  // her saved chat is just the greeting
        // an engine that fails, and a cancelled one
        const int id2 = n.quick("x", "hello");
        QVERIFY(id2 > 0);
        emit fake->replyFailed("engine fell over");
        QCOMPARE(done.size(), 2);
        QCOMPARE(done.last().at(2).toString(), QStringLiteral("engine fell over"));
        const int id3 = n.quick("x", "hello again");
        QVERIFY(id3 > 0);
        n.cancelQuick();
        QCOMPARE(done.size(), 3);
        QVERIFY(!n.busy());
    }

    // ---- Notesy herself ----
    void shePicksAModelAndChatsAndRemembersTheChat()
    {
        AppNet net;
        const QString prof = m_tmp.path() + "/profile1";
        QDir().mkpath(prof);
        auto *fake = new FakeBackend;
        {
            Notesy n(&net);
            n.setBackend(fake);
            n.setProfileDir(prof);
            QCOMPARE(n.messages().size(), 1);                                             // she says hello first
            QCOMPARE(n.messages().first().toMap().value("role").toString(), QStringLiteral("assistant"));
            QVERIFY(n.models().size() >= 1);
            QVERIFY(!n.modelPath().isEmpty());                                            // one is picked: the biggest that fits
            QCOMPARE(n.state(), QStringLiteral("idle"));
            n.send("   ");                                                                // nothing to say: nothing happens
            QCOMPARE(n.messages().size(), 1);
            n.send("do you like Star Wars?");
            QCOMPARE(n.state(), QStringLiteral("loading"));                               // the engine starts only now
            QCOMPARE(fake->starts, 1);
            QTRY_COMPARE(fake->chats, 1);
            QCOMPARE(n.state(), QStringLiteral("thinking"));
            QCOMPARE(fake->lastMessages.first().toObject().value("role").toString(), QStringLiteral("system"));
            QVERIFY(fake->lastMessages.first().toObject().value("content").toString().contains("Star Wars"));
            QCOMPARE(fake->lastMessages.last().toObject().value("content").toString(), QStringLiteral("do you like Star Wars?"));
            emit fake->token("YES! ");
            emit fake->token("Obi-Wan forever!");
            QCOMPARE(n.messages().last().toMap().value("text").toString(), QStringLiteral("YES! Obi-Wan forever!"));
            QVERIFY(n.messages().last().toMap().value("pending").toBool());
            emit fake->replyDone();
            QCOMPARE(n.state(), QStringLiteral("idle"));
            QVERIFY(!n.messages().last().toMap().value("pending").toBool());
            n.send("and games?");                                                          // the engine is already up: no second start
            QCOMPARE(fake->starts, 1);
            QCOMPARE(fake->chats, 2);
            emit fake->token("Games are my life!");
            emit fake->replyDone();
        }
        // a new session of the same profile: the chat is still there; the file is private to this computer
        QVERIFY(QFile::exists(prof + "/notesy.json"));
        QCOMPARE(QFileInfo(prof + "/notesy.json").permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther), QFileDevice::Permissions());
        Notesy again(&net);
        again.setBackend(new FakeBackend);
        again.setProfileDir(prof);
        QCOMPARE(again.messages().size(), 5);                                              // hello, 2 questions, 2 answers
        QCOMPARE(again.messages().at(1).toMap().value("text").toString(), QStringLiteral("do you like Star Wars?"));
        again.newChat();
        QCOMPARE(again.messages().size(), 1);
    }
    // the chat tools: delete, edit, answer again, reset, and the slash commands that do the same
    void theChatCanBeEditedDeletedRegeneratedAndReset()
    {
        AppNet net;
        const QString prof = m_tmp.path() + "/profile-tools";
        QDir().mkpath(prof);
        auto *fake = new FakeBackend;
        Notesy n(&net);
        n.setBackend(fake);
        n.setProfileDir(prof);
        auto say = [&](const QString &q, const QString &a) {
            n.send(q);
            QTRY_VERIFY(n.state() == QStringLiteral("thinking"));
            emit fake->token(a);
            emit fake->replyDone();
            QCOMPARE(n.state(), QStringLiteral("idle"));
        };
        auto text = [&](int i) { return n.messages().at(i).toMap().value("text").toString(); };
        QVERIFY(!n.regenerate());                                                         // nothing was said yet
        say("one?", "A1");
        say("two?", "A2");
        QCOMPARE(n.messages().size(), 5);                                                // hello, one, A1, two, A2
        // edit in place: her words or yours; nothing is asked of her
        const int chatsBefore = fake->chats;
        QVERIFY(n.editMessage(2, "A1 but better"));
        QCOMPARE(text(2), QStringLiteral("A1 but better"));
        QVERIFY(!n.editMessage(2, "   "));                                                // empty is no edit
        QVERIFY(!n.editMessage(99, "x"));
        QCOMPARE(fake->chats, chatsBefore);
        // delete one message at a time
        QVERIFY(n.deleteMessage(2));
        QCOMPARE(n.messages().size(), 4);
        QCOMPARE(text(2), QStringLiteral("two?"));
        QVERIFY(!n.deleteMessage(-1) && !n.deleteMessage(10));
        // answer again: her last answer goes, and she answers the last thing said
        QVERIFY(n.regenerate());
        QTRY_COMPARE(fake->chats, chatsBefore + 1);
        QCOMPARE(fake->lastMessages.last().toObject().value("content").toString(), QStringLiteral("two?"));
        QVERIFY(n.busy());
        QVERIFY(!n.deleteMessage(1) && !n.regenerate() && !n.editMessage(1, "x"));       // not while she is busy
        emit fake->token("A2 again");
        emit fake->replyDone();
        QCOMPARE(text(n.messages().size() - 1), QStringLiteral("A2 again"));
        // edit what you said and send it again: everything after it is dropped
        QVERIFY(!n.editAndResend(0, "x"));                                                // (only your own messages)
        const int userIdx = n.messages().size() - 2;
        QVERIFY(n.editAndResend(userIdx, "two, said differently?"));
        QTRY_VERIFY(n.state() == QStringLiteral("thinking"));
        QCOMPARE(fake->lastMessages.last().toObject().value("content").toString(), QStringLiteral("two, said differently?"));
        emit fake->token("A2 new");
        emit fake->replyDone();
        QCOMPARE(n.messages().size(), 4);
        // slash commands
        QCOMPARE(n.command("hello there"), QString());                                    // not a command: sent as chat
        QCOMPARE(n.command(" /reset"), QString());                                        // a leading space says "this is chat"
        QVERIFY(n.command("/help").contains("/reset"));
        QVERIFY(n.command("/nonsense").contains("do not know"));
        QCOMPARE(n.messages().size(), 4);
        QVERIFY(n.command("/delete").contains("deleted"));
        QCOMPARE(n.messages().size(), 3);
        QVERIFY(n.command("/retry").contains("again"));
        QTRY_VERIFY(n.state() == QStringLiteral("thinking"));
        QVERIFY(n.command("/reset").contains("wait"));                                    // busy: she finishes first
        emit fake->token("A2 third"); emit fake->replyDone();
        const int stopsBefore = fake->stops;
        QVERIFY(n.command("/reset").contains("wiped"));
        QCOMPARE(n.messages().size(), 1);                                                // only her hello is left
        QVERIFY(fake->stops > stopsBefore);                                               // the engine is stopped: nothing of the talk stays in memory
        QVERIFY(!n.busy());
        // the wipe is saved: a new session starts from her hello
        Notesy again(&net);
        again.setBackend(new FakeBackend);
        again.setProfileDir(prof);
        QCOMPARE(again.messages().size(), 1);
        // deleting everything brings the hello back
        say("x?", "y");
        QVERIFY(n.deleteMessage(2) && n.deleteMessage(1) && n.messages().size() == 1);
        QVERIFY(n.deleteMessage(0));
        QCOMPARE(n.messages().size(), 1);
        QCOMPARE(text(0).isEmpty(), false);
    }

    void aGuestKeepsNothing()
    {
        AppNet net;
        {
            Notesy n(&net);
            auto *fake = new FakeBackend; n.setBackend(fake);
            n.setProfileDir(QString());
            n.send("hi");
            QTRY_COMPARE(fake->chats, 1);
            emit fake->token("hey"); emit fake->replyDone();
        }
        Notesy n2(&net);
        n2.setBackend(new FakeBackend);
        n2.setProfileDir(QString());
        QCOMPARE(n2.messages().size(), 1);
    }
    void problemsAreSaidInASentenceAndNeverLeaveAnEmptyBubble()
    {
        AppNet net;
        Notesy n(&net);
        auto *fake = new FakeBackend; fake->failStart = true; n.setBackend(fake);
        n.setProfileDir(m_tmp.path() + "/profile2");
        n.send("hello?");
        QTRY_VERIFY(!n.busy());
        QCOMPARE(n.error(), QStringLiteral("no memory"));
        QCOMPARE(n.messages().last().toMap().value("role").toString(), QStringLiteral("user"));   // no empty answer bubble left behind
        fake->server.clear();                                                               // no engine program found
        QCOMPARE(n.state(), QStringLiteral("noengine"));
        n.send("hello?");
        QVERIFY(n.error().contains("llama-server"));
    }
    void aModelThatOnlyWritesBlankSpaceIsStoppedAndTheBubbleStaysTidy()
    {
        // a pure helper first: no blank start, at most one blank line, and a long run of blank space is "runaway"
        bool run = true; int blank = 0;
        QCOMPARE(hop::NotesyPersona::appendReplyPiece({}, "\n\n  Hi", &blank, &run), QStringLiteral("Hi"));
        QVERIFY(!run);
        QCOMPARE(hop::NotesyPersona::appendReplyPiece("Hi", "\n\n\n\n\nthere", &blank, &run), QStringLiteral("Hi\n\nthere"));
        QCOMPARE(hop::NotesyPersona::tidyReply("\n\nHello\n\n\n\n\nbye \n\n"), QStringLiteral("Hello\n\nbye"));
        blank = 0;
        hop::NotesyPersona::appendReplyPiece("Hi", QString(40, QLatin1Char('\n')), &blank, &run);
        QVERIFY(run);

        // and the whole flow: the answer ends at the runaway, keeps what was said, and is not shown as an error
        AppNet net;
        Notesy n(&net);
        auto *fake = new FakeBackend; n.setBackend(fake);
        n.setProfileDir(m_tmp.path() + "/profile-runaway");
        n.send("hello");
        QTRY_COMPARE(fake->chats, 1);
        emit fake->token("Hello there!");
        for (int i = 0; i < 12; ++i) emit fake->token("\n\n\n\n");
        QCOMPARE(fake->cancels, 1);
        QVERIFY(!n.busy());
        QCOMPARE(n.messages().last().toMap().value("text").toString(), QStringLiteral("Hello there!"));
        QVERIFY(n.error().isEmpty());
    }

    void stoppingKeepsWhatSheSaid()
    {
        AppNet net;
        Notesy n(&net);
        auto *fake = new FakeBackend; n.setBackend(fake);
        n.setProfileDir(m_tmp.path() + "/profile3");
        n.send("tell me a story");
        QTRY_COMPARE(fake->chats, 1);
        emit fake->token("Once upon");
        n.stopReply();
        QVERIFY(!n.busy());
        QCOMPARE(n.messages().last().toMap().value("text").toString(), QStringLiteral("Once upon"));
        QVERIFY(!n.messages().last().toMap().value("pending").toBool());
    }
    void foldersAndTheEngineArePickedByThePerson()
    {
        AppNet net;
        Notesy n(&net);
        auto *fake = new FakeBackend; n.setBackend(fake);
        n.setProfileDir(m_tmp.path() + "/profile4");
        const QString extra = m_tmp.path() + "/extra";
        touch(extra + "/Tiny.gguf", 20);
        QVERIFY(!n.addFolder(extra + "/nope").isEmpty());
        QVERIFY(n.addFolder(QUrl::fromLocalFile(extra).toString()).isEmpty());             // a folder dialog's address works
        QVERIFY(!n.addFolder(extra).isEmpty());                                              // already there
        QVERIFY(n.folders().contains(extra));
        bool found = false;
        for (const QVariant &m : n.models()) if (m.toMap().value("file").toString() == "Tiny.gguf") found = true;
        QVERIFY(found);
        QVERIFY(n.chooseModel(extra + "/Tiny.gguf").isEmpty());
        QCOMPARE(n.modelName(), QStringLiteral("Tiny"));
        QVERIFY(!n.chooseModel(m_tmp.path() + "/model.gguf.txt").isEmpty());
        n.removeFolder(extra);
        QVERIFY(QFileInfo(extra + "/Tiny.gguf").exists());                                   // only the list entry goes
        QVERIFY(!n.setEnginePath("/no/engine").isEmpty());
        // a model in somebody else's folder is never deleted
        QVERIFY(!n.removeModel(extra + "/Tiny.gguf").isEmpty());
        QVERIFY(QFileInfo(extra + "/Tiny.gguf").exists());
        QVERIFY(!n.removeModel(NotesyModels::dormsDir() + "/Llama-3.2-3B-Instruct-Q4_K_M.gguf").isEmpty());
    }

    // ---- downloads, through the gateway ----
    void aDownloadComesInSlicesAndIsKeptWhole()
    {
        AppNet net;
        auto tp = std::make_unique<BlobTransport>();
        BlobTransport *t = tp.get();
        t->blob = QByteArray(Notesy::kSlice * 2 + 12345, 'q');
        net.setTransport(std::move(tp));
        Notesy n(&net);
        n.setBackend(new FakeBackend);
        n.setProfileDir(m_tmp.path() + "/profile5");
        const QString url = "https://huggingface.co/someone/repo/resolve/main/Test-Q4.gguf";
        QVERIFY2(n.downloadUrl(url, "Test-Q4.gguf").contains("allow Notesy"), "needs the person's yes first");
        net.setAllowed("ai", true);
        QVERIFY(!n.downloadUrl("http://huggingface.co/x.gguf", "x.gguf").isEmpty());          // https only
        QVERIFY(!n.downloadUrl("https://evil.example/x.gguf", "x.gguf").isEmpty());           // only the declared sites
        QVERIFY(!n.downloadUrl(url, "../x.gguf").isEmpty());
        // a model Dorms already holds is not fetched twice
        QVERIFY(n.downloadUrl("https://huggingface.co/bartowski/Llama-3.2-3B-Instruct-GGUF/resolve/main/Llama-3.2-3B-Instruct-Q4_K_M.gguf", "Llama-3.2-3B-Instruct-Q4_K_M.gguf").contains("already have"));
        // the destination: the Dorms folder exists here, so that is where it goes
        QCOMPARE(n.downloadFolder(), NotesyModels::dormsDir());
        QVERIFY(n.downloadUrl(url, "Test-Q4.gguf").isEmpty());
        QVERIFY(!n.downloadUrl(url, "Other.gguf").isEmpty());                                 // one at a time
        QTRY_COMPARE_WITH_TIMEOUT(n.download().value("state").toString(), QStringLiteral("done"), 10000);
        QCOMPARE(t->calls, 3);                                                                // three slices
        QCOMPARE(QFileInfo(NotesyModels::dormsDir() + "/Test-Q4.gguf").size(), qint64(t->blob.size()));
        QVERIFY(!QFileInfo(NotesyModels::dormsDir() + "/Test-Q4.gguf.part").exists());
        QVERIFY(!net.isOpen("ai"));                                                           // the gateway is closed again
        for (const QString &h : std::as_const(t->hosts)) QCOMPARE(h, QStringLiteral("huggingface.co"));
        QFile::remove(NotesyModels::dormsDir() + "/Test-Q4.gguf");
    }
    void aStoppedDownloadCarriesOnFromItsPart()
    {
        AppNet net;
        auto tp = std::make_unique<BlobTransport>();
        BlobTransport *t = tp.get();
        t->blob = QByteArray(Notesy::kSlice + 500, 'z');
        net.setTransport(std::move(tp));
        net.setAllowed("ai", true);
        Notesy n(&net);
        n.setBackend(new FakeBackend);
        n.setProfileDir(m_tmp.path() + "/profile6");
        const QString url = "https://archive.org/download/some-item/Carry.gguf";
        const QString part = NotesyModels::dormsDir() + "/Carry.gguf.part";
        touch(part, Notesy::kSlice);                                                          // the first slice is already there (the bytes are x, the rest z)
        QVERIFY(n.downloadUrl(url, "Carry.gguf").isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(n.download().value("state").toString(), QStringLiteral("done"), 10000);
        QCOMPARE(t->calls, 1);                                                                // only the missing 500 bytes were fetched
        QCOMPARE(QFileInfo(NotesyModels::dormsDir() + "/Carry.gguf").size(), qint64(t->blob.size()));
        QFile::remove(NotesyModels::dormsDir() + "/Carry.gguf");
    }
    void cancellingSaysSoAndKeepsTheProgress()
    {
        AppNet net;
        auto tp = std::make_unique<BlobTransport>();
        tp->blob = QByteArray(Notesy::kSlice * 3, 'c');
        net.setTransport(std::move(tp));
        net.setAllowed("ai", true);
        Notesy n(&net);
        n.setBackend(new FakeBackend);
        n.setProfileDir(m_tmp.path() + "/profile7");
        QVERIFY(n.downloadUrl("https://huggingface.co/a/b/resolve/main/Cancel.gguf", "Cancel.gguf").isEmpty());
        n.cancelDownload();
        QCOMPARE(n.download().value("state").toString(), QStringLiteral("failed"));
        QVERIFY(n.download().value("error").toString().contains("carry on"));
        QVERIFY(!net.isOpen("ai"));
        QTest::qWait(100);
        QFile::remove(NotesyModels::dormsDir() + "/Cancel.gguf.part");
    }
    void theGatewayDeclaresOnlyTheModelSites()
    {
        QCOMPARE(AppNet::hostsFor("ai"), (QStringList{"huggingface.co", "archive.org"}));
        QVERIFY(AppNet::urlAllowed("ai", QUrl("https://cas-bridge.xethub.hf.co/x"), nullptr));      // where Hugging Face sends the file
        QVERIFY(!AppNet::urlAllowed("ai", QUrl("https://nothf.co/x"), nullptr));
        QVERIFY(!AppNet::urlAllowed("ai", QUrl("https://huggingface.co.evil.com/x"), nullptr));
        QVERIFY(!AppNet::mayAuthorize("ai"));
    }
};

QTEST_MAIN(TestNotesy)
#include "test_notesy.moc"
