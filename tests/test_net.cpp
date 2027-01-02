// SPDX-License-Identifier: LicenseRef-REE-2.0
// The gateway that apps reach the internet through, and the Kick app's data side, answered from fixtures (no real network).
#include "apps/AppHealth.h"
#include "apps/AppHealth.h"
#include "apps/Hls.h"
#include "apps/CoreClient.h"
#include "emu/CoreCatalog.h"
#include "emu/CoreInstall.h"
#include "zip_fixture.h"
#include "apps/ArchiveClient.h"
#include "apps/RecompClient.h"
#include "apps/RecompInstall.h"
#include "apps/RecompSaves.h"
#include "apps/RecompAdopt.h"
#include "apps/GridDbClient.h"
#include "apps/DeviantArtClient.h"
#include "apps/LundukeClient.h"
#include "core/Speech.h"
#include "apps/KickClient.h"
#include "apps/StreamDock.h"
#include "apps/OfflineDownloads.h"
#include "apps/OfflineStore.h"
#include "apps/WebpDecode.h"
#include "net/AppNet.h"

#include <QBuffer>
#include <QDirIterator>
#include <QImage>
#include <QNetworkProxyFactory>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QDateTime>
#include <QTimeZone>
#include <QElapsedTimer>
#include <QtTest>

#include <zlib.h>

using namespace hop;

namespace {


// Answers from a function, a moment later (like a real reply), and remembers what was asked.
class FakeTransport : public NetTransport {
public:
    std::function<NetReply(const QUrl &)> handler;
    QList<QUrl> asked;
    QList<QByteArray> agents;
    int aborted = 0;
    int delayMs = 0;
    NetLimits lastLimits;
    QList<NetLimits> limitsAsked;
    void get(const QUrl &url, const QByteArray &ua, const QByteArray &, NetLimits limits, Done done) override
    {
        lastLimits = limits;
        limitsAsked << limits;
        asked << url;
        agents << ua;
        NetReply r = handler ? handler(url) : NetReply{};
        QTimer::singleShot(delayMs, this, [done, r] { done(r); });
    }
    void abortAll() override { ++aborted; }
};

NetReply ok(const QByteArray &json) { NetReply r; r.status = 200; r.body = json; return r; }

QString firstSlug(const KickClient &k) { const QVariantList l = k.streams(); return l.isEmpty() ? QString() : l.first().toMap().value("slug").toString(); }

QByteArray streamsJson(const QStringList &slugs, const QString &next, int viewersFrom = 5000, const QStringList &mature = {})
{
    QJsonArray a;
    int v = viewersFrom;
    for (const QString &s : slugs) {
        a.append(QJsonObject{{"id", 1}, {"title", "title of " + s}, {"viewer_count", v}, {"show_view_count", true},
                             {"thumbnail", QJsonObject{{"src", "https://images.kick.com/video_thumbnails/x/" + s + "/720.webp"}}},
                             {"channel", QJsonObject{{"id", 7}, {"slug", s}, {"username", s.toUpper()}, {"profile_pic", "https://files.kick.com/images/user/" + s + ".webp"}}},
                             {"category", QJsonObject{{"id", 15}, {"name", "Just Chatting"}, {"slug", "just-chatting"}}},
                             {"language", "en"}, {"is_mature", mature.contains(s)}});
        v -= 100;
    }
    return QJsonDocument(QJsonObject{{"data", QJsonObject{{"livestreams", a}, {"pagination", QJsonObject{{"next_cursor", next}}}}}, {"message", "Success"}}).toJson();
}

QByteArray channelJson(const QString &slug, bool live, bool mature = false)
{
    QJsonObject o{{"id", 3}, {"slug", slug}, {"playback_url", "https://playback.live-video.net/x.m3u8"}, {"followers_count", 12},
                  {"user", QJsonObject{{"username", slug}, {"profile_pic", "https://files.kick.com/p.webp"}}},
                  {"chatroom", QJsonObject{{"id", 668}}}};
    o["livestream"] = live ? QJsonValue(QJsonObject{{"session_title", "a title"}, {"viewer_count", 1234}, {"is_mature", mature},
                                                    {"thumbnail", QJsonObject{{"url", "https://stream.kick.com/thumbnails/x.jpg"}}},
                                                    {"categories", QJsonArray{QJsonObject{{"name", "Music"}}}}}) : QJsonValue();
    return QJsonDocument(o).toJson();
}

// A DeviantArt RSS feed like the real one: items with a title, artist, page, rating, a picture and thumbnails (made-up artists and pictures)
struct DaItem { QString title, artist, rating = "nonadult", desc = "a drawing", keywords; QString license; };
QByteArray daRss(const QList<DaItem> &items, const QString &next = {})
{
    QString x = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<rss version=\"2.0\" xmlns:media=\"http://search.yahoo.com/mrss/\" xmlns:atom=\"http://www.w3.org/2005/Atom\" xmlns:creativeCommons=\"http://backend.userland.com/creativeCommonsRssModule\">\n<channel><title>DeviantArt</title>";
    if (!next.isEmpty()) x += "<atom:link rel=\"next\" href=\"" + next + "\"/>";
    for (const DaItem &i : items) {
        const QString slug = i.title.toLower().replace(' ', '-');
        x += "<item><title>" + i.title + "</title><link>https://www.deviantart.com/" + i.artist + "/art/" + slug + "-1</link><guid isPermaLink=\"true\">https://www.deviantart.com/" + i.artist + "/art/" + slug + "-1</guid>"
             "<pubDate>Thu, 08 Oct 2026 02:54:21 PDT</pubDate><media:title type=\"plain\">" + i.title + "</media:title><media:keywords>" + i.keywords + "</media:keywords>"
             "<media:rating>" + i.rating + "</media:rating><media:credit role=\"author\" scheme=\"urn:ebu\">" + i.artist + "</media:credit>"
             "<media:credit role=\"author\" scheme=\"urn:ebu\">https://a.deviantart.net/avatars/x/y/" + i.artist + ".jpg</media:credit><media:copyright url=\"https://www.deviantart.com/" + i.artist + "\">Copyright 2026 " + i.artist + "</media:copyright>"
             "<media:description type=\"html\">&lt;p&gt;" + i.desc + "&lt;/p&gt;</media:description>"
             + (i.license.isEmpty() ? QString() : "<creativeCommons:license>" + i.license + "</creativeCommons:license>") +
             "<media:content url=\"https://images-wixmp-abc123.wixmp.com/f/1/" + slug + ".jpg?token=t\" medium=\"image\"/>"
             "<media:thumbnail url=\"https://images-wixmp-abc123.wixmp.com/f/1/" + slug + "-150.jpg\" width=\"150\" height=\"100\"/>"
             "<media:thumbnail url=\"https://images-wixmp-abc123.wixmp.com/f/1/" + slug + "-300.jpg\" width=\"300\" height=\"200\"/>"
             "<media:thumbnail url=\"https://images-wixmp-abc123.wixmp.com/f/1/" + slug + "-828.jpg\" width=\"828\" height=\"552\"/></item>\n";
    }
    return (x + "</channel></rss>").toUtf8();
}

// Internet Archive answers like the real ones (made-up items)
QByteArray iaSearch(const QList<QPair<QString, QString>> &idKind, int total = -1)
{
    QJsonArray docs;
    for (const auto &p : idKind)
        docs.append(QJsonObject{{"identifier", p.first}, {"title", "Title of " + p.first}, {"creator", "Someone"}, {"mediatype", p.second}, {"year", "1975"}, {"downloads", 42}});
    return QJsonDocument(QJsonObject{{"response", QJsonObject{{"numFound", total < 0 ? int(idKind.size()) : total}, {"start", 0}, {"docs", docs}}}}).toJson();
}
QJsonObject iaFile(const QString &name, const QString &format, const QString &title = {}, const QString &track = {}, const QString &length = {})
{
    QJsonObject o{{"name", name}, {"format", format}};
    if (!title.isEmpty()) o["title"] = title;
    if (!track.isEmpty()) o["track"] = track;
    if (!length.isEmpty()) o["length"] = length;
    return o;
}
QByteArray iaMeta(const QString &kind, const QJsonArray &files, const QJsonObject &extra = {})
{
    QJsonObject m{{"identifier", "x"}, {"title", "A Title"}, {"creator", "An Author"}, {"mediatype", kind}, {"description", "<p>About &amp; more</p><br/>second line"}, {"year", "1975"}};
    for (auto it = extra.begin(); it != extra.end(); ++it) m[it.key()] = it.value();
    return QJsonDocument(QJsonObject{{"metadata", m}, {"files", files}}).toJson();
}
// a tiny stored-only zip with an EPUB inside (one chapter)
QByteArray tinyEpub()
{
    auto put16 = [](QByteArray &b, quint16 v) { b.append(char(v & 0xff)); b.append(char(v >> 8)); };
    auto put32 = [&](QByteArray &b, quint32 v) { put16(b, quint16(v & 0xffff)); put16(b, quint16(v >> 16)); };
    struct E { QString n; QByteArray d; };
    const QList<E> es = {{"mimetype", "application/epub+zip"},
        {"META-INF/container.xml", "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\"><rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>"},
        {"OEBPS/content.opf", "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\"><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Tiny Book</dc:title><dc:creator>Ann Author</dc:creator></metadata><manifest><item id=\"c1\" href=\"c1.xhtml\" media-type=\"application/xhtml+xml\"/></manifest><spine><itemref idref=\"c1\"/></spine></package>"},
        {"OEBPS/c1.xhtml", "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body><h1>Chapter One</h1><p>It was a bright cold day.</p></body></html>"}};
    QByteArray out, central;
    for (const E &e : es) {
        const QByteArray name = e.n.toUtf8();
        const quint32 crc = quint32(qChecksum(QByteArrayView(e.d), Qt::ChecksumIso3309));   // (not verified by the reader)
        const quint32 off = quint32(out.size());
        put32(out, 0x04034b50); put16(out, 20); put16(out, 0); put16(out, 0); put16(out, 0); put16(out, 0); put32(out, crc);
        put32(out, quint32(e.d.size())); put32(out, quint32(e.d.size())); put16(out, quint16(name.size())); put16(out, 0); out += name; out += e.d;
        put32(central, 0x02014b50); put16(central, 20); put16(central, 20); put16(central, 0); put16(central, 0); put16(central, 0); put16(central, 0); put32(central, crc);
        put32(central, quint32(e.d.size())); put32(central, quint32(e.d.size())); put16(central, quint16(name.size())); put16(central, 0); put16(central, 0); put16(central, 0); put16(central, 0); put32(central, 0); put32(central, off);
        central += name;
    }
    const quint32 cd = quint32(out.size());
    out += central;
    put32(out, 0x06054b50); put16(out, 0); put16(out, 0); put16(out, quint16(es.size())); put16(out, quint16(es.size())); put32(out, quint32(central.size())); put32(out, cd); put16(out, 0);
    return out;
}

} // namespace

class TestNet : public QObject {
    Q_OBJECT
    AppNet net;
    FakeTransport *ft = nullptr;
    void fresh()
    {
        auto t = std::make_unique<FakeTransport>();
        ft = t.get();
        net.setTransport(std::move(t));
        net.setAllowed("kick", true);
        net.open("kick");
    }
private slots:
    void init() { net.close("kick"); net.setAllowed("kick", false); net.close("recomps"); net.setAllowed("recomps", false); }

    void addressRules()
    {
        QString why;
        QVERIFY(AppNet::urlAllowed("kick", QUrl("https://kick.com/api/v2/channels/x"), &why));
        QVERIFY(AppNet::urlAllowed("kick", QUrl("https://web.kick.com/api/v1/livestreams?limit=1"), &why));
        QVERIFY(AppNet::urlAllowed("kick", QUrl("https://images.kick.com/a.webp"), &why));
        QVERIFY(AppNet::urlAllowed("kick", QUrl("https://stream.kick.com/thumbnails/x.jpg"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("http://kick.com/"), &why));                 // not secure
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://kick.com:8443/"), &why));           // not the standard port
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://user:pw@kick.com/"), &why));        // a user name
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://evil.example/"), &why));            // another site
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://kick.com.evil.example/"), &why));   // look-alike
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://notkick.com/"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("file:///etc/passwd"), &why));
        // the video host family (live streams' playlists and pieces), and nothing that only looks like it
        QVERIFY(AppNet::urlAllowed("kick", QUrl("https://fa72.us-west-2.playback.live-video.net/api/video/v1/x.m3u8?token=1"), &why));
        QVERIFY(AppNet::urlAllowed("kick", QUrl("https://live-video.net/x"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("http://a.live-video.net/x"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://live-video.net.evil.example/x"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://evillive-video.net/x"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://a.live-video.net:8443/x"), &why));
        QVERIFY(!AppNet::urlAllowed("someapp", QUrl("https://kick.com/"), &why));             // an app with no declared sites
    }

    void nothingGoesOutUnlessAllowedAndOpen()
    {
        auto t = std::make_unique<FakeTransport>();
        ft = t.get();
        net.setTransport(std::move(t));
        ft->handler = [](const QUrl &) { return ok("{}"); };
        QString err;
        net.get("kick", QUrl("https://kick.com/x"), [&](NetReply r) { err = r.error; });   // not allowed, not open
        QVERIFY(err.contains("not allowed"));
        net.setAllowed("kick", true);
        err.clear();
        net.get("kick", QUrl("https://kick.com/x"), [&](NetReply r) { err = r.error; });   // allowed, not open
        QVERIFY(err.contains("not open"));
        net.open("kick");
        err = "unset";
        net.get("kick", QUrl("https://evil.example/x"), [&](NetReply r) { err = r.error; });
        QVERIFY(err.contains("not one of the sites"));
        QCOMPARE(ft->asked.size(), 0);                                                      // nothing was sent in any of these cases
        bool got = false;
        net.get("kick", QUrl("https://kick.com/x"), [&](NetReply r) { got = r.error.isEmpty(); });
        QTRY_VERIFY(got);
        QCOMPARE(ft->asked.size(), 1);
        QCOMPARE(ft->agents.first(), QByteArray("Mozilla/5.0"));                            // a generic user agent, nothing about Hop-tunes
        QCOMPARE(net.contacted("kick"), QStringList{"kick.com"});
        net.setAllowed("kick", false);                                                       // taking the permission back closes it
        QVERIFY(!net.isOpen("kick"));
        QVERIFY(net.contacted("kick").isEmpty());
    }

    void redirectsStayOnTheList()
    {
        fresh();
        ft->handler = [](const QUrl &u) {
            NetReply r;
            if (u.path() == "/a") { r.status = 302; r.location = QUrl("https://images.kick.com/b"); return r; }          // fine
            if (u.path() == "/c") { r.status = 302; r.location = QUrl("https://evil.example/steal"); return r; }         // refused
            if (u.path() == "/d") { r.status = 301; r.location = QUrl("http://kick.com/e"); return r; }                  // downgrade refused
            if (u.path() == "/loop") { r.status = 302; r.location = QUrl("https://kick.com/loop"); return r; }           // too many
            return ok("fine");
        };
        QString e1, e2, e3, e4; QByteArray b1;
        net.get("kick", QUrl("https://kick.com/a"), [&](NetReply r) { e1 = r.error; b1 = r.body; });
        net.get("kick", QUrl("https://kick.com/c"), [&](NetReply r) { e2 = r.error.isEmpty() ? "none" : r.error; });
        net.get("kick", QUrl("https://kick.com/d"), [&](NetReply r) { e3 = r.error.isEmpty() ? "none" : r.error; });
        net.get("kick", QUrl("https://kick.com/loop"), [&](NetReply r) { e4 = r.error.isEmpty() ? "none" : r.error; });
        QTRY_VERIFY(!e2.isEmpty() && !e3.isEmpty() && !e4.isEmpty() && !b1.isEmpty());
        QVERIFY(e1.isEmpty()); QCOMPARE(b1, QByteArray("fine"));
        QVERIFY(e2.contains("redirect refused")); QVERIFY(e3.contains("redirect refused")); QVERIFY(e4.contains("too many"));
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("kick", u), qPrintable(u.toString()));   // nothing off the list was ever asked
    }

    void closingDropsLateAnswers()
    {
        fresh();
        ft->handler = [](const QUrl &) { return ok("late"); };
        bool delivered = false;
        net.get("kick", QUrl("https://kick.com/x"), [&](NetReply) { delivered = true; });
        net.close("kick");                                                                  // before the answer arrives
        QTest::qWait(50);
        QVERIFY(!delivered);
        QVERIFY(ft->aborted >= 1);
    }

    void onlyTheGatewayTouchesTheNetwork()
    {
        // No other code in Hop-tunes opens a connection: the words for it appear only in src/net and src/apps.
        const QStringList words = {"QNetworkAccessManager", "QNetworkRequest", "QNetworkReply", "QTcpSocket", "QSslSocket", "QUdpSocket",
                                   "QWebSocket", "QtNetwork", "XMLHttpRequest", "QHttpServer", "QLocalSocket", "WebSocket {", "WebView"};
        const QString root = QStringLiteral(HOPTUNES_SOURCE_DIR) + "/src";
        int scanned = 0;
        QDirIterator it(root, {"*.cpp", "*.h", "*.qml", "*.js"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            const QString rel = path.mid(root.size() + 1);
            if (rel.startsWith("net/") || rel.startsWith("apps/")) continue;
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QString body = QString::fromUtf8(f.readAll());
            ++scanned;
            for (const QString &w : words) QVERIFY2(!body.contains(w), qPrintable(rel + " uses " + w));
        }
        QVERIFY(scanned > 50);
    }

    // ---- the Kick app's data ----

    void readsTheLiveListAndLeavesOutBlockedAndAdultStreams()
    {
        fresh();
        KickClient k(&net);
        ft->handler = [](const QUrl &u) {
            if (u.host() == "web.kick.com") return ok(streamsJson({"alpha", "bravo", "charlie", "delta"}, "CUR2", 9000, {"charlie"}));
            return ok("{\"data\":[]}");
        };
        k.open();
        QTRY_COMPARE(k.streams().size(), 3);                                       // charlie is 18+ and hidden by default
        QCOMPARE(k.streams().first().toMap().value("slug").toString(), QString("alpha"));
        QCOMPARE(k.streams().first().toMap().value("viewersText").toString(), QString("9.0k"));
        QVERIFY(k.hasMore());
        QVERIFY(k.streams().first().toMap().value("thumb").toString().startsWith("https://images.kick.com/"));
        k.setShowMature(true);
        QCOMPARE(k.streams().size(), 4);
        k.setShowMature(false);
        QVERIFY(k.block("Bravo"));                                                 // blocking hides it at once, without asking Kick again
        const int asked = ft->asked.size();
        QCOMPARE(k.streams().size(), 2);
        QCOMPARE(ft->asked.size(), asked);
        QVERIFY(k.isBlocked("bravo"));
        k.unblock("bravo");
        QCOMPARE(k.streams().size(), 3);
        // the request carried the page size, the sort and nothing else about the person
        const QUrl first = ft->asked.at(1);
        QVERIFY(first.toString().contains("limit=36") && first.toString().contains("sort=viewer_count_desc"));
        QVERIFY(!first.toString().contains("after="));
    }

    void healthLightRulesAreGreenYellowRed()
    {
        auto reply = [](int status) { NetReply r; r.status = status; return r; };
        QCOMPARE(KickClient::classifyHealth(reply(200), 100), 0);
        QCOMPARE(KickClient::classifyHealth(reply(404), 100), 0);          // kick answered, even if only to say no
        QCOMPARE(KickClient::classifyHealth(reply(200), 6000), 1);         // very slow
        QCOMPARE(KickClient::classifyHealth(reply(429), 100), 1);          // refusing for now
        QCOMPARE(KickClient::classifyHealth(reply(403), 100), 1);
        QCOMPARE(KickClient::classifyHealth(reply(503), 100), 2);
        QCOMPARE(KickClient::classifyHealth(reply(0), 100), 2);            // nothing came back
        QCOMPARE(KickClient::healthFrom({}), QString());
        QCOMPARE(KickClient::healthFrom({0}), QString("good"));
        QCOMPARE(KickClient::healthFrom({0, 0, 0}), QString("good"));
        QCOMPARE(KickClient::healthFrom({0, 1, 0}), QString("slow"));
        QCOMPARE(KickClient::healthFrom({2}), QString("slow"));            // one failure is only yellow
        QCOMPARE(KickClient::healthFrom({2, 2}), QString("slow"));
        QCOMPARE(KickClient::healthFrom({2, 2, 2}), QString("down"));
        QCOMPARE(KickClient::healthFrom({2, 2, 0}), QString("slow"));      // the first good answer after red is already yellow
    }

    void healthLightGoesYellowThenRedThenPicksTheListUpAgain()
    {
        fresh();
        KickClient k(&net);
        k.setHealthInterval(100);
        int mode = 0;                                                       // 0 all fine, 1 the list server fails, 2 everything fails
        ft->handler = [&mode](const QUrl &u) {
            NetReply bad; bad.status = 503; bad.error = QStringLiteral("the site answered 503");
            if (mode == 2 || (mode == 1 && u.host() == "web.kick.com")) return bad;
            if (u.host() == "web.kick.com") return ok(streamsJson({"alpha", "bravo"}, "", 9000, {}));
            return ok("{\"data\":[]}");
        };
        auto realListAsks = [this] { int n = 0; for (const QUrl &u : ft->asked) if (u.host() == "web.kick.com" && u.toString().contains("limit=36")) ++n; return n; };
        auto realAsks = [this] { int n = 0; for (const QUrl &u : ft->asked) { const bool probe = (u.host() == "web.kick.com" && u.toString().contains("limit=1")) || u.path() == "/api/v2/channels/gamehopper"; if (!probe) ++n; } return n; };
        QSignalSpy changed(&k, &KickClient::healthChanged);
        QCOMPARE(k.health(), QString());
        k.open();
        QTRY_COMPARE(k.health(), QString("good"));                          // the first list already says so
        QTRY_COMPARE(k.streams().size(), 2);
        QCOMPARE(k.healthText(), QString("kick is up"));
        // part of kick fails: yellow, and things still work
        mode = 1;
        QTRY_COMPARE_WITH_TIMEOUT(k.health(), QString("slow"), 5000);
        QVERIFY(k.error().isEmpty() || !k.error().contains("looks down"));
        // everything fails: red, nothing new is loaded, and what was on screen stays
        mode = 2;
        QTRY_COMPARE_WITH_TIMEOUT(k.health(), QString("down"), 5000);
        QVERIFY(k.error().contains("looks down"));
        QVERIFY(!k.loading());
        const int before = realAsks();
        k.refresh(); k.loadMore(); k.openChannel(QStringLiteral("alpha"));
        QTest::qWait(60);
        QCOMPARE(realAsks(), before);                                       // not one real request while it is red (only the health checks)
        QCOMPARE(k.streams().size(), 2);
        // it keeps checking, and when kick answers again it refreshes the list by itself
        const int listsBefore = realListAsks();
        mode = 0;
        QTRY_VERIFY_WITH_TIMEOUT(k.health() != QString("down"), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(realListAsks() > listsBefore, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(k.health(), QString("good"), 5000);
        QTRY_COMPARE(k.streams().size(), 2);
        QVERIFY(!k.error().contains("looks down"));
        QVERIFY(changed.size() >= 4);
        // closing the app stops the checking and clears the light
        k.close();
        QCOMPARE(k.health(), QString());
        const int asked = ft->asked.size();
        QTest::qWait(300);
        QCOMPARE(ft->asked.size(), asked);
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("kick", u), qPrintable(u.toString()));
    }

    void showMoreAsksForTheNextPageOnlyWhenAsked()
    {
        fresh();
        KickClient k(&net);
        ft->handler = [](const QUrl &u) {
            if (u.host() != "web.kick.com") return ok("{\"data\":[]}");
            if (u.query().contains("after=CUR2")) return ok(streamsJson({"echo", "foxtrot"}, "", 4000));
            return ok(streamsJson({"alpha", "bravo"}, "CUR2"));
        };
        k.open();
        QTRY_COMPARE(k.streams().size(), 2);
        QTest::qWait(300);
        int listCalls = 0; for (const QUrl &u : ft->asked) if (u.host() == "web.kick.com") ++listCalls;
        QCOMPARE(listCalls, 1);                                                    // nothing loaded the next page by itself
        k.loadMore();
        QTRY_COMPARE(k.streams().size(), 4);
        QVERIFY(!k.hasMore());
        QVERIFY(ft->asked.last().toString().contains("after=CUR2"));
    }

    void aPageOfBlockedStreamsDoesNotLookLikeADeadEnd()
    {
        fresh();
        KickClient k(&net);
        k.setListsJson(QJsonObject{{"blocked", QJsonArray{"alpha", "bravo"}}});
        ft->handler = [](const QUrl &u) {
            if (u.host() != "web.kick.com") return ok("{\"data\":[]}");
            if (u.query().contains("after=P2")) return ok(streamsJson({"golf"}, ""));
            return ok(streamsJson({"alpha", "bravo"}, "P2"));
        };
        k.open();
        QTRY_COMPARE(k.streams().size(), 1);                                       // the first page was all blocked: the next one came in
        QCOMPARE(k.streams().first().toMap().value("slug").toString(), QString("golf"));
    }

    void followBlockAndTheirStorage()
    {
        KickClient k(&net);
        QSignalSpy edited(&k, &KickClient::listsEdited);
        QCOMPARE(KickClient::normalize("https://kick.com/Some_Name?x=1"), QString("some_name"));
        QCOMPARE(KickClient::normalize("www.kick.com/abc/videos"), QString("abc"));
        QCOMPARE(KickClient::normalize("@Zed"), QString("zed"));
        QVERIFY(KickClient::normalize("not a name!").isEmpty());
        QVERIFY(KickClient::normalize("https://evil.example/abc").isEmpty());
        QVERIFY(k.follow("https://kick.com/NightOwl")); QVERIFY(!k.follow("nightowl"));
        QVERIFY(k.block("loudone")); QVERIFY(!k.block("loudone"));
        QVERIFY(k.isFollowing("nightowl")); QVERIFY(k.isBlocked("loudone"));
        QVERIFY(k.follow("loudone"));                                              // following someone lifts the block
        QVERIFY(!k.isBlocked("loudone"));
        QVERIFY(k.block("loudone"));                                               // and blocking unfollows
        QVERIFY(!k.isFollowing("loudone"));
        QVERIFY(edited.size() >= 4);
        const QJsonObject saved = k.listsJson();
        KickClient other(&net);
        other.setListsJson(saved);                                                 // comes back with the profile
        QCOMPARE(other.listsJson(), saved);
        QCOMPARE(other.blocked(), QStringList{"loudone"});
        QCOMPARE(other.following().size(), 1);
        other.setListsJson(QJsonObject{{"following", QJsonArray{"a", "b!", 5, "a"}}, {"blocked", QJsonArray{"a"}}});   // junk in the file is ignored
        QCOMPARE(other.following().size(), 0);                                     // "a" is blocked, "b!" is not a name
        QCOMPARE(other.blocked(), QStringList{"a"});
    }

    void followingShowsLiveDotsOnlyWhenAsked()
    {
        fresh();
        KickClient k(&net);
        k.follow("liveone"); k.follow("quiet");
        ft->handler = [](const QUrl &u) {
            if (u.host() == "kick.com" && u.path().endsWith("/liveone")) return ok(channelJson("liveone", true));
            if (u.host() == "kick.com" && u.path().endsWith("/quiet")) return ok(channelJson("quiet", false));
            return ok(streamsJson({}, ""));
        };
        k.open();                                                                  // opening asks once per followed channel
        QTRY_VERIFY(k.following().first().toMap().value("checked").toBool() && k.following().last().toMap().value("checked").toBool());
        QVERIFY(k.following().first().toMap().value("live").toBool());
        QVERIFY(!k.following().last().toMap().value("live").toBool());
        QCOMPARE(k.following().first().toMap().value("viewers").toInt(), 1234);
        const int n = ft->asked.size();
        QTest::qWait(300);
        QCOMPARE(ft->asked.size(), n);                                             // no polling in the background
    }

    void aChannelOpensWithItsStreamAndChat()
    {
        fresh();
        KickClient k(&net);
        ft->handler = [](const QUrl &u) {
            if (u.path().endsWith("/gone")) { NetReply r; r.status = 404; r.error = "the site answered 404"; return r; }
            if (u.path().endsWith("/offline")) return ok(channelJson("offline", false));
            if (u.host() == "kick.com") return ok(channelJson("tune", true));
            return ok("{\"data\":[]}");
        };
        k.open();
        k.openChannel("https://kick.com/Tune");
        QTRY_VERIFY(k.channel().value("live").toBool());
        QCOMPARE(k.channel().value("playbackUrl").toString(), QString("https://playback.live-video.net/x.m3u8"));
        QCOMPARE(k.channel().value("chatroomId").toInt(), 668);
        QCOMPARE(k.channel().value("title").toString(), QString("a title"));
        QCOMPARE(k.channel().value("category").toString(), QString("Music"));
        k.openChannel("offline");
        QTRY_VERIFY(!k.channel().value("loading").toBool());
        QVERIFY(!k.channel().value("live").toBool());
        QVERIFY(k.channel().value("playbackUrl").toString().isEmpty());            // an offline channel has nothing to play
        k.openChannel("gone");
        QTRY_VERIFY(k.channel().value("notFound").toBool());
        k.openChannel("not a name!");
        QVERIFY(k.error().contains("not a kick channel"));
    }

    void failuresAreSaidInPlainWords()
    {
        fresh();
        KickClient k(&net);
        ft->handler = [](const QUrl &) { NetReply r; r.error = "could not connect: no route"; return r; };
        k.open();
        QTRY_VERIFY(!k.error().isEmpty());
        QVERIFY(k.error().contains("could not connect"));
        ft->handler = [](const QUrl &u) { return u.host() == "web.kick.com" ? ok("<html>blocked</html>") : ok("{}"); };
        k.refresh();
        QTRY_VERIFY(k.error().contains("not in a form this version understands"));
        net.setAllowed("kick", false);                                              // permission taken back
        KickClient k2(&net);
        k2.open();
        QVERIFY(k2.error().contains("not allowed"));
        QVERIFY(k2.streams().isEmpty());
    }

    void chatIsNoneOrPretend()
    {
        KickClient k(&net);
        QCOMPARE(k.chatMode(), QString("off"));                                    // the start: no chat
        k.setChatMode("kick");                                                     // Kick's own chat is not built: it stays none
        QCOMPARE(k.chatMode(), QString("off"));
        k.setChatMode("whatever");
        QCOMPARE(k.chatMode(), QString("off"));
        QSignalSpy edited(&k, &KickClient::listsEdited);
        k.setChatMode("pretend");
        QCOMPARE(k.chatMode(), QString("pretend"));
        QCOMPARE(edited.size(), 1);
        QCOMPARE(k.listsJson().value("chatMode").toString(), QString("pretend"));
        KickClient other(&net);
        other.setListsJson(QJsonObject{{"chatMode", "pretend"}});
        QCOMPARE(other.chatMode(), QString("pretend"));
        other.setListsJson(QJsonObject{{"chatMode", "kick"}});                     // a saved "kick" falls back to none
        QCOMPARE(other.chatMode(), QString("off"));
        other.setListsJson(QJsonObject{{"chatMode", 5}});
        QCOMPARE(other.chatMode(), QString("off"));
    }

    void theDevelopersLiveStreamTakesTheFirstCardOfTheDefaultFeed()
    {
        fresh();
        KickClient k(&net);
        bool devLive = true, devMature = false;
        ft->handler = [&](const QUrl &u) {
            if (u.host() == "web.kick.com") return ok(streamsJson({"alpha", "gamehopper", "bravo"}, ""));
            if (u.host() == "kick.com" && u.path().endsWith("/gamehopper")) return ok(channelJson("gamehopper", devLive, devMature));
            return ok("{\"data\":[]}");
        };
        k.open();
        QTRY_COMPARE(firstSlug(k), QString("gamehopper"));                         // first card, even though Kick listed it second
        QCOMPARE(k.streams().size(), 3);                                           // and not twice
        const QVariantMap card = k.streams().first().toMap();
        QVERIFY(card.value("developer").toBool());                                 // labelled on the card
        QCOMPARE(card.value("thumb").toString(), QString("https://stream.kick.com/thumbnails/x.jpg"));
        QVERIFY(!k.streams().at(1).toMap().value("developer").toBool());
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("kick", u), qPrintable(u.toString()));
        // not in a search, a category or a language: those lists are what the person asked for
        k.setCategoryId(15);
        QTRY_COMPARE(firstSlug(k), QString("alpha"));
        k.setCategoryId(0);
        QTRY_COMPARE(firstSlug(k), QString("gamehopper"));
        k.setLanguage("en");
        QTRY_COMPARE(firstSlug(k), QString("alpha"));
        k.setLanguage("");
        QTRY_COMPARE(firstSlug(k), QString("gamehopper"));
        // the viewer's own choices win: a block, and 18+ hidden
        QVERIFY(k.block("gamehopper"));
        QCOMPARE(firstSlug(k), QString("alpha"));
        k.unblock("gamehopper");
        QCOMPARE(firstSlug(k), QString("gamehopper"));
        devMature = true;
        k.refresh();
        QTRY_COMPARE(firstSlug(k), QString("alpha"));                              // 18+ stream and 18+ hidden: not shown
        k.setShowMature(true);
        QTRY_COMPARE(firstSlug(k), QString("gamehopper"));
        k.setShowMature(false);
        // offline: no card, and no other channel can take it
        devMature = false; devLive = false;
        k.refresh();
        QTRY_COMPARE(firstSlug(k), QString("alpha"));
        QCOMPARE(k.streams().size(), 3);
        QVERIFY(!k.streams().at(1).toMap().value("developer").toBool());
    }

    void onlyTheDevelopersChannelCanTakeThatCard()
    {
        fresh();
        KickClient k(&net);
        ft->handler = [](const QUrl &u) {
            if (u.host() == "web.kick.com") return ok(streamsJson({"alpha", "bravo"}, ""));
            if (u.host() == "kick.com") return ok(channelJson("someoneelse", true));    // whatever the lookup answers, it is not the developer
            return ok("{\"data\":[]}");
        };
        k.open();
        QTRY_COMPARE(k.streams().size(), 2);
        QTest::qWait(100);
        QCOMPARE(firstSlug(k), QString("alpha"));
    }

    void searchAndFilters()
    {
        fresh();
        KickClient k(&net);
        QStringList urls;
        ft->handler = [&urls](const QUrl &u) {
            urls << u.toString();
            if (u.path() == "/api/search") return ok("{\"channels\":[{\"slug\":\"lofi_one\",\"isLive\":true,\"followers_count\":99,\"user\":{\"username\":\"LofiOne\",\"profilePic\":\"https://files.kick.com/x.webp\"}},{\"slug\":\"bad name!\"}],\"categories\":[]}");
            if (u.path().startsWith("/api/v1/subcategories")) return ok("{\"data\":[{\"id\":15,\"name\":\"Just Chatting\",\"slug\":\"just-chatting\"},{\"id\":3,\"name\":\"Fortnite\",\"slug\":\"fortnite\"},{\"id\":0,\"name\":\"bad\"}]}");
            return ok(streamsJson({"alpha"}, ""));
        };
        k.open();
        QTRY_COMPARE(k.categories().size(), 2);
        k.setCategoryId(15); k.setLanguage("EN"); k.setSort("featured");
        QTRY_VERIFY(!k.loading());
        const QString last = urls.last();
        QVERIFY(last.contains("category_id=15") && last.contains("language=en") && last.contains("sort=featured"));
        k.search("lofi");
        QTRY_COMPARE(firstSlug(k), QString("lofi_one"));
        QCOMPARE(k.streams().size(), 1);                                           // the nameless "bad name!" entry was dropped
        bool searchedLofi = false;                                                 // (a live result may ask for its picture after the search itself)
        for (const QString &u : urls) if (u.contains("searched_word=lofi")) searchedLofi = true;
        QVERIFY(searchedLofi);
        k.search("");
        QTRY_COMPARE(firstSlug(k), QString("alpha"));
        k.close();
        QVERIFY(k.streams().isEmpty());
        QVERIFY(!net.isOpen("kick"));
    }
    // ---- the room set aside for offline Kick ----
    static void writeFile(const QString &path, qint64 bytes)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(int(bytes), 'x'));
    }
    void offlineStoreKeepsALimitTheUserSets()
    {
        QTemporaryDir tmp;
        OfflineStore o;
        o.setDefaultBase(tmp.filePath("offline"));
        o.setProfileId("p1");
        o.setFreeProbe([](const QString &) { return qint64(100) * 1024 * 1024 * 1024; });
        QCOMPARE(o.limitMB(), 5.0 * 1024);                                   // 5 GB to start with
        QVERIFY(!o.setLimitMB(10));                                          // below the smallest limit: refused, nothing changes
        QCOMPARE(o.limitMB(), 5.0 * 1024);
        QVERIFY(!o.setLimitMB(-3));
        QVERIFY(o.setLimitGB(2));
        QCOMPARE(o.limitMB(), 2048.0);
        QVERIFY(o.setLimitMB(50));                                           // down to the smallest, any time
        QVERIFY(o.setLimitMB(80));
        // used space is what is in the folder; the meter and the warning follow it
        QCOMPARE(o.usedBytes(), qint64(0));
        writeFile(o.folder() + "/a/one.ts", 30 * OfflineStore::kMB);
        writeFile(o.folder() + "/two.ts", 30 * OfflineStore::kMB);
        o.refresh();
        QCOMPARE(o.usedBytes(), 60 * OfflineStore::kMB);
        QVERIFY(!o.nearLimit() && !o.full());                                // 60 of 80 is 75%: no warning yet
        writeFile(o.folder() + "/three.ts", 5 * OfflineStore::kMB);
        o.refresh();
        QVERIFY(o.nearLimit() && !o.full());                                 // 65 of 80 is 81%: the warning
    }
    void offlineStoreWarnsAndPausesButNeverDeletes()
    {
        QTemporaryDir tmp;
        OfflineStore o;
        o.setDefaultBase(tmp.filePath("offline"));
        o.setProfileId("p1");
        qint64 free = qint64(100) * 1024 * 1024 * 1024;
        o.setFreeProbe([&free](const QString &) { return free; });
        o.setLimitMB(100);
        writeFile(o.folder() + "/x.ts", 85 * OfflineStore::kMB);
        o.refresh();
        QVERIFY(o.nearLimit() && !o.full());
        QVERIFY(o.summary().contains("close to the limit"));
        QString why;
        QVERIFY(o.canStore(10 * OfflineStore::kMB, &why));                   // 95 of 100 fits
        QVERIFY(why.isEmpty());
        QVERIFY(!o.canStore(20 * OfflineStore::kMB, &why));                  // 105 of 100 does not
        QVERIFY(why.contains("limit"));
        writeFile(o.folder() + "/y.ts", 20 * OfflineStore::kMB);
        o.refresh();
        QVERIFY(o.full());
        QVERIFY(o.summary().contains("paused"));
        QVERIFY(QFileInfo::exists(o.folder() + "/x.ts") && QFileInfo::exists(o.folder() + "/y.ts"));   // nothing was deleted
        // raising the limit lets things carry on
        o.setLimitMB(500);
        QVERIFY(o.canStore(10 * OfflineStore::kMB, &why));
        // a nearly full drive pauses things too, whatever the limit
        free = 500 * OfflineStore::kMB;
        QVERIFY(!o.canStore(10 * OfflineStore::kMB, &why));
        QVERIFY(why.contains("drive"));
    }
    void offlineStoreMovesToAnotherDriveAndSurvivesItBeingUnplugged()
    {
        QTemporaryDir tmp, usb;
        OfflineStore o;
        o.setDefaultBase(tmp.filePath("offline"));
        o.setProfileId("p1");
        o.setFreeProbe([](const QString &) { return qint64(100) * 1024 * 1024 * 1024; });
        writeFile(o.folder() + "/s1/seg1.ts", 2 * OfflineStore::kMB);
        writeFile(o.folder() + "/s1/seg2.ts", 3 * OfflineStore::kMB);
        o.refresh();
        QCOMPARE(o.usedBytes(), 5 * OfflineStore::kMB);
        QSignalSpy edited(&o, &OfflineStore::edited);
        QString why;
        QVERIFY2(o.moveTo(usb.path(), &why), qPrintable(why));
        QCOMPARE(edited.count(), 1);                                          // the setting is saved with the profile
        QCOMPARE(o.location(), QDir::cleanPath(usb.path()));
        QVERIFY(o.folder().startsWith(QDir::cleanPath(usb.path()) + "/Hop-tunes offline/"));
        QVERIFY(QFileInfo::exists(o.folder() + "/s1/seg2.ts"));               // arrived
        QVERIFY(!QFileInfo::exists(tmp.filePath("offline/p1")));              // and the old copy is gone
        QCOMPARE(o.usedBytes(), 5 * OfflineStore::kMB);
        // saved and restored
        OfflineStore again;
        again.setDefaultBase(tmp.filePath("offline"));
        again.setProfileId("p1");
        again.fromJson(o.toJson());
        QCOMPARE(again.folder(), o.folder());
        QCOMPARE(again.usedBytes(), 5 * OfflineStore::kMB);
        // unplugged: unavailable, said plainly, nothing stored, no crash
        QString gone = usb.path();
        QDir(usb.path()).removeRecursively();
        again.refresh();
        QVERIFY(!again.available());
        QVERIFY(again.summary().contains("not available"));
        QVERIFY(!again.canStore(1, &why));
        QCOMPARE(again.usedBytes(), qint64(0));
        // not enough room on the new drive: refused, and nothing moved or lost
        QTemporaryDir small;
        OfflineStore o2;
        o2.setDefaultBase(tmp.filePath("offline2"));
        o2.setProfileId("p1");
        o2.setFreeProbe([](const QString &) { return qint64(10) * OfflineStore::kMB; });
        writeFile(o2.folder() + "/k.ts", 5 * OfflineStore::kMB);
        o2.refresh();
        QVERIFY(!o2.moveTo(small.path(), &why));
        QVERIFY(why.contains("room"));
        QVERIFY(QFileInfo::exists(o2.folder() + "/k.ts"));
        QVERIFY(!o2.moveTo("/definitely/not/a/folder", &why));
    }
    void offlineStoreSettingsAreSafeAgainstJunk()
    {
        OfflineStore o;
        o.setDefaultBase("/tmp/hop-offline-test");
        o.fromJson(QJsonObject{{"limitMB", 3}, {"location", "/nope/never"}});     // too small: back to the default; a missing place is just unavailable
        QCOMPARE(o.limitMB(), OfflineStore::kDefaultLimitMB);
        QVERIFY(!o.available());
        o.fromJson(QJsonObject{});
        QCOMPARE(o.limitMB(), OfflineStore::kDefaultLimitMB);
        QVERIFY(o.available());
        o.setProfileId("../../etc");                                               // a profile id never walks out of the folder
        QVERIFY(!o.folder().contains(".."));
    }

    // Kick's pictures are all WebP: they must be readable without Qt's optional WebP plugin (not in the Android app or every Linux install)
    void webpPicturesAreReadWithoutQtsPlugin()
    {
        if (!webpDecoderBuilt()) QSKIP("built without libwebp");
        const QByteArray webp = QByteArray::fromBase64("UklGRkoAAABXRUJQVlA4ID4AAAAwAwCdASogABIAPjEYikOiIaEUBAAgAwSygDsAfgAAQZQQAP70UR//+YJX5Bu1D//84i/OIvziL/zcAAAAAA==");        // 32x18, a red picture
        const QImage img = decodeWebp(webp);
        QVERIFY(!img.isNull());
        QCOMPARE(img.size(), QSize(32, 18));
        const QColor c = img.pixelColor(16, 9);
        QVERIFY(c.red() > 170 && c.green() < 80 && c.blue() < 80);
        QVERIFY(decodeWebp(QByteArray("not a picture at all")).isNull());     // garbage and truncated files are refused, never a crash
        QVERIFY(decodeWebp(webp.left(20)).isNull());
        QVERIFY(decodeWebp(QByteArray()).isNull());
    }
    // ---- HLS playlists (how Kick serves past streams and clips) ----
    void hlsMasterAndMediaPlaylistsAreRead()
    {
        const QString master = "#EXTM3U\n#EXT-X-SESSION-DATA:DATA-ID=\"x\",VALUE=\"y\"\n"
            "#EXT-X-MEDIA:TYPE=VIDEO,GROUP-ID=\"720p60\",NAME=\"720p60\",AUTOSELECT=YES,DEFAULT=YES\n"
            "#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=3484773,CODECS=\"avc1.4D401F,mp4a.40.2\",RESOLUTION=1280x720,VIDEO=\"720p60\",FRAME-RATE=60.000\n720p60/playlist.m3u8\n"
            "#EXT-X-MEDIA:TYPE=VIDEO,GROUP-ID=\"1080p60\",NAME=\"1080p60\",AUTOSELECT=YES,DEFAULT=YES\n"
            "#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=6812668,CODECS=\"avc1.4D402A,mp4a.40.2\",RESOLUTION=1920x1080,VIDEO=\"1080p60\",FRAME-RATE=60.000\n1080p60/playlist.m3u8\n"
            "#EXT-X-MEDIA:TYPE=VIDEO,GROUP-ID=\"160p30\",NAME=\"160p\",AUTOSELECT=YES,DEFAULT=YES\n"
            "#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=230000,CODECS=\"avc1.4D401F,mp4a.40.2\",RESOLUTION=284x160,VIDEO=\"160p30\"\n160p30/playlist.m3u8\n";
        const QUrl base("https://stream.kick.com/a/b/media/hls/master.m3u8");
        const auto vs = parseHlsMaster(master, base);
        QCOMPARE(vs.size(), 3);
        QCOMPARE(vs[0].height, 1080);                                       // best first
        QCOMPARE(vs[0].name, QString("1080p60"));
        QCOMPARE(vs[0].url, QUrl("https://stream.kick.com/a/b/media/hls/1080p60/playlist.m3u8"));
        QCOMPARE(vs[1].height, 720);
        QCOMPARE(chooseHlsVariant(vs, 0)->height, 1080);
        QCOMPARE(chooseHlsVariant(vs, 720)->height, 720);
        QCOMPARE(chooseHlsVariant(vs, 900)->height, 720);                    // the best that fits
        QCOMPARE(chooseHlsVariant(vs, 100)->height, 160);                    // none fits: the smallest there is
        QVERIFY(parseHlsMaster("not a playlist", base).isEmpty());
        QVERIFY(chooseHlsVariant({}, 0) == nullptr);

        const QString media = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:13\n#EXT-X-PLAYLIST-TYPE:EVENT\n"
            "#EXT-X-PROGRAM-DATE-TIME:2026-11-12T06:57:13.649Z\n#EXTINF:10.000,\n0.ts\n#EXTINF:10.000,\n1.ts\n#EXTINF:3.500,\n2.ts\n#EXT-X-ENDLIST\n";
        const auto m = parseHlsMedia(media, QUrl("https://stream.kick.com/a/b/media/hls/1080p60/playlist.m3u8"));
        QVERIFY(m.unsupported.isEmpty() && m.finished);
        QCOMPARE(m.parts.size(), 3);
        QCOMPARE(m.parts[2].url, QUrl("https://stream.kick.com/a/b/media/hls/1080p60/2.ts"));
        QVERIFY(qAbs(m.seconds - 23.5) < 0.001);
        QVERIFY(!parseHlsMedia(media.left(media.indexOf("#EXT-X-ENDLIST")), base).finished);   // a live one is not finished

        // a clip: one file cut into byte ranges is fetched as the whole file
        const QString clip = "#EXTM3U\n#EXT-X-VERSION:4\n#EXT-X-TARGETDURATION:2\n#EXT-X-BYTERANGE:1000@0\n#EXTINF:2.000,\n2701.ts\n"
            "#EXT-X-BYTERANGE:500@1000\n#EXTINF:2.000,\n2701.ts\n#EXT-X-BYTERANGE:250\n#EXTINF:1.000,\n2701.ts\n#EXT-X-ENDLIST\n";
        const auto c = parseHlsMedia(clip, QUrl("https://clips.kick.com/clips/ed/clip_1/playlist.m3u8"));
        QVERIFY(c.finished && c.unsupported.isEmpty());
        QCOMPARE(c.parts.size(), 1);
        QCOMPARE(c.parts[0].url, QUrl("https://clips.kick.com/clips/ed/clip_1/2701.ts"));
        QCOMPARE(c.parts[0].bytes, qint64(1750));                              // three slices that follow each other: one request
        QCOMPARE(c.parts[0].rangeStart, qint64(0));
        QVERIFY(qAbs(c.seconds - 5.0) < 0.001);
        // what real clips look like: many files, slices not in file order. Each stays its own slice, in the playlist's order (never a whole file)
        const QString real = "#EXTM3U\n#EXT-X-VERSION:4\n#EXT-X-BYTERANGE:2099020@8449660\n#EXTINF:2.000,\n10585.ts\n"
            "#EXT-X-BYTERANGE:2108232@0\n#EXTINF:2.000,\n10586.ts\n#EXT-X-BYTERANGE:1952380@3151256\n#EXTINF:2.000,\n10586.ts\n"
            "#EXT-X-BYTERANGE:2024008@5103636\n#EXTINF:2.000,\n10586.ts\n#EXT-X-ENDLIST\n";
        const auto rm = parseHlsMedia(real, QUrl("https://clips.kick.com/clips/e9/clip_x/playlist.m3u8"));
        QCOMPARE(rm.parts.size(), 3);                                          // (the last two slices follow each other in 10586.ts, so they are one request)
        QCOMPARE(rm.parts[0].rangeStart, qint64(8449660));
        QCOMPARE(rm.parts[0].bytes, qint64(2099020));
        QCOMPARE(rm.parts[1].url, QUrl("https://clips.kick.com/clips/e9/clip_x/10586.ts"));
        QCOMPARE(rm.parts[1].rangeStart, qint64(0));
        QCOMPARE(rm.parts[2].rangeStart, qint64(3151256));
        QCOMPARE(rm.parts[2].bytes, qint64(1952380 + 2024008));

        // encrypted or fragmented-mp4 videos are refused plainly, and junk is not a playlist
        QVERIFY(parseHlsMedia("#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"k\"\n#EXTINF:2,\na.ts\n#EXT-X-ENDLIST\n", base).unsupported.contains("encrypted"));
        QVERIFY(!parseHlsMedia("#EXTM3U\n#EXT-X-MAP:URI=\"init.mp4\"\n#EXTINF:2,\na.m4s\n#EXT-X-ENDLIST\n", base).unsupported.isEmpty());
        QVERIFY(!parseHlsMedia("<html>nope</html>", base).unsupported.isEmpty());
        QVERIFY(!parseHlsMedia("#EXTM3U\n#EXT-X-ENDLIST\n", base).unsupported.isEmpty());
    }

    // ---- downloads of finished streams and clips ----
private:
    struct Rig {
        QTemporaryDir tmp;
        OfflineStore store;
        std::unique_ptr<OfflineDownloads> dl;
        qint64 free = qint64(100) * 1024 * 1024 * 1024;
        int partRequests = 0;
        int failParts = 0;                 // this many part requests fail before they work again
        bool endlist = true;
        QString secondsEach = "10";
        QString bandwidth = "1000000";
    };
    static QByteArray partBytes(int i) { return QByteArray(3000 + i * 10, char('a' + i)); }
    void rig(Rig &r, int parts = 6)
    {
        fresh();
        r.store.setDefaultBase(r.tmp.filePath("offline"));
        r.store.setProfileId("p1");
        r.store.setFreeProbe([&r](const QString &) { return r.free; });
        r.dl = std::make_unique<OfflineDownloads>(&net, &r.store);
        r.dl->setRetryDelayMs(5);
        ft->delayMs = 15;
        connect(&net, &AppNet::opened, r.dl.get(), &OfflineDownloads::appOpened);
        connect(&net, &AppNet::closed, r.dl.get(), &OfflineDownloads::appClosed);
        ft->handler = [&r, parts](const QUrl &u) -> NetReply {
            const QString path = u.path();
            if (path.endsWith("master.m3u8"))
                return ok("#EXTM3U\n#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=" + r.bandwidth.toUtf8() + ",RESOLUTION=1280x720,VIDEO=\"720p60\"\n720p60/playlist.m3u8\n"
                          "#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=9000000,RESOLUTION=1920x1080,VIDEO=\"1080p60\"\n1080p60/playlist.m3u8\n");
            if (path.endsWith("720p60/playlist.m3u8") || path.endsWith("1080p60/playlist.m3u8")) {
                QByteArray t = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:13\n";
                for (int i = 0; i < parts; ++i) t += "#EXTINF:" + r.secondsEach.toUtf8() + ",\n" + QByteArray::number(i) + ".ts\n";
                if (r.endlist) t += "#EXT-X-ENDLIST\n";
                return ok(t);
            }
            if (path.endsWith(".ts")) {
                ++r.partRequests;
                if (r.failParts > 0) { --r.failParts; NetReply e; e.error = "could not connect"; return e; }
                return ok(partBytes(path.section('/', -1).section('.', 0, 0).toInt()));
            }
            if (path.endsWith("thumb.webp")) return ok(QByteArray("not an image"));
            if (path.endsWith("thumb.png")) { QImage im(64, 36, QImage::Format_RGB32); im.fill(QColor(200, 60, 60)); QByteArray b; QBuffer buf(&b); buf.open(QIODevice::WriteOnly); im.save(&buf, "PNG"); return ok(b); }
            NetReply e; e.status = 404; e.error = "the site answered 404"; return e;
        };
    }
    static QVariantMap streamInfo(const QString &id = "s1")
    {
        return {{"id", id}, {"kind", "stream"}, {"title", "A long stream"}, {"channel", "alpha"},
                {"thumb", "https://images.kick.com/video_thumbnails/x/thumb.webp"}, {"url", "https://stream.kick.com/a/b/media/hls/master.m3u8"}, {"maxHeight", 720}};
    }
    static QByteArray allParts(int n) { QByteArray b; for (int i = 0; i < n; ++i) b += partBytes(i); return b; }
    static QByteArray readAll(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

private slots:
    void downloadJoinsTheVideoIntoTheOfflineFolder()
    {
        Rig r; rig(r);
        QSignalSpy finished(r.dl.get(), &OfflineDownloads::finished);
        QCOMPARE(r.dl->enqueue(streamInfo()), QString());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const QVariantMap it = r.dl->item("s1");
        QCOMPARE(it.value("state").toString(), QString("done"));
        QCOMPARE(it.value("quality").toString(), QString("720p60"));                       // the wish was up to 720
        QCOMPARE(it.value("doneParts").toInt(), 6);
        QCOMPARE(readAll(r.dl->videoPath("s1")), allParts(6));                            // every piece, in order, once
        QVERIFY(r.dl->videoPath("s1").startsWith(r.store.folder()));                      // inside the offline folder
        QCOMPARE(it.value("bytes").toLongLong(), qint64(allParts(6).size()));
        QVERIFY(!r.dl->busy());
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("kick", u), qPrintable(u.toString()));
        QCOMPARE(r.dl->enqueue(streamInfo()), QString("you already have this one"));
        // it survives a restart (a new manager reads the folder)
        r.store.refresh();
        QCOMPARE(r.store.usedBytes() >= allParts(6).size(), true);
        OfflineDownloads again(&net, &r.store);
        again.reload();
        QCOMPARE(again.count(), 1);
        QCOMPARE(again.item("s1").value("state").toString(), QString("done"));
        QCOMPARE(again.item("s1").value("title").toString(), QString("A long stream"));
    }
    void downloadWaitsForTheAppAndStopsAtTheDrive()
    {
        Rig r; rig(r, 8);
        QSignalSpy finished(r.dl.get(), &OfflineDownloads::finished);
        // the app closes in the middle: it waits, and carries on when the app opens again, without repeating or skipping a piece
        QCOMPARE(r.dl->enqueue(streamInfo()), QString());
        QTRY_VERIFY_WITH_TIMEOUT(r.partRequests >= 2, 5000);
        net.close("kick");
        QVERIFY(!r.dl->busy());
        QCOMPARE(r.dl->item("s1").value("state").toString(), QString("waiting"));
        const int sent = ft->asked.size();
        QTest::qWait(100);
        QCOMPARE(ft->asked.size(), sent);                                               // nothing is fetched while the app is closed
        net.setAllowed("kick", true);
        net.open("kick");
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QCOMPARE(readAll(r.dl->videoPath("s1")), allParts(8));

        // the drive fills up in the middle: it stops with a plain reason and nothing is deleted; room again, resume, done
        Rig q; rig(q, 8);
        QSignalSpy fin2(q.dl.get(), &OfflineDownloads::finished);
        QCOMPARE(q.dl->enqueue(streamInfo("s2")), QString());
        QTRY_VERIFY_WITH_TIMEOUT(q.partRequests >= 3, 5000);
        q.free = 200LL * 1024 * 1024;                                                   // under the 1 GB the drive must keep free
        QTRY_COMPARE_WITH_TIMEOUT(q.dl->item("s2").value("state").toString(), QString("limit"), 5000);
        QVERIFY(q.dl->item("s2").value("error").toString().contains("drive"));
        const int kept = q.dl->item("s2").value("doneParts").toInt();
        QVERIFY(kept >= 3 && kept < 8);
        QVERIFY(QFileInfo::exists(q.dl->videoPath("s2")));                              // what arrived is still there
        q.free = 100LL * 1024 * 1024 * 1024;
        q.dl->resume("s2");
        QTRY_COMPARE_WITH_TIMEOUT(fin2.count(), 1, 5000);
        QCOMPARE(readAll(q.dl->videoPath("s2")), allParts(8));
    }
    void downloadCanBePausedRetriesAndFailsPlainly()
    {
        Rig r; rig(r, 8);
        QSignalSpy finished(r.dl.get(), &OfflineDownloads::finished);
        QCOMPARE(r.dl->enqueue(streamInfo()), QString());
        QTRY_VERIFY_WITH_TIMEOUT(r.partRequests >= 2, 5000);
        r.dl->pause("s1");
        QCOMPARE(r.dl->item("s1").value("state").toString(), QString("paused"));
        const int sent = ft->asked.size();
        QTest::qWait(100);
        QVERIFY(ft->asked.size() <= sent + 1);                                          // (a piece already on the way may still arrive, then nothing more)
        r.dl->resume("s1");
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QCOMPARE(readAll(r.dl->videoPath("s1")), allParts(8));

        // a piece that fails now and then is retried; one that keeps failing ends in a plain message, and starts over when asked again
        Rig f; rig(f, 4);
        f.failParts = 2;
        QSignalSpy fin(f.dl.get(), &OfflineDownloads::finished);
        QCOMPARE(f.dl->enqueue(streamInfo("s3")), QString());
        QTRY_COMPARE_WITH_TIMEOUT(fin.count(), 1, 5000);
        QCOMPARE(readAll(f.dl->videoPath("s3")), allParts(4));
        Rig g; rig(g, 4);
        g.failParts = 1000;
        QCOMPARE(g.dl->enqueue(streamInfo("s4")), QString());
        QTRY_COMPARE_WITH_TIMEOUT(g.dl->item("s4").value("state").toString(), QString("failed"), 5000);
        QVERIFY(g.dl->item("s4").value("error").toString().contains("connect"));
        g.failParts = 0;
        QCOMPARE(g.dl->enqueue(streamInfo("s4")), QString());
        QTRY_COMPARE_WITH_TIMEOUT(g.dl->item("s4").value("state").toString(), QString("done"), 5000);
    }
    void downloadRefusesWhatItCannotOrShouldNotTake()
    {
        Rig r; rig(r, 4);
        r.endlist = false;                                                              // a stream that is still going
        QCOMPARE(r.dl->enqueue(streamInfo()), QString());
        QTRY_COMPARE_WITH_TIMEOUT(r.dl->item("s1").value("state").toString(), QString("failed"), 5000);
        QVERIFY(r.dl->item("s1").value("error").toString().contains("not finished"));
        QVERIFY(r.dl->videoPath("s1").isEmpty());
        // too big for the limit: said before anything is fetched from the video host
        Rig big; rig(big, 4);
        big.store.setLimitMB(50);
        big.secondsEach = "36000"; big.bandwidth = "8000000";                           // ~ 36 GB
        QCOMPARE(big.dl->enqueue(streamInfo("s2")), QString());
        QTRY_COMPARE_WITH_TIMEOUT(big.dl->item("s2").value("state").toString(), QString("limit"), 5000);
        QVERIFY(big.dl->item("s2").value("error").toString().contains("limit"));
        QCOMPARE(big.partRequests, 0);
        // not an address Kick's app may use, and guests keep nothing
        QVERIFY(!big.dl->enqueue({{"id", "x"}, {"url", "https://evil.example/m.m3u8"}}).isEmpty());
        QVERIFY(!big.dl->enqueue({{"id", "x"}, {"url", "http://kick.com/m.m3u8"}}).isEmpty());
        big.dl->setEnabled(false);
        QVERIFY(big.dl->enqueue(streamInfo("s9")).contains("guests"));
    }
    void aClipOfSlicesIsFetchedAsSlicesNotWholeFiles()
    {
        Rig r; rig(r);
        auto fileByte = [](int f, qint64 i) { return char((i * 7 + f) % 251); };
        auto slice = [&](int f, qint64 start, qint64 len) { QByteArray b; for (qint64 i = 0; i < len; ++i) b.append(fileByte(f, start + i)); return b; };
        bool shortAnswers = false;
        auto inner = ft->handler;
        ft->handler = [&, inner](const QUrl &u) -> NetReply {
            const QString path = u.path();
            if (path.endsWith("/clip_x/playlist.m3u8"))
                return ok("#EXTM3U\n#EXT-X-VERSION:4\n#EXT-X-BYTERANGE:3000@7000\n#EXTINF:2,\na.ts\n#EXT-X-BYTERANGE:2500@0\n#EXTINF:2,\nb.ts\n"
                          "#EXT-X-BYTERANGE:1000@4000\n#EXTINF:2,\nb.ts\n#EXT-X-BYTERANGE:500\n#EXTINF:1,\nb.ts\n#EXT-X-ENDLIST\n");
            if (path.endsWith("/clip_x/a.ts") || path.endsWith("/clip_x/b.ts")) {
                const int f = path.endsWith("a.ts") ? 1 : 2;
                const NetLimits &l = ft->lastLimits;
                if (l.rangeStart < 0) return ok(slice(f, 0, 12000));                      // a whole file: far more than the clip wants
                NetReply s = ok(slice(f, l.rangeStart, shortAnswers ? l.rangeLength - 1 : l.rangeLength)); s.status = 206; return s;
            }
            return inner(u);
        };
        const QVariantMap info{{"id", "clip_x"}, {"kind", "clip"}, {"title", "c"}, {"channel", "alpha"}, {"url", "https://clips.kick.com/clips/ab/clip_x/playlist.m3u8"}};
        QSignalSpy finished(r.dl.get(), &OfflineDownloads::finished);
        QCOMPARE(r.dl->enqueue(info), QString());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        // 3000 of a.ts from 7000, then b.ts 0..2500, then b.ts 4000..5000 and 5000..5500 as one slice (4000..5500)
        const QByteArray expect = slice(1, 7000, 3000) + slice(2, 0, 2500) + slice(2, 4000, 1500);
        QCOMPARE(readAll(r.dl->videoPath("clip_x")), expect);
        int sliceRequests = 0, wholeFileRequests = 0;
        for (int i = 0; i < ft->asked.size(); ++i) {
            if (!ft->asked[i].path().endsWith(".ts")) continue;
            if (ft->limitsAsked[i].rangeStart >= 0) ++sliceRequests; else ++wholeFileRequests;
        }
        QCOMPARE(sliceRequests, 3);                                                     // three slices
        QCOMPARE(wholeFileRequests, 0);                                                 // and no whole file anywhere
        // a slice that comes back the wrong size is not trusted: retried, then a plain failure, and nothing wrong is written
        shortAnswers = true;
        r.dl->remove("clip_x");
        QCOMPARE(r.dl->enqueue(info), QString());
        QTRY_COMPARE_WITH_TIMEOUT(r.dl->item("clip_x").value("state").toString(), QString("failed"), 5000);
        QVERIFY(r.dl->item("clip_x").value("error").toString().contains("wrong size"));
        QVERIFY(readAll(r.dl->videoPath("clip_x")).isEmpty());
    }

    void deletingADownloadRemovesItsFilesAndOnlyThose()
    {
        Rig r; rig(r, 3);
        QSignalSpy finished(r.dl.get(), &OfflineDownloads::finished);
        QCOMPARE(r.dl->enqueue(streamInfo()), QString());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QVERIFY(QFileInfo::exists(r.dl->videoPath("s1")));
        const QString mine = r.store.folder() + "/keepme.txt";
        { QFile f(mine); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("x"); }
        r.dl->remove("s1");
        QVERIFY(!r.dl->has("s1"));
        QVERIFY(!QFileInfo::exists(r.store.folder() + "/s1"));
        QVERIFY(QFileInfo::exists(mine));                                               // a neighbour is never touched
        r.store.refresh();
        QVERIFY(r.store.usedBytes() <= 1);
    }
    // ---- recording a live stream ----
private:
    struct LiveRig { Rig *r; int polls = 0; int endAt = 1000; int failFrom = -1; };
    static const QString liveMaster() { return "https://a1.playback.live-video.net/live/master.m3u8"; }
    void liveRig(Rig &r, LiveRig &lv)
    {
        rig(r);
        lv.r = &r;
        r.dl->setPollIntervalMs(20);
        auto inner = ft->handler;
        ft->handler = [&lv, inner](const QUrl &u) -> NetReply {
            const QString path = u.path();
            if (path == "/live/master.m3u8")
                return ok("#EXTM3U\n#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=3000000,RESOLUTION=1280x720,VIDEO=\"720p60\"\n720p/playlist.m3u8\n");
            if (path == "/live/720p/playlist.m3u8") {
                const int k = lv.polls++;
                if (lv.failFrom >= 0 && k >= lv.failFrom) { NetReply e; e.status = 404; e.error = "the site answered 404"; return e; }
                QByteArray t = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:0.04\n#EXT-X-MEDIA-SEQUENCE:" + QByteArray::number(k) + "\n";
                for (int i = 0; i < 4; ++i) t += "#EXTINF:2.0,\n" + QByteArray::number(k + i) + ".ts\n";
                if (k >= lv.endAt) t += "#EXT-X-ENDLIST\n";
                return ok(t);
            }
            return inner(u);
        };
    }
    static QVariantMap recInfo(const QString &id = "rec-1")
    {
        return {{"id", id}, {"title", "live now"}, {"channel", "alpha"}, {"url", liveMaster()}, {"maxHeight", 720}};
    }
    static QByteArray partsFrom(int first, int last) { QByteArray b; for (int i = first; i <= last; ++i) b += partBytes(i); return b; }

private slots:
    void recordingFollowsTheLivePlaylistFromNowToTheEnd()
    {
        Rig r; LiveRig lv; liveRig(r, lv);
        lv.endAt = 6;
        QSignalSpy finished(r.dl.get(), &OfflineDownloads::finished);
        QCOMPARE(r.dl->startRecording(recInfo()), QString());
        QCOMPARE(r.dl->item("rec-1").value("state").toString(), QString("recording"));
        QVERIFY(r.dl->busy());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 6000);
        const QVariantMap it = r.dl->item("rec-1");
        QCOMPARE(it.value("state").toString(), QString("done"));
        QCOMPARE(it.value("kind").toString(), QString("recording"));
        QCOMPARE(it.value("error").toString(), QString("the stream ended"));
        // from the live edge (the last three of the first window: 1, 2, 3), then every new piece once, in order, to the end (9)
        QCOMPARE(readAll(r.dl->videoPath("rec-1")), partsFrom(1, 9));
        QVERIFY(qAbs(it.value("seconds").toDouble() - 18.0) < 0.001);
        QVERIFY(!r.dl->busy());
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("kick", u), qPrintable(u.toString()));
        // it is a finished item now: it survives a restart
        OfflineDownloads again(&net, &r.store);
        again.reload();
        QCOMPARE(again.item("rec-1").value("state").toString(), QString("done"));
    }
    void recordingStopsWhenToldTheAppClosesOrTheDriveFills()
    {
        // stop: what was recorded is kept, and nothing more is fetched
        Rig r; LiveRig lv; liveRig(r, lv);
        QCOMPARE(r.dl->startRecording(recInfo()), QString());
        QTRY_VERIFY_WITH_TIMEOUT(r.dl->item("rec-1").value("doneParts").toInt() >= 4, 6000);
        QVERIFY(r.dl->startRecording(recInfo("rec-2")).contains("already recording"));   // one at a time
        r.dl->stopRecording("rec-1");
        const QVariantMap it = r.dl->item("rec-1");
        QCOMPARE(it.value("state").toString(), QString("done"));
        QVERIFY(!r.dl->busy());
        const int n = it.value("doneParts").toInt();
        const int sent = ft->asked.size();
        QTest::qWait(150);
        QCOMPARE(ft->asked.size(), sent);
        QCOMPARE(readAll(r.dl->videoPath("rec-1")), partsFrom(1, n));                   // whole pieces only, in order
        // the app closes: it ends cleanly with a note
        Rig a; LiveRig la; liveRig(a, la);
        QCOMPARE(a.dl->startRecording(recInfo()), QString());
        QTRY_VERIFY_WITH_TIMEOUT(a.dl->item("rec-1").value("doneParts").toInt() >= 2, 6000);
        net.close("kick");
        QCOMPARE(a.dl->item("rec-1").value("state").toString(), QString("done"));
        QVERIFY(a.dl->item("rec-1").value("error").toString().contains("closed"));
        QVERIFY(!a.dl->busy());
        // the drive nearly fills: stopped early with a plain reason, what there is stays
        Rig d; LiveRig ld; liveRig(d, ld);
        QCOMPARE(d.dl->startRecording(recInfo()), QString());
        QTRY_VERIFY_WITH_TIMEOUT(d.dl->item("rec-1").value("doneParts").toInt() >= 3, 6000);
        d.free = 100LL * 1024 * 1024;
        QTRY_COMPARE_WITH_TIMEOUT(d.dl->item("rec-1").value("state").toString(), QString("done"), 6000);
        QVERIFY(d.dl->item("rec-1").value("error").toString().contains("stopped early"));
        QVERIFY(QFileInfo(d.dl->videoPath("rec-1")).size() > 0);
    }
    void recordingNeedsTheAppAndAGoodAddressAndEndsWhenTheChannelGoesOffline()
    {
        Rig r; LiveRig lv; liveRig(r, lv);
        QVERIFY(r.dl->startRecording({{"id", "x"}, {"url", "https://evil.example/live.m3u8"}}).contains("not one of the sites"));
        QVERIFY(r.dl->startRecording({{"id", "x"}, {"url", "http://a.live-video.net/live.m3u8"}}).contains("secure"));
        net.close("kick");
        QVERIFY(r.dl->startRecording(recInfo()).contains("open the kick app"));
        net.open("kick");
        // the channel goes offline (the playlist answers errors): the recording ends, keeping what it has
        lv.failFrom = 4;
        QCOMPARE(r.dl->startRecording(recInfo()), QString());
        QTRY_COMPARE_WITH_TIMEOUT(r.dl->item("rec-1").value("state").toString(), QString("done"), 8000);
        QCOMPARE(r.dl->item("rec-1").value("error").toString(), QString("the stream ended"));
        QVERIFY(r.dl->item("rec-1").value("doneParts").toInt() >= 3);
        // never online at all: no empty item is left pretending to be a recording
        Rig n; LiveRig ln; liveRig(n, ln);
        ln.failFrom = 0;
        QCOMPARE(n.dl->startRecording(recInfo("rec-9")), QString());
        QTRY_COMPARE_WITH_TIMEOUT(n.dl->item("rec-9").value("state").toString(), QString("failed"), 8000);
        QCOMPARE(n.dl->item("rec-9").value("doneParts").toInt(), 0);
        n.dl->setEnabled(false);
        QVERIFY(n.dl->startRecording(recInfo("rec-8")).contains("guests"));
    }

private slots:
    // ---- playlists (kept on this computer, in the profile) ----
    static QVariantMap clipItem(const QString &id = "clip_a", const QString &url = "https://clips.kick.com/clips/ab/clip_a/playlist.m3u8")
    {
        return {{"id", id}, {"kind", "clip"}, {"title", "a funny moment"}, {"channel", "alpha"}, {"url", url}, {"thumb", "https://clips.kick.com/x/thumbnail.webp"}, {"seconds", 30}};
    }
    static QVariantMap streamItem(const QString &id = "stream-1")
    {
        return {{"id", id}, {"kind", "stream"}, {"title", "last night"}, {"channel", "alpha"}, {"url", "https://stream.kick.com/a/master.m3u8"}, {"seconds", 7200}};
    }
private slots:
    void playlistsHoldChannelsClipsAndStreamsWithTheirOwnRules()
    {
        fresh();
        KickClient k(&net);
        QSignalSpy edited(&k, &KickClient::listsEdited);
        QVERIFY(k.createPlaylist("", "channels").isEmpty());                         // a name is needed
        QVERIFY(k.createPlaylist("x", "videos").isEmpty());                          // a known kind is needed
        const QString favs = k.createPlaylist("  my favourites  " + QString(100, 'x'), "channels");
        QVERIFY(!favs.isEmpty());
        QCOMPARE(edited.count(), 1);                                                  // worth saving
        QVariantMap pl = k.playlists().first().toMap();
        QVERIFY(pl.value("name").toString().startsWith("my favourites"));
        QCOMPARE(pl.value("name").toString().size(), int(KickClient::kMaxNameLength)); // long names are cut
        QCOMPARE(pl.value("kind").toString(), QString("channels"));
        // channels: names or links, normalised, never twice
        QVERIFY(k.addToPlaylist(favs, {{"slug", "https://kick.com/NightOwl"}}));
        QVERIFY(!k.addToPlaylist(favs, {{"slug", "nightowl"}}));
        QVERIFY(!k.addToPlaylist(favs, {{"slug", "not a name!"}}));
        QVERIFY(k.addToPlaylist(favs, {{"slug", "loudone"}}));
        QVERIFY(k.isInPlaylist(favs, "NIGHTOWL"));
        QCOMPARE(k.playlistsHolding("loudone").size(), 1);
        QCOMPARE(k.playlists().first().toMap().value("count").toInt(), 2);
        // a clip goes in a clips playlist, a stream in a streams one, and only addresses this app may use
        const QString clips = k.createPlaylist("funny", "clips");
        const QString streams = k.createPlaylist("long ones", "streams");
        QVERIFY(k.addToPlaylist(clips, clipItem()));
        QVERIFY(!k.addToPlaylist(clips, clipItem()));                                 // not twice
        QVERIFY(!k.addToPlaylist(clips, streamItem()));                               // wrong kind
        QVERIFY(!k.addToPlaylist(streams, clipItem("clip_b")));
        QVERIFY(k.addToPlaylist(streams, streamItem()));
        QVERIFY(!k.addToPlaylist(clips, clipItem("clip_c", "https://evil.example/c.m3u8")));
        QVERIFY(!k.addToPlaylist(clips, clipItem("clip_d", "http://clips.kick.com/c.m3u8")));
        QVERIFY(!k.addToPlaylist(favs, clipItem()));                                  // a channels playlist holds channels
        QVERIFY(!k.addToPlaylist("nope", {{"slug", "x"}}));
        // rename, remove, delete
        QVERIFY(k.renamePlaylist(clips, "very funny"));
        QVERIFY(!k.renamePlaylist(clips, "   "));
        QVERIFY(!k.renamePlaylist("nope", "x"));
        QVERIFY(k.removeFromPlaylist(favs, "loudone"));
        QVERIFY(!k.removeFromPlaylist(favs, "loudone"));
        QVERIFY(k.removeFromPlaylist(clips, "clip_a"));
        QVERIFY(k.deletePlaylist(streams));
        QVERIFY(!k.deletePlaylist(streams));
        QCOMPARE(k.playlists().size(), 2);
    }
    void playlistsKeepWithinLimitsAndRespectBlocks()
    {
        fresh();
        KickClient k(&net);
        QString id;
        for (int i = 0; i < KickClient::kMaxPlaylists; ++i) { id = k.createPlaylist(QString("p%1").arg(i), "channels"); QVERIFY(!id.isEmpty()); }
        QVERIFY(k.createPlaylist("one too many", "channels").isEmpty());
        QCOMPARE(k.playlists().size(), int(KickClient::kMaxPlaylists));
        for (int i = 0; i < KickClient::kMaxItems; ++i) QVERIFY(k.addToPlaylist(id, {{"slug", QString("chan%1").arg(i)}}));
        QVERIFY(!k.addToPlaylist(id, {{"slug", "onemore"}}));
        // a blocked streamer stays hidden everywhere, and comes back when unblocked (the playlist keeps it)
        KickClient b(&net);
        const QString pl = b.createPlaylist("favs", "channels");
        b.addToPlaylist(pl, {{"slug", "alpha"}}); b.addToPlaylist(pl, {{"slug", "bravo"}});
        QCOMPARE(b.playlists().first().toMap().value("count").toInt(), 2);
        b.block("alpha");
        QCOMPARE(b.playlists().first().toMap().value("count").toInt(), 1);
        QCOMPARE(b.playlists().first().toMap().value("items").toList().first().toMap().value("slug").toString(), QString("bravo"));
        b.unblock("alpha");
        QCOMPARE(b.playlists().first().toMap().value("count").toInt(), 2);
    }
    void playlistsSurviveSavingAndAreSafeAgainstJunk()
    {
        fresh();
        KickClient k(&net);
        const QString favs = k.createPlaylist("favs", "channels");
        k.addToPlaylist(favs, {{"slug", "alpha"}}); k.addToPlaylist(favs, {{"slug", "bravo"}});
        const QString clips = k.createPlaylist("clips", "clips");
        k.addToPlaylist(clips, clipItem());
        KickClient again(&net);
        again.setListsJson(k.listsJson());
        QCOMPARE(again.playlists().size(), 2);
        QCOMPARE(again.playlists()[0].toMap().value("count").toInt(), 2);
        QCOMPARE(again.playlists()[1].toMap().value("items").toList().first().toMap().value("title").toString(), QString("a funny moment"));
        QVERIFY(again.isInPlaylist(favs, "bravo"));
        // junk in the saved file: bad kinds, nameless, duplicate ids, other sites' addresses, wrong item shapes are all left out
        QJsonArray bad;
        bad.append(QJsonObject{{"id", "a"}, {"name", "ok"}, {"kind", "channels"}, {"items", QJsonArray{"x1", "x1", "not a name!", 5, QJsonObject{}}}});
        bad.append(QJsonObject{{"id", "b"}, {"name", ""}, {"kind", "channels"}});
        bad.append(QJsonObject{{"id", "c"}, {"name", "k"}, {"kind", "videos"}});
        bad.append(QJsonObject{{"id", "a"}, {"name", "dup"}, {"kind", "channels"}});
        bad.append(QJsonObject{{"id", "d"}, {"name", "clips"}, {"kind", "clips"}, {"items", QJsonArray{
            QJsonObject{{"id", "ok"}, {"url", "https://clips.kick.com/a.m3u8"}}, QJsonObject{{"id", "evil"}, {"url", "https://evil.example/a.m3u8"}}, "string", QJsonObject{{"url", "https://clips.kick.com/z"}}}}});
        bad.append("not even an object");
        KickClient j(&net);
        j.setListsJson(QJsonObject{{"playlists", bad}});
        QCOMPARE(j.playlists().size(), 2);
        QCOMPARE(j.playlists()[0].toMap().value("count").toInt(), 1);               // only "x1", once
        QCOMPARE(j.playlists()[1].toMap().value("count").toInt(), 1);               // only the clip on Kick's own host
        j.setListsJson(QJsonObject{{"playlists", "garbage"}});
        QVERIFY(j.playlists().isEmpty());
    }
    void aChannelPlaylistShowsWhoIsLiveWhenAsked()
    {
        fresh();
        ft->handler = [](const QUrl &u) -> NetReply {
            if (u.path() == "/api/v2/channels/liveone") return ok(channelJson("liveone", true));
            if (u.path() == "/api/v2/channels/quiet") return ok(channelJson("quiet", false));
            NetReply e; e.status = 404; e.error = "the site answered 404"; return e;
        };
        KickClient k(&net);
        k.open();
        const QString id = k.createPlaylist("favs", "channels");
        k.addToPlaylist(id, {{"slug", "liveone"}}); k.addToPlaylist(id, {{"slug", "quiet"}});
        const int before = ft->asked.size();
        QCOMPARE(k.playlists().first().toMap().value("items").toList().first().toMap().value("checked").toBool(), false);   // nothing is looked up by itself
        QTest::qWait(50);
        QCOMPARE(ft->asked.size(), before);
        k.refreshPlaylist(id);
        QTRY_VERIFY(k.playlists().first().toMap().value("items").toList().first().toMap().value("checked").toBool());
        QTRY_VERIFY(k.playlists().first().toMap().value("items").toList().last().toMap().value("checked").toBool());
        QCOMPARE(k.playlists().first().toMap().value("items").toList().first().toMap().value("live").toBool(), true);
        QCOMPARE(k.playlists().first().toMap().value("items").toList().last().toMap().value("live").toBool(), false);
    }

private slots:
private slots:
    void englishOnlyKeepsTheStreamsListToEnglishAndIsSaved()
    {
        fresh();
        QStringList urls;
        ft->handler = [&urls](const QUrl &u) -> NetReply {
            urls << u.toString();
            if (u.host() == "web.kick.com") {
                QJsonArray a;
                auto add = [&](const QString &slug, const QString &lang) {
                    a.append(QJsonObject{{"id", 1}, {"title", slug}, {"viewer_count", 10},
                                         {"channel", QJsonObject{{"slug", slug}, {"username", slug}}}, {"category", QJsonObject{{"id", 1}, {"name", "x"}}},
                                         {"language", lang}, {"is_mature", false}});
                };
                add("english_one", "en"); add("japanese_one", "ja"); add("unlabelled", ""); add("english_two", "English");
                return ok(QJsonDocument(QJsonObject{{"data", QJsonObject{{"livestreams", a}, {"pagination", QJsonObject{{"next_cursor", ""}}}}}}).toJson());
            }
            if (u.path() == "/api/v2/channels/gamehopper") {
                QJsonObject o{{"slug", "gamehopper"}, {"user", QJsonObject{{"username", "gamehopper"}}}, {"chatroom", QJsonObject{{"id", 1}}}};
                o["livestream"] = QJsonObject{{"session_title", "dev"}, {"viewer_count", 3}, {"language", "Japanese"}, {"is_mature", false}};
                return ok(QJsonDocument(o).toJson());
            }
            return ok("{}");
        };
        KickClient k(&net);
        QSignalSpy edited(&k, &KickClient::listsEdited);
        k.open();
        QTRY_VERIFY(k.streams().size() >= 4);
        QStringList slugs;
        for (const QVariant &v : k.streams()) slugs << v.toMap().value("slug").toString();
        QVERIFY(slugs.contains("japanese_one"));                                      // everything, to start with
        QVERIFY(k.language().isEmpty());
        // english only: the list is asked for with language=en, and anything Kick says is not English is left out anyway
        urls.clear();
        k.setEnglishOnly(true);
        QCOMPARE(edited.count(), 1);                                                   // saved with the profile
        QCOMPARE(k.language(), QString("en"));
        QTRY_VERIFY(!urls.isEmpty());
        QVERIFY2(urls.first().contains("language=en"), qPrintable(urls.first()));
        QTRY_VERIFY(k.streams().size() >= 3);
        slugs.clear();
        for (const QVariant &v : k.streams()) slugs << v.toMap().value("slug").toString();
        QVERIFY(!slugs.contains("japanese_one"));
        QVERIFY(slugs.contains("english_one") && slugs.contains("english_two") && slugs.contains("unlabelled"));   // unlabelled: nothing to go on
        QVERIFY(!slugs.contains("gamehopper"));                                        // the developer's pinned card follows the same rule
        QVERIFY(!k.streams().isEmpty() && k.streams().first().toMap().value("developer").toBool() == false);
        // it survives saving and loading, and a language chosen by hand cannot override it
        KickClient again(&net);
        again.setListsJson(k.listsJson());
        QVERIFY(again.englishOnly());
        again.setLanguage("fr");
        QCOMPARE(again.language(), QString("en"));
        // off again: everything is back
        k.setEnglishOnly(false);
        QVERIFY(k.language().isEmpty());
        QTRY_VERIFY(k.streams().size() >= 4);
        slugs.clear();
        for (const QVariant &v : k.streams()) slugs << v.toMap().value("slug").toString();
        QVERIFY(slugs.contains("japanese_one"));
    }

private slots:
    // ---- the live stream that keeps playing after the Kick app is left ----
    void streamDockStartsPausesTheSongAndKeepsTheSameChannelPlaying()
    {
#ifdef Q_OS_ANDROID
        QSKIP("the phone has picture in picture instead");
#endif
        StreamDock d;
        bool playing = true; int paused = 0;
        d.setSongControl([&] { return playing; }, [&] { ++paused; playing = false; });
        QSignalSpy changed(&d, &StreamDock::changed);
        QVERIFY(!d.active());
        const QString good = QStringLiteral("https://a1b2.us-east-1.playback.live-video.net/api/video/v1/master.m3u8?token=abc");
        // starting pauses the song that was playing, and the channel's name is kept as typed while the slug is lower case
        QVERIFY(d.start("LumielleVT", "LumielleVT", "playing rimworld", good));
        QVERIFY(d.active() && d.slug() == "lumiellevt" && d.name() == "LumielleVT" && d.title() == "playing rimworld" && d.url() == good);
        QCOMPARE(paused, 1);
        QVERIFY(changed.size() >= 1);
        // the same channel again, with a fresh address: it keeps playing (the address is not swapped), only the words refresh
        const QString fresh = QStringLiteral("https://zz99.us-east-1.playback.live-video.net/api/video/v1/master.m3u8?token=new");
        QVERIFY(d.start("lumiellevt", "LumielleVT", "now a different game", fresh));
        QCOMPARE(d.url(), good);
        QCOMPARE(d.title(), QString("now a different game"));
        QCOMPARE(paused, 1);
        // another channel replaces it (no song is playing now, so nothing is paused)
        QVERIFY(d.start("alpha", "Alpha", "t", fresh));
        QVERIFY(d.slug() == "alpha" && d.url() == fresh);
        QCOMPARE(paused, 1);
        // refused: not secure, not a Kick video host, nothing to say who it is: nothing changes
        for (const QString &bad : {QStringLiteral("http://a.playback.live-video.net/x.m3u8"), QStringLiteral("https://evil.example/x.m3u8"),
                                   QStringLiteral("https://live-video.net.evil.example/x.m3u8"), QStringLiteral("https://u@a.live-video.net/x.m3u8"),
                                   QStringLiteral("https://a.live-video.net:8443/x.m3u8"), QString()})
            QVERIFY2(!d.start("bravo", "Bravo", "t", bad), qPrintable(bad));
        QVERIFY(!d.start("", "x", "t", good));
        QCOMPARE(d.slug(), QString("alpha"));
        // stop clears everything (also full screen and a pending "take me back"), and a second stop says nothing
        d.setFullscreen(true);
        d.requestOpen();
        QVERIFY(d.wantsOpen());
        d.stop();
        QVERIFY(!d.active() && d.url().isEmpty() && d.slug().isEmpty() && d.name().isEmpty() && !d.fullscreen() && !d.wantsOpen());
        const int n = changed.size();
        d.stop();
        QCOMPARE(changed.size(), n);
        // a song starting, or a video opening, ends it
        QVERIFY(d.start("alpha", "Alpha", "t", good));
        d.songStarted();
        QVERIFY(!d.active());
        QVERIFY(d.start("alpha", "Alpha", "t", good));
        d.videoOpened();
        QVERIFY(!d.active());
        // "take me back to the channel": asked by the dock, answered by the page
        QVERIFY(d.start("alpha", "Alpha", "t", good));
        QSignalSpy asked(&d, &StreamDock::wantsOpenChanged);
        d.requestOpen();
        QVERIFY(d.wantsOpen());
        d.openHandled();
        QVERIFY(!d.wantsOpen());
        QCOMPARE(asked.size(), 2);
    }

private slots:
    // ---- adding many channels at once from pasted text (no sign-in, nothing is sent) ----
    void pastedNamesAndLinksJoinTheFollowListWithoutAskingKick()
    {
        fresh();
        KickClient k(&net);
        ft->handler = [](const QUrl &) { return ok("{}"); };
        k.open();
        QTest::qWait(20);
        const int asked = ft->asked.size();
        QSignalSpy edited(&k, &KickClient::listsEdited);
        const QVariantMap r = k.importNames("alpha, Bravo\nhttps://kick.com/Charlie_1?x=1  kick.com/delta-4 \n  alpha  ");
        QCOMPARE(r.value("added").toInt(), 4);
        QCOMPARE(r.value("already").toInt(), 1);                                       // "alpha" twice in one paste
        QVERIFY(k.isFollowing("alpha") && k.isFollowing("bravo") && k.isFollowing("charlie_1") && k.isFollowing("delta-4"));
        QVERIFY(k.importMessage().startsWith("added 4"));
        QCOMPARE(edited.size(), 1);                                                    // worth saving
        QCOMPARE(ft->asked.size(), asked);                                             // nothing was sent
        // again: nothing new, nothing doubled, nothing saved
        const QVariantMap again = k.importNames("alpha bravo");
        QCOMPARE(again.value("added").toInt(), 0);
        QCOMPARE(again.value("already").toInt(), 2);
        QCOMPARE(edited.size(), 1);
        // a blocked streamer stays blocked, and words that are not names are said so
        QVERIFY(k.block("echo"));
        const QVariantMap mixed = k.importNames("echo foxtrot !!! this-is-way-too-long-to-be-a-kick-channel-name hello?");
        QCOMPARE(mixed.value("added").toInt(), 1);
        QCOMPARE(mixed.value("blocked").toInt(), 1);
        QCOMPARE(mixed.value("skipped").toInt(), 3);
        QVERIFY(k.isFollowing("foxtrot") && !k.isFollowing("echo"));
        QVERIFY(k.importMessage().contains("blocked") && k.importMessage().contains("not channel names"));
        // an empty paste says what to do
        k.importNames("   ");
        QVERIFY(k.importMessage().contains("paste some channel names"));
        // one paste is at most 500 words
        QStringList many; for (int i = 0; i < 700; ++i) many << QString("name%1").arg(i);
        const QVariantMap big = k.importNames(many.join(' '));
        QCOMPARE(big.value("added").toInt(), 500);
        QCOMPARE(big.value("skipped").toInt(), 200);
    }

    void pastedChannelsCanGoIntoAChannelPlaylistInstead()
    {
        fresh();
        KickClient k(&net);
        k.open();
        const QString pl = k.createPlaylist("favourites", "channels");
        const QString clips = k.createPlaylist("funny", "clips");
        QVERIFY(!pl.isEmpty() && !clips.isEmpty());
        const QVariantMap r = k.importNames("alpha bravo alpha", pl);
        QCOMPARE(r.value("added").toInt(), 2);
        QCOMPARE(r.value("already").toInt(), 1);
        QVERIFY(k.isInPlaylist(pl, "alpha") && k.isInPlaylist(pl, "bravo"));
        QVERIFY(!k.isFollowing("alpha"));                                              // the follow list was not touched
        // only a playlist of channels takes channels; a wrong or unknown one adds nothing
        QCOMPARE(k.importNames("zulu", clips).value("added").toInt(), 0);
        QVERIFY(k.importMessage().contains("playlist of channels"));
        QCOMPARE(k.importNames("zulu", "nope").value("added").toInt(), 0);
        QVERIFY(!k.isInPlaylist(clips, "zulu"));
    }

    // ---- the DeviantArt app: public RSS feeds, no account; the person's own filters ----
    void deviantArtFeedIsParsedAndOnlyKnownAddressesSurvive()
    {
        QString next;
        QByteArray xml = daRss({{"Mountain Lake", "alice", "nonadult", "a lake", "", "http://creativecommons.org/licenses/by-nc-nd/3.0/"}, {"Night Owl", "bob", "adult"}}, "https://backend.deviantart.com/rss.xml?type=deviation&amp;q=lake&amp;offset=60");
        const auto works = DeviantArtClient::parseRss(xml, &next);
        QCOMPARE(works.size(), 2);
        QCOMPARE(works[0].title, QString("Mountain Lake"));
        QCOMPARE(works[0].artist, QString("alice"));                                   // the avatar address is not the artist
        QCOMPARE(works[0].license, QString("CC BY-NC-ND"));
        QVERIFY(!works[0].mature && works[1].mature);
        QVERIFY(works[0].thumb.contains("-300.jpg"));                                  // the thumbnail nearest 300 pixels
        QVERIFY(works[0].image.contains(".jpg?token=t"));
        QCOMPARE(works[0].description, QString("a lake"));                              // no markup
        QCOMPARE(next, QString("https://backend.deviantart.com/rss.xml?type=deviation&q=lake&offset=60"));
        // an address on another host (a picture, a page or the next page) never gets through
        QByteArray bad = daRss({{"Evil", "mallory"}});
        bad.replace("https://images-wixmp-abc123.wixmp.com", "https://evil.example");
        QVERIFY(DeviantArtClient::parseRss(bad).isEmpty());                              // no usable picture: no work
        QByteArray badPage = daRss({{"Evil", "mallory"}});
        badPage.replace("https://www.deviantart.com/mallory", "https://evil.example/mallory");
        QVERIFY(DeviantArtClient::parseRss(badPage).isEmpty());
        QString n2;
        DeviantArtClient::parseRss(daRss({}, "https://evil.example/rss.xml?offset=60"), &n2);
        QVERIFY(n2.isEmpty());
        QVERIFY(DeviantArtClient::parseRss("<rss><channel><item><title>broken").isEmpty());   // broken XML: nothing, no crash
        QVERIFY(DeviantArtClient::parseRss(QByteArray()).isEmpty());
    }

    void deviantArtGatewayAllowsOnlyItsFeedAndPictureHosts()
    {
        QString why;
        QVERIFY(AppNet::urlAllowed("deviantart", QUrl("https://backend.deviantart.com/rss.xml?q=owl"), &why));
        QVERIFY(AppNet::urlAllowed("deviantart", QUrl("https://images-wixmp-abc123.wixmp.com/f/1/a.jpg"), &why));
        QVERIFY(!AppNet::urlAllowed("deviantart", QUrl("https://www.deviantart.com/x/art/y"), &why));           // pages open in the browser, never here
        QVERIFY(!AppNet::urlAllowed("deviantart", QUrl("http://backend.deviantart.com/rss.xml"), &why));
        QVERIFY(!AppNet::urlAllowed("deviantart", QUrl("https://notwixmp.com/a.jpg"), &why));                    // ends alike, is not the domain
        QVERIFY(!AppNet::urlAllowed("deviantart", QUrl("https://kick.com/"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://backend.deviantart.com/rss.xml"), &why));              // the sites are per app
    }

    void deviantArtListsAreFilteredByYourSwitchesAndBlocks()
    {
        fresh();
        net.setAllowed("deviantart", true);
        ft->handler = [](const QUrl &) {
            return ok(daRss({{"Mountain Lake", "alice"}, {"Night Owl", "bob", "adult"}, {"Spider Study", "carol", "nonadult", "a big spider"}, {"Plain Cat", "dave"}, {"Category Chart", "erin"}}));
        };
        DeviantArtClient da(&net);
        da.open();
        QTRY_VERIFY(da.works().size() > 0);
        QVERIFY(ft->asked.last().toString().contains("q=boost%3Apopular"));
        QCOMPARE(da.works().size(), 4);                                                 // the adult one is hidden at the start
        QCOMPARE(da.hiddenCount(), 1);
        da.setShowMature(true);
        QCOMPARE(da.works().size(), 5);
        QCOMPARE(da.hiddenCount(), 0);
        da.setShowMature(false);
        da.blockArtist("Alice");                                                        // case does not matter
        QCOMPARE(da.works().size(), 3);
        QVERIFY(da.isBlockedArtist("alice"));
        QVERIFY(da.blockTag("spider"));                                                 // in the description
        QVERIFY(!da.blockTag("Spider"));                                                // not twice
        QVERIFY(da.blockTag("cat"));                                                    // a whole word: "Category" stays
        QStringList titles;
        for (const QVariant &v : da.works()) titles << v.toMap().value("title").toString();
        QVERIFY2(titles == QStringList({"Category Chart"}), qPrintable(titles.join(",")));
        da.unblockArtist("alice"); da.unblockTag("spider"); da.unblockTag("cat");
        QCOMPARE(da.works().size(), 4);
        QVERIFY(!da.blockTag("   "));
        // searching a blocked word or a blocked artist asks the network nothing
        da.blockTag("owl");
        const int asked = ft->asked.size();
        da.search("cute owl");
        QVERIFY(da.message().contains("blocked"));
        QCOMPARE(ft->asked.size(), asked);
        da.blockArtist("frank");
        da.search("@frank");
        QVERIFY(da.message().contains("blocked"));
        QCOMPARE(ft->asked.size(), asked);
        da.search("@bad name!");                                                        // never becomes part of the address
        QVERIFY(da.message().contains("not an artist"));
        QCOMPARE(ft->asked.size(), asked);
        da.search("@dave");
        QVERIFY(ft->asked.last().toString().contains("q=gallery%3Adave"));
        da.search("landscape");
        QVERIFY(ft->asked.last().toString().endsWith("q=landscape"));
    }

    void deviantArtPagesLoadMoreAndErrorsAreSaidPlainly()
    {
        fresh();
        net.setAllowed("deviantart", true);
        ft->handler = [](const QUrl &u) {
            if (u.toString().contains("offset=60")) return ok(daRss({{"Second Page", "gina"}}));
            return ok(daRss({{"First Page", "hank"}}, "https://backend.deviantart.com/rss.xml?type=deviation&amp;q=boost%3Apopular&amp;offset=60"));
        };
        DeviantArtClient da(&net);
        da.open();
        QTRY_COMPARE(da.works().size(), 1);
        QVERIFY(da.canLoadMore());
        da.loadMore();
        QTRY_COMPARE(da.works().size(), 2);
        QVERIFY(!da.canLoadMore());                                                      // the second page named no next one
        ft->handler = [](const QUrl &) { NetReply r; r.error = "kick did not answer in time"; return r; };
        da.search("anything");
        QTRY_VERIFY(da.message().startsWith("could not load"));
        QCOMPARE(da.works().size(), 0);
        ft->handler = [](const QUrl &) { return ok(daRss({})); };
        da.search("nothing here");
        QTRY_VERIFY(da.message().contains("nothing found"));
        // closing drops what is on screen, and an answer still on its way is not delivered
        ft->delayMs = 100;
        ft->handler = [](const QUrl &) { return ok(daRss({{"Late", "ivy"}})); };
        da.search("late");
        da.close();
        QTest::qWait(300);
        QCOMPARE(da.works().size(), 0);
        QVERIFY(!da.isOpen());
        ft->delayMs = 0;
    }

    void deviantArtListsAreKeptInTheProfileAndOnlyWhatIsSafe()
    {
        fresh();
        DeviantArtClient da(&net);
        QSignalSpy edits(&da, &DeviantArtClient::listsEdited);
        da.setShowMature(true);
        da.blockArtist("zed"); da.blockTag("gore"); da.toggleFavouriteArtist("alice");
        QVariantMap w{{"id", "https://www.deviantart.com/alice/art/x-1"}, {"title", "X"}, {"artist", "alice"}, {"page", "https://www.deviantart.com/alice/art/x-1"}, {"thumb", "https://images-wixmp-a.wixmp.com/t.jpg"}};
        da.toggleFavouriteWork(w);
        QVERIFY(da.isFavouriteWork(w["id"].toString()));
        QVERIFY(edits.count() >= 4);
        QVariantMap bad{{"id", "evil"}, {"title", "E"}, {"page", "https://evil.example/x"}};
        da.toggleFavouriteWork(bad);                                                     // a page that is not on deviantart.com is not kept
        QVERIFY(!da.isFavouriteWork("evil"));
        const QJsonObject saved = da.listsJson();
        DeviantArtClient again(&net);
        again.setListsJson(saved);
        QVERIFY(again.showMature() && again.isBlockedArtist("zed") && again.blockedTags() == QStringList{"gore"} && again.isFavouriteArtist("alice") && again.isFavouriteWork(w["id"].toString()));
        // a guest keeps nothing, and odd saved data is ignored
        DeviantArtClient guest(&net);
        guest.setListsJson(QJsonObject{});
        QVERIFY(!guest.showMature() && guest.blockedArtists().isEmpty() && guest.favouriteWorks().isEmpty());
        guest.setListsJson(QJsonObject{{"blockedArtists", 5}, {"favouriteWorks", QJsonArray{QJsonObject{{"id", "q"}, {"page", "javascript:alert(1)"}}, 7, "x"}}, {"showMature", "yes"}});
        QVERIFY(!guest.showMature() && guest.blockedArtists().isEmpty() && guest.favouriteWorks().isEmpty());
    }

    // ---- the Lunduke news app: RSS headlines and articles; the person's own lists; read-aloud ----
    static QByteArray lkFeed()
    {
        return QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?><rss version=\"2.0\"><channel><title>Lunduke Journal</title><link>https://news.lunduke.com/</link>"
            "<item><title>Made-up story about Linux &amp; BSD</title><link>https://news.lunduke.com/2027/01/01/made-up-story/</link><guid>https://news.lunduke.com/2027/01/01/made-up-story/</guid>"
            "<pubDate>Fri, 01 Jan 2027 18:01:00 GMT</pubDate><description>Short &lt;b&gt;summary&lt;/b&gt; one.</description><category>Linux &amp; BSD</category><category>Open Source</category></item>"
            "<item><title>Politics piece</title><link>https://news.lunduke.com/2026/12/30/politics-piece/</link><pubDate>Wed, 30 Dec 2026 12:00:00 GMT</pubDate><description>About politics.</description><category>Politics</category></item>"
            "<item><title>Politics and AI</title><link>https://news.lunduke.com/2026/12/29/both/</link><pubDate>Tue, 29 Dec 2026 12:00:00 GMT</pubDate><category>AI</category><category>Politics</category></item>"
            "<item><title>Retro computing</title><link>https://news.lunduke.com/2026/12/28/retro/</link><pubDate>Mon, 28 Dec 2026 12:00:00 GMT</pubDate><category>Retro</category></item>"
            "<item><title>Off-site link</title><link>https://evil.example/x</link><category>Retro</category></item>"
            "<item><title>Insecure link</title><link>http://news.lunduke.com/plain/</link></item>"
            "<item><title></title><link>https://news.lunduke.com/no-title/</link></item>"
            "<item><title>Made-up story again</title><link>https://news.lunduke.com/2027/01/01/made-up-story/</link></item>"
            "</channel></rss>");
    }
    static QByteArray lkPage()
    {
        return QByteArray("<html><head><script>var t='<article class=\"story\"><p>'+x+'</p>';</script></head><body><header><p>site menu paragraph</p></header><article class=\"story\"><div class=\"article-layout\"><aside class=\"side\"><p class=\"crumb\">All stories</p>"
            "<section><div class=\"tags\"><a class=\"tag\" href=\"/topics/ai/\">AI</a></div></section></aside><div class=\"copy\"><h1>Made-up story about Linux &amp; BSD</h1>"
            "<p class=\"opening\">It&#x27;s the <a href=\"https://example.org/x\">opening</a> line &#8212; with a dash.</p><figure><img src=\"/i.webp\"><figcaption>A caption</figcaption></figure>"
            "<h2>A heading</h2><p>Second<br>paragraph with\n  odd   spacing.</p><ul><li>one item</li><li></li></ul><div class=\"srcbox\"><b>Primary sources:</b> a link</div></div></div></article>"
            "<footer><p>footer paragraph</p></footer></body></html>");
    }
    void lundukeFeedAndArticleAreReadLikeTheRealSite()
    {
        const auto feed = LundukeClient::parseFeed(lkFeed());
        QCOMPARE(feed.size(), 4);                                                        // off-site, insecure, title-less and repeated stories are left out
        QCOMPARE(feed[0].title, QString("Made-up story about Linux & BSD"));             // entities decoded
        QCOMPARE(feed[0].categories, (QStringList{"Linux & BSD", "Open Source"}));
        QCOMPARE(feed[0].summary, QString("Short summary one."));                        // markup in the summary is removed
        QCOMPARE(feed[0].id, feed[0].link);
        QCOMPARE(QDateTime::fromSecsSinceEpoch(feed[0].published).toUTC(), QDateTime(QDate(2027, 1, 1), QTime(18, 1), QTimeZone::utc()));
        QCOMPARE(LundukeClient::parseDate("Wed, 30 Dec 2026 12:00:00 +0200"), LundukeClient::parseDate("Wed, 30 Dec 2026 10:00:00 GMT"));
        QCOMPARE(LundukeClient::parseDate("yesterday"), qint64(0));
        QVERIFY(LundukeClient::parseFeed("<rss><channel><item><title>broken").isEmpty());
        QVERIFY(LundukeClient::parseFeed(QByteArray()).isEmpty());
        const QVariantList art = LundukeClient::parseArticle(lkPage());
        QStringList texts, kinds;
        for (const QVariant &v : art) { texts << v.toMap()["text"].toString(); kinds << v.toMap()["kind"].toString(); }
        QCOMPARE(texts, (QStringList{"It's the opening line \u2014 with a dash.", "A heading", "Second paragraph with odd spacing.", "one item"}));   // only the story: no menu, footer, side column or caption
        QCOMPARE(kinds, (QStringList{"p", "h", "p", "li"}));
        QVERIFY(LundukeClient::parseArticle("<html><p>no article tag</p></html>").isEmpty());
        QVERIFY(LundukeClient::validLink("https://news.lunduke.com/a/") && !LundukeClient::validLink("https://news.lunduke.com.evil.example/a/")
                && !LundukeClient::validLink("https://user@news.lunduke.com/a/") && !LundukeClient::validLink("http://news.lunduke.com/a/") && !LundukeClient::validLink("https://lunduke.com/a/"));
    }

    void lundukeOnlyAsksItsOwnSiteAndOnlyWhenAllowed()
    {
        QCOMPARE(AppNet::hostsFor("lunduke"), QStringList{"news.lunduke.com"});
        QVERIFY(AppNet::urlAllowed("lunduke", QUrl("https://news.lunduke.com/rss.xml")));
        QVERIFY(!AppNet::urlAllowed("lunduke", QUrl("https://news.lunduke.com.evil.example/rss.xml")));
        QVERIFY(!AppNet::urlAllowed("lunduke", QUrl("https://lunduke.com/")));
        QVERIFY(!AppNet::urlAllowed("lunduke", QUrl("http://news.lunduke.com/rss.xml")));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://news.lunduke.com/rss.xml")));   // another app cannot use it
        QVERIFY(AppNet::userAgentFor("lunduke").contains("compatible; Hop-tunes"));       // an honest name, like the other feed readers
        fresh();
        LundukeClient lk(&net);
        lk.open();                                                                         // not allowed yet: nothing is asked
        QVERIFY(lk.message().contains("not allowed"));
        QVERIFY(ft->asked.isEmpty());
        lk.close();
        net.setAllowed("lunduke", true);
        ft->handler = [](const QUrl &u) -> NetReply {
            if (u.path() == "/rss.xml") return ok(lkFeed());
            if (u.path().endsWith("made-up-story/")) return ok(lkPage());
            return ok("<html><body>nothing</body></html>");
        };
        lk.open();
        QTRY_COMPARE(lk.articles().size(), 4);
        const QString id = lk.articles().first().toMap()["id"].toString();
        QVERIFY(!lk.isRead(id));
        lk.openArticle(id);
        QTRY_VERIFY(!lk.articleLoading());
        QVERIFY(lk.isRead(id));                                                            // opening counts as read
        QCOMPARE(lk.article()["paragraphs"].toList().size(), 4);
        QVERIFY(lk.articleText().startsWith("Made-up story about Linux & BSD\n\nIt's the opening line"));
        QCOMPARE(lk.articleError(), QString());
        lk.closeArticle();
        lk.openArticle(lk.articles().at(1).toMap()["id"].toString());                      // a page without the story: a plain sentence, not a crash
        QTRY_VERIFY(!lk.articleLoading());
        QVERIFY(lk.articleError().contains("could not be read"));
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("lunduke", u), qPrintable(u.toString()));   // nothing off the list was ever asked
        // a failing site is said plainly, and closing drops an answer still on its way
        ft->handler = [](const QUrl &) { NetReply r; r.error = "the site answered 503"; return r; };
        lk.refresh();
        QTRY_VERIFY(lk.message().startsWith("could not load the headlines"));
        ft->delayMs = 100;
        ft->handler = [](const QUrl &) { return ok(lkFeed()); };
        lk.refresh();
        lk.close();
        QTest::qWait(300);
        QVERIFY(lk.articles().isEmpty() && !lk.isOpen());
        ft->delayMs = 0;
        net.setAllowed("lunduke", false);
    }

    void lundukeListsBookmarksReadFavouritesAndHiddenCategories()
    {
        fresh();
        net.setAllowed("lunduke", true);
        ft->handler = [](const QUrl &) { return ok(lkFeed()); };
        LundukeClient lk(&net);
        QSignalSpy edits(&lk, &LundukeClient::listsEdited);
        lk.open();
        QTRY_COMPARE(lk.articles().size(), 4);
        const QString a = lk.articles().at(0).toMap()["id"].toString(), pol = lk.articles().at(1).toMap()["id"].toString(),
                      both = lk.articles().at(2).toMap()["id"].toString(), retro = lk.articles().at(3).toMap()["id"].toString();
        // categories come from the feed, most used first
        QStringList names; for (const QVariant &c : lk.categories()) names << c.toMap()["name"].toString();
        QVERIFY(names.startsWith("Politics") && names.contains("Retro") && names.contains("Linux & BSD"));
        // save for later, favourite, read / unread
        lk.toggleSaved(a); lk.toggleFavourite(retro);
        QVERIFY(lk.isSaved(a) && !lk.isSaved(retro) && lk.isFavourite(retro));
        QCOMPARE(lk.savedCount(), 1); QCOMPARE(lk.favouriteCount(), 1);
        lk.setRead(a, true);
        QCOMPARE(lk.unreadCount(), 3);
        lk.setView("unread");
        QCOMPARE(lk.articles().size(), 3);
        lk.setRead(a, false);
        QCOMPARE(lk.articles().size(), 4);
        lk.setView("saved");
        QCOMPARE(lk.articles().size(), 1); QCOMPARE(lk.articles().first().toMap()["id"].toString(), a);
        lk.setView("favourites");
        QCOMPARE(lk.articles().first().toMap()["id"].toString(), retro);
        // hide a category: a story with ANY hidden category is left out of all and unread, saved and favourites still show it
        lk.setView("all");
        lk.hideCategory("politics");                                                        // (any letter case)
        QCOMPARE(lk.articles().size(), 2); QCOMPARE(lk.hiddenCount(), 2);
        QVERIFY(!lk.isRead(pol));
        lk.showCategory("POLITICS");
        QCOMPARE(lk.articles().size(), 4);
        lk.toggleSaved(pol); lk.hideCategory("Politics");
        lk.setView("saved");
        QCOMPARE(lk.articles().size(), 2);                                                  // what you saved shows whatever you hide
        lk.setView("all");
        lk.markAllRead();
        QCOMPARE(lk.unreadCount(), 0);
        QVERIFY(lk.isRead(a) && lk.isRead(retro) && !lk.isRead(pol));                       // only what was showing
        QVERIFY(edits.count() >= 8);
        // kept in the profile, restored, and a guest / odd data keeps nothing
        lk.setReadAloud(true);
        const QJsonObject saved = lk.listsJson();
        LundukeClient again(&net);
        again.setListsJson(saved);
        QVERIFY(again.isSaved(a) && again.isSaved(pol) && again.isFavourite(retro) && again.isRead(a) && again.hiddenCategories() == QStringList{"Politics"} && again.readAloud());
        again.setView("saved");
        QCOMPARE(again.articles().size(), 2);                                               // listed without the internet
        LundukeClient guest(&net);
        guest.setListsJson(QJsonObject{});
        QVERIFY(guest.savedCount() == 0 && guest.hiddenCategories().isEmpty() && !guest.readAloud());
        guest.setListsJson(QJsonObject{{"saved", QJsonArray{QJsonObject{{"id", "https://evil.example/x"}, {"link", "https://evil.example/x"}, {"title", "E"}}, 7, "x"}},
                                       {"read", QJsonArray{"javascript:alert(1)", 5}}, {"hiddenCategories", 3}, {"readAloud", "yes"}});
        QVERIFY(guest.savedCount() == 0 && !guest.isRead("javascript:alert(1)") && guest.hiddenCategories().isEmpty() && !guest.readAloud());
        net.setAllowed("lunduke", false);
    }

    void readAloudGivesTheTextToAnInstalledProgramAndNothingElse()
    {
        QTemporaryDir dir;
        const QString out = dir.filePath("heard.txt");
        SpeechService s;
        const auto none = SpeechService::Engine{};
        s.setEngineForTest(none);
        QVERIFY(!s.available());
        QVERIFY(!s.speak("hello").isEmpty());                                               // no program: a plain sentence
        QVERIFY(s.unavailableReason().contains("already installed") || s.unavailableReason().contains("Flatpak"));
        SpeechService::Engine e; e.name = "fake"; e.program = "/bin/sh"; e.args = {"-c", "cat > '" + out + "'"};
        s.setEngineForTest(e);
        QVERIFY(s.available());
        QCOMPARE(s.speak("   "), QString("there is nothing to read"));
        const QString text = "It's \"quoted\" $(touch " + dir.filePath("pwned") + ") `x` ; rm -rf / \u00e4\u00f6 \u2014";
        QCOMPARE(s.speak(text), QString());
        QTRY_VERIFY(!s.speaking());
        QFile f(out); QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), text);                                     // the text arrives as text, on stdin, exactly
        QVERIFY(!QFileInfo::exists(dir.filePath("pwned")));                                 // and is never run by a shell
        // stopping ends a long reading at once
        e.args = {"-c", "cat > /dev/null; sleep 30"};
        s.setEngineForTest(e);
        QCOMPARE(s.speak("long"), QString());
        QTRY_VERIFY(s.speaking());
        s.stop();
        QVERIFY(!s.speaking());
        // whatever this computer has, looking for an engine works and names only one of the fixed programs
        const auto found = SpeechService::findEngine();
        QVERIFY(!found.valid() || QStringList({"espeak-ng", "espeak", "say", "windows speech"}).contains(found.name));
    }

    // ---- the Internet Archive app: music, videos and books; the curator first ----
    void archiveSearchAnswersKeepOnlyMusicVideosAndBooks()
    {
        const auto items = ArchiveClient::parseSearch(iaSearch({{"good-song", "audio"}, {"a-film", "movies"}, {"a-book", "texts"}, {"game-dump", "software"}, {"bad id!", "audio"}, {"good-song", "audio"}, {"pic", "image"}}, 99));
        QStringList ids; for (const QVariant &v : items) ids << v.toMap().value("id").toString();
        QCOMPARE(ids, QStringList({"good-song", "a-film", "a-book"}));                  // never software, pictures or odd ids, and no doubles
        QCOMPARE(items.first().toMap().value("thumb").toString(), QString("https://archive.org/services/img/good-song"));
        int total = 0;
        ArchiveClient::parseSearch(iaSearch({{"x", "audio"}}, 99), &total);
        QCOMPARE(total, 99);
        QVERIFY(ArchiveClient::parseSearch("not json").isEmpty());
        const QString url = ArchiveClient::searchUrl("blue \"moon\" \\ 1959", "audio", 2, false);
        QVERIFY(url.startsWith("https://archive.org/advancedsearch.php?q="));
        QVERIFY(url.contains("page=2") && url.contains("rows=40") && url.contains("output=json"));
        QVERIFY(!url.contains("%22") && !url.contains("%5C"));                           // quotes and backslashes are taken out of what is typed
        QVERIFY(url.contains("mediatype%3Aaudio"));
        const QString cur = ArchiveClient::searchUrl("", "all", 1, true);
        QVERIFY(cur.contains("collection%3Afav-normand64") && cur.contains("rows=60"));
        QVERIFY(AppNet::urlAllowed("archive", QUrl(url)));
    }

    void archiveItemDetailsPickTracksVideosAndBooks()
    {
        // music: the MP3s in track order, not the other formats; the licence and the plain description
        QJsonArray af{iaFile("02 b.mp3", "VBR MP3", "Second", "2", "180.5"), iaFile("01 a.mp3", "VBR MP3", "First", "1/9", "3:20"), iaFile("01 a.ogg", "Ogg Vorbis"), iaFile("cover.jpg", "JPEG"), iaFile("../evil.mp3", "VBR MP3")};
        const QVariantMap a = ArchiveClient::parseDetail(iaMeta("audio", af, {{"licenseurl", "https://creativecommons.org/licenses/by-sa/4.0/"}}), "album-1");
        QCOMPARE(a.value("kind").toString(), QString("audio"));
        const QVariantList tr = a.value("tracks").toList();
        QCOMPARE(tr.size(), 2);
        QCOMPARE(tr[0].toMap().value("title").toString(), QString("First"));
        QCOMPARE(tr[1].toMap().value("url").toString(), QString("https://archive.org/download/album-1/02%20b.mp3"));
        QCOMPARE(a.value("license").toString(), QString("CC BY-SA"));
        QVERIFY(a.value("description").toString().startsWith("About & more"));
        QVERIFY(AppNet::streamUrlAllowed("archive", QUrl(tr[0].toMap().value("url").toString())));
        // only Ogg when there is no MP3
        const QVariantMap og = ArchiveClient::parseDetail(iaMeta("audio", QJsonArray{iaFile("a.ogg", "Ogg Vorbis")}), "o");
        QCOMPARE(og.value("tracks").toList().size(), 1);
        // video: h.264 first
        const QVariantMap v = ArchiveClient::parseDetail(iaMeta("movies", QJsonArray{iaFile("f.ogv", "Ogg Video"), iaFile("f.mp4", "h.264"), iaFile("f.gif", "Animated GIF")}), "film");
        QCOMPARE(v.value("videos").toList().size(), 1);
        QCOMPARE(v.value("videos").toList().first().toMap().value("name").toString(), QString("f.mp4"));
        // book: the EPUB, else the plain text, and a PDF is only noted
        const QVariantMap b = ArchiveClient::parseDetail(iaMeta("texts", QJsonArray{iaFile("b.pdf", "Text PDF"), iaFile("b_djvu.txt", "DjVuTXT"), iaFile("b.epub", "EPUB")}), "book");
        QVERIFY(b.value("epubUrl").toString().endsWith("/book/b.epub") && b.value("textUrl").toString().endsWith("b_djvu.txt") && !b.value("pdfUrl").toString().isEmpty());
        // not music, a video or a book (software), or not an item: nothing
        QVERIFY(ArchiveClient::parseDetail(iaMeta("software", QJsonArray{}), "sw").isEmpty());
        QVERIFY(ArchiveClient::parseDetail("{}", "x").isEmpty());
        QVERIFY(ArchiveClient::parseDetail(iaMeta("audio", af), "bad id").isEmpty());
    }

    void archiveShowsTheCuratorFirstWithoutDoublesAndLoadsMore()
    {
        fresh();
        net.setAllowed("archive", true);
        ft->handler = [](const QUrl &u) {
            const QString s = u.toString();
            if (s.contains("collection%3Afav-normand64")) return ok(iaSearch({{"pick-1", "audio"}, {"shared", "movies"}, {"pick-2", "texts"}}));
            if (s.contains("page=2")) return ok(iaSearch({{"more-1", "audio"}}, 41));
            return ok(iaSearch({{"popular-1", "audio"}, {"shared", "movies"}, {"popular-2", "texts"}}, 41));
        };
        ArchiveClient ia(&net);
        ia.open();
        QTRY_VERIFY(ia.items().size() > 0);
        QStringList ids; for (const QVariant &v : ia.items()) ids << v.toMap().value("id").toString();
        QCOMPARE(ids, QStringList({"pick-1", "shared", "pick-2", "popular-1", "popular-2"}));     // the curator's first, "shared" once
        QCOMPARE(ia.featuredCount(), 3);
        QVERIFY(ia.items().at(0).toMap().value("featured").toBool() && !ia.items().at(3).toMap().value("featured").toBool());
        QVERIFY(ia.canLoadMore());
        ia.loadMore();
        QTRY_COMPARE(ia.items().size(), 6);
        QCOMPARE(ia.items().last().toMap().value("id").toString(), QString("more-1"));
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("archive", u), qPrintable(u.toString()));
        // a kind filter asks again; the curator failing alone leaves the rest
        ft->handler = [](const QUrl &u) {
            if (u.toString().contains("collection%3Afav-normand64")) { NetReply r; r.error = "kick did not answer in time"; return r; }
            return ok(iaSearch({{"only-1", "texts"}}));
        };
        ia.setKind("texts");
        QTRY_COMPARE(ia.items().size(), 1);
        QCOMPARE(ia.featuredCount(), 0);
        QVERIFY(ft->asked.last().toString().contains("mediatype%3Atexts") || ft->asked.at(ft->asked.size() - 2).toString().contains("mediatype%3Atexts"));
        // the main list failing says so plainly; closing delivers nothing late
        ft->handler = [](const QUrl &) { NetReply r; r.error = "the site answered 503"; return r; };
        ia.search("anything");
        QTRY_VERIFY(ia.message().startsWith("could not load"));
        ft->delayMs = 100;
        ft->handler = [](const QUrl &) { return ok(iaSearch({{"late-1", "audio"}})); };
        ia.search("late");
        ia.close();
        QTest::qWait(300);
        QCOMPARE(ia.items().size(), 0);
        QVERIFY(!ia.isOpen());
        ft->delayMs = 0;
    }

    void archiveCuratorPageListsOnlyHisPicksAndPages()
    {
        fresh();
        net.setAllowed("archive", true);
        QStringList pages;
        ft->handler = [&pages](const QUrl &u) {
            const QString s = u.toString();
            if (!s.contains("collection%3Afav-normand64")) return ok(iaSearch({{"popular-1", "audio"}}));          // the rest of the archive must not appear on his page
            pages << (s.contains("page=2") ? "2" : "1");
            if (s.contains("page=2")) return ok(iaSearch({{"pick-3", "texts"}}, 61));
            QList<QPair<QString, QString>> l; for (int i = 0; i < 60; ++i) l.append({QString("pick-%1").arg(100 + i), "audio"});
            return ok(iaSearch(l, 61));
        };
        ArchiveClient ia(&net);
        ia.open();
        QTRY_VERIFY(ia.items().size() > 0);
        QVERIFY(!ia.curatorView());
        ia.showCurator();
        QTRY_COMPARE(ia.items().size(), 60);
        QVERIFY(ia.curatorView());
        QCOMPARE(ia.featuredCount(), 60);
        for (const QVariant &v : ia.items()) QVERIFY(v.toMap().value("featured").toBool() && v.toMap().value("id").toString() != "popular-1");
        QVERIFY(ia.canLoadMore());
        ia.loadMore();
        QTRY_COMPARE(ia.items().size(), 61);
        QVERIFY(!ia.canLoadMore());
        QCOMPARE(pages, QStringList({"1", "1", "2"}));                                  // (the first is the home list's curator row)
        ia.setKind("texts");                                                              // a kind filter keeps him on his page
        QTRY_VERIFY(ft->asked.last().toString().contains("mediatype%3Atexts"));
        QVERIFY(ia.curatorView());
        ia.search("");                                                                    // a search, or back, leaves his page
        QVERIFY(!ia.curatorView());
        ia.close();
        QVERIFY(!ia.curatorView());
    }

    void archiveOpensAnItemAndReadsABookFromAnEpubOrPlainText()
    {
        fresh();
        net.setAllowed("archive", true);
        const QByteArray epub = tinyEpub();
        const QString longText = []{ QString t; for (int i = 0; i < 60; ++i) t += QString("Paragraph %1 of the plain text book. ").arg(i).repeated(20) + "\n\n"; return t; }();
        ft->handler = [&](const QUrl &u) {
            const QString s = u.toString();
            if (s.contains("/metadata/epubbook")) return ok(iaMeta("texts", QJsonArray{iaFile("t.epub", "EPUB")}));
            if (s.contains("/metadata/textbook")) return ok(iaMeta("texts", QJsonArray{iaFile("t_djvu.txt", "DjVuTXT")}));
            if (s.contains("/metadata/nobook")) return ok(iaMeta("texts", QJsonArray{iaFile("t.pdf", "Text PDF")}));
            if (s.contains("t.epub")) return ok(epub);
            if (s.contains("t_djvu.txt")) return ok(longText.toUtf8());
            if (s.contains("collection%3Afav")) return ok(iaSearch({}));
            return ok(iaSearch({{"epubbook", "texts"}}));
        };
        ArchiveClient ia(&net);
        ia.open();
        QTRY_VERIFY(!ia.loading());
        ia.openItem("epubbook");
        QTRY_VERIFY(!ia.detail().isEmpty());
        QCOMPARE(ia.detail().value("title").toString(), QString("A Title"));
        ia.openBook();
        QTRY_VERIFY(ia.bookReady());
        QCOMPARE(ia.bookTitle(), QString("Tiny Book"));
        QCOMPARE(ia.bookChapters(), 1);
        QVERIFY(ia.chapterHtml(0).contains("bright cold day"));
        ia.closeBook();
        QVERIFY(!ia.bookReady() && ia.bookChapters() == 0);
        // plain text: split into pages, escaped
        ia.openItem("textbook");
        QTRY_VERIFY(ia.detail().value("textUrl").toString().endsWith("t_djvu.txt"));
        ia.openBook();
        QTRY_VERIFY(ia.bookReady());
        QVERIFY(ia.bookChapters() > 3);
        QCOMPARE(ia.chapterTitle(1), QString("page 2"));
        QVERIFY(ia.chapterHtml(0).startsWith("<p>Paragraph 0"));
        // a book with neither: said plainly
        ia.openItem("nobook");
        QTRY_VERIFY(ia.detail().value("pdfUrl").toString().endsWith("t.pdf"));
        ia.openBook();
        QVERIFY(ia.bookError().contains("archive.org"));
        QVERIFY(!ia.bookReady());
        ia.close();
    }

    void archiveFavouritesStayInTheProfileAndOnlyForWhatIsSafe()
    {
        fresh();
        ArchiveClient ia(&net);
        QSignalSpy edits(&ia, &ArchiveClient::listsEdited);
        ia.toggleFavourite({{"id", "song-1"}, {"title", "A Song"}, {"creator", "Someone"}, {"kind", "audio"}});
        ia.toggleFavourite({{"id", "game"}, {"title", "A Game"}, {"kind", "software"}});            // not music, a video or a book
        ia.toggleFavourite({{"id", "bad id"}, {"title", "x"}, {"kind", "audio"}});
        QCOMPARE(ia.favourites().size(), 1);
        QVERIFY(ia.isFavourite("song-1") && !ia.isFavourite("game"));
        QCOMPARE(edits.count(), 1);
        ArchiveClient again(&net);
        again.setListsJson(ia.listsJson());
        QVERIFY(again.isFavourite("song-1"));
        ia.toggleFavourite({{"id", "song-1"}, {"kind", "audio"}});
        QVERIFY(!ia.isFavourite("song-1"));
        ArchiveClient guest(&net);
        guest.setListsJson(QJsonObject{});
        QVERIFY(guest.favourites().isEmpty());
        guest.setListsJson(QJsonObject{{"favourites", QJsonArray{QJsonObject{{"id", "../x"}, {"kind", "audio"}}, 5, "s"}}});
        QVERIFY(guest.favourites().isEmpty());
        QVERIFY(AppNet::streamUrlAllowed("archive", QUrl("https://ia800000.us.archive.org/1/items/x/a.mp3")));
        QVERIFY(!AppNet::streamUrlAllowed("archive", QUrl("https://evil.example/a.mp3")));
        QVERIFY(!AppNet::streamUrlAllowed("archive", QUrl("http://archive.org/a.mp3")));
        QVERIFY(!AppNet::streamUrlAllowed("archive", QUrl("https://notarchive.org/a.mp3")));
    }

    void thereIsNoSignInAndTheGatewayOnlyEverGets()
    {
        QString why;
        const NetLimits plain;
        // the sign-in sites of an earlier version are not on any list: a request to them is refused, and nothing here can post or carry a token
        QVERIFY(!AppNet::hostsFor("kick").contains("id.kick.com") && !AppNet::hostsFor("kick").contains("api.kick.com"));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://id.kick.com/oauth/authorize"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://api.kick.com/public/v1/users"), &why));
        fresh();
        int hits = 0;
        ft->handler = [&hits](const QUrl &) { ++hits; return NetReply(); };
        NetReply got; bool done = false;
        net.get("kick", QUrl("https://id.kick.com/oauth/token"), [&](NetReply r) { got = r; done = true; }, plain);
        QVERIFY(done && !got.error.isEmpty() && hits == 0);
        done = false;
        net.get("kick", QUrl("https://api.kick.com/public/v1/users"), [&](NetReply r) { got = r; done = true; }, plain);
        QVERIFY(done && !got.error.isEmpty() && hits == 0);
    }

    void anOldSavedSignInIsNeitherReadNorKept()
    {
        fresh();
        KickClient k(&net);
        // an earlier version kept a sign-in token in the profile: it is ignored, and the next save leaves it out
        k.setListsJson(QJsonObject{{"account", QJsonObject{{"token", "tok-OLD-SECRET"}, {"name", "me"}}}, {"following", QJsonArray{"keep_me"}}});
        QVERIFY(k.isFollowing("keep_me"));
        const QJsonObject saved = k.listsJson();
        QVERIFY(!saved.contains("account"));
        QVERIFY(!QJsonDocument(saved).toJson().contains("tok-OLD-SECRET"));
    }

    // ---- searching by name: closest first, and phrases Kick finds nothing for ----
    void searchResultsAreRankedByHowCloseTheNameIs()
    {
        QVERIFY(KickClient::nameScore("Lumielle", "lumielle") > KickClient::nameScore("Lumielle", "lumiellevt"));      // exact beats longer
        QVERIFY(KickClient::nameScore("lumie", "lumiere") > KickClient::nameScore("lumie", "lumiellevt"));            // shorter name that starts the same
        QVERIFY(KickClient::nameScore("lumie", "lumiellevt") > KickClient::nameScore("lumie", "sharelylumielle"));    // starts with beats contains
        QVERIFY(KickClient::nameScore("lumie", "sharelylumielle") > KickClient::nameScore("lumie", "unrelated"));     // contains beats nothing in common
        QVERIFY(KickClient::nameScore("Lumielle vtuber", "lumiellevt") > KickClient::nameScore("Lumielle vtuber", "sharelylumielle"));   // name + extra word
        QVERIFY(KickClient::nameScore("lumielle", "lumielel") > KickClient::nameScore("lumielle", "zzzzzzzz"));       // a near spelling beats nonsense
        QCOMPARE(KickClient::nameScore("", "x"), 0);
        QVariantList l;
        for (const char *s : {"sharelylumielle", "lumiellevt", "unrelated", "lumielle", "llumiellee"})
            l.append(QVariantMap{{"slug", s}, {"name", QString(s).toUpper()}});
        KickClient::rankByName(&l, "lumielle");
        QStringList order; for (const QVariant &v : l) order << v.toMap().value("slug").toString();
        QCOMPARE(order.first(), QString("lumielle"));
        QCOMPARE(order.at(1), QString("lumiellevt"));
        QCOMPARE(order.last(), QString("unrelated"));
    }
    void aPhraseKickFindsNothingForIsSearchedByItsLongestWord()
    {
        fresh();
        QStringList words;
        ft->handler = [&words](const QUrl &u) -> NetReply {
            if (u.path() == "/api/search") {
                const QString w = QUrlQuery(u).queryItemValue("searched_word", QUrl::FullyDecoded);
                words << w;
                if (w == "Lumielle") return ok("{\"channels\":[{\"slug\":\"sharelylumielle\",\"user\":{\"username\":\"SharelyLumielle\"}},{\"slug\":\"lumiellevt\",\"user\":{\"username\":\"LumielleVT\"},\"isLive\":false},{\"slug\":\"lumielle\",\"user\":{\"username\":\"Lumielle\"}}],\"categories\":[]}");
                return ok("{\"channels\":[],\"categories\":[]}");
            }
            return ok("{}");
        };
        KickClient k(&net);
        k.open();
        k.search("Lumielle vtuber");
        QTRY_VERIFY(!k.streams().isEmpty());
        QCOMPARE(words, (QStringList{"Lumielle vtuber", "Lumielle"}));                  // the phrase first, then its longest word
        QCOMPARE(k.streams().first().toMap().value("slug").toString(), QString("lumiellevt"));      // closest to what was typed first
        QCOMPARE(k.streams().last().toMap().value("slug").toString(), QString("sharelylumielle"));
        // typing on: a stale answer never replaces a newer search
        words.clear();
        k.search("lum");
        k.search("lumi");
        QTRY_VERIFY(words.contains("lumi"));
        QCOMPARE(k.query(), QString("lumi"));
        // clearing the box goes back to the live list
        k.search("");
        QVERIFY(k.query().isEmpty());
    }

private slots:
    // ---- your own category chips ----
    void yourOwnCategoryChipsReplaceKicksPopularOnesAndAreKept()
    {
        fresh();
        ft->handler = [](const QUrl &u) -> NetReply {
            if (u.path().startsWith("/api/v1/subcategories"))
                return ok("{\"data\":[{\"id\":15,\"name\":\"Just Chatting\",\"slug\":\"jc\"},{\"id\":3,\"name\":\"Grand Theft Auto V\",\"slug\":\"gta\"},{\"id\":9,\"name\":\"Minecraft\",\"slug\":\"mc\"}]}");
            if (u.path() == "/api/search") {
                const QString w = QUrlQuery(u).queryItemValue("searched_word").toLower();
                QJsonArray cats;
                if (QString("palworld").contains(w)) cats.append(QJsonObject{{"id", 7234}, {"category_id", 1}, {"name", "Palworld"}, {"is_mature", false}});
                if (QString("pal's adult game").contains(w)) cats.append(QJsonObject{{"id", 55}, {"name", "Pal's Adult Game"}, {"is_mature", true}});
                return ok(QJsonDocument(QJsonObject{{"channels", QJsonArray{}}, {"categories", cats}}).toJson());
            }
            return ok("{\"data\":{\"livestreams\":[],\"pagination\":{\"next_cursor\":\"\"}}}");
        };
        KickClient k(&net);
        QSignalSpy edited(&k, &KickClient::listsEdited);
        k.open();
        QTRY_COMPARE(k.chips().size(), 3);
        QVERIFY(!k.categoriesCustom());                                                  // Kick's popular ones to start with
        auto ids = [&] { QList<int> l; for (const QVariant &v : k.chips()) l << v.toMap().value("id").toInt(); return l; };
        // taking one away starts from what is shown, and the list is yours from then on
        k.unpinCategory(3);
        QVERIFY(k.categoriesCustom());
        QCOMPARE(ids(), (QList<int>{15, 9}));
        QCOMPARE(edited.count(), 1);
        // the category search finds games by name; a one-letter search asks nothing
        const int before = ft->asked.size();
        k.searchCategories("p");
        QCOMPARE(ft->asked.size(), before);
        k.searchCategories("pal");
        QTRY_VERIFY(!k.categoryResults().isEmpty());
        QCOMPARE(k.categoryResults().first().toMap().value("name").toString(), QString("Palworld"));
        QVERIFY(k.categoryResults().last().toMap().value("mature").toBool());
        QVERIFY(k.pinCategory(7234, "Palworld"));
        QVERIFY(!k.pinCategory(7234, "Palworld"));                                        // not twice
        QVERIFY(!k.pinCategory(0, "x") && !k.pinCategory(5, "  "));
        QCOMPARE(ids(), (QList<int>{15, 9, 7234}));
        // moving: earlier / later, never off the ends
        k.movePinnedCategory(7234, -1);
        QCOMPARE(ids(), (QList<int>{15, 7234, 9}));
        k.movePinnedCategory(15, -1);
        QCOMPARE(ids(), (QList<int>{15, 7234, 9}));
        k.movePinnedCategory(9, 1);
        QCOMPARE(ids(), (QList<int>{15, 7234, 9}));
        // a category that was filtering the list and is taken away stops filtering
        k.setCategoryId(7234);
        k.unpinCategory(7234);
        QCOMPARE(k.categoryId(), 0);
        QCOMPARE(ids(), (QList<int>{15, 9}));
        // limits
        for (int i = 0; i < 40; ++i) k.pinCategory(1000 + i, QString("c%1").arg(i));
        QCOMPARE(k.chips().size(), int(KickClient::kMaxPinned));
        // saved with the profile and restored; junk is left out
        KickClient again(&net);
        again.setListsJson(k.listsJson());
        QVERIFY(again.categoriesCustom());
        QCOMPARE(again.chips().size(), int(KickClient::kMaxPinned));
        QCOMPARE(again.chips().first().toMap().value("id").toInt(), 15);
        again.setListsJson(QJsonObject{{"pinnedCategories", QJsonObject{{"custom", true}, {"items", QJsonArray{
            QJsonObject{{"id", 7}, {"name", "ok"}}, QJsonObject{{"id", 7}, {"name", "dup"}}, QJsonObject{{"id", -2}, {"name", "neg"}}, QJsonObject{{"id", 8}, {"name", ""}}, "junk"}}}}});
        QCOMPARE(again.chips().size(), 1);
        // an emptied own list stays empty (it does not quietly bring Kick's back); reset does
        again.unpinCategory(7);
        QVERIFY(again.categoriesCustom() && again.chips().isEmpty());
        again.resetCategories();
        QVERIFY(!again.categoriesCustom());
        k.resetCategories();
        QVERIFY(!k.categoriesCustom());
        QCOMPARE(ids(), (QList<int>{15, 3, 9}));
    }

private slots:
private slots:
    // ---- search by game (live streams playing it), and pictures that stay ----
    void searchingAGameShowsTheStreamsPlayingItFirst()
    {
        fresh();
        QStringList urls;
        ft->handler = [&urls](const QUrl &u) -> NetReply {
            urls << u.toString();
            if (u.path() == "/api/search") {
                return ok("{\"channels\":[{\"slug\":\"palworld52\",\"user\":{\"username\":\"Palworld52\",\"profilePic\":\"https://files.kick.com/a.webp\"}},{\"slug\":\"gamerx\",\"user\":{\"username\":\"GamerX\"}}],"
                          "\"categories\":[{\"id\":7234,\"name\":\"Palworld\"},{\"id\":99,\"name\":\"Minecraft\"}]}");
            }
            if (u.host() == "web.kick.com") {
                const QString cat = QUrlQuery(u).queryItemValue("category_id");
                if (cat == "7234") return ok(streamsJson({"pal_streamer_one", "pal_streamer_two", "gamerx"}, ""));
                return ok(streamsJson({"someone"}, ""));
            }
            return ok("{}");
        };
        KickClient k(&net);
        k.open();
        QTRY_VERIFY(!k.streams().isEmpty());
        urls.clear();
        k.search("Palworld");
        QTRY_COMPARE(k.searchCategory(), QString("Palworld"));
        QStringList slugs; for (const QVariant &v : k.streams()) slugs << v.toMap().value("slug").toString();
        // the streams playing it come first (most viewers first, with their pictures), then the channels with a similar name; nobody twice
        QCOMPARE(slugs, (QStringList{"pal_streamer_one", "pal_streamer_two", "gamerx", "palworld52"}));
        QVERIFY(!k.streams().first().toMap().value("thumb").toString().isEmpty());
        QVERIFY(!k.streams().first().toMap().value("title").toString().isEmpty());
        bool askedPalworld = false, askedMinecraft = false;
        for (const QString &u : urls) { if (u.contains("category_id=7234")) askedPalworld = true; if (u.contains("category_id=99")) askedMinecraft = true; }
        QVERIFY(askedPalworld && !askedMinecraft);                                       // only the category that matches what was typed
        // part of the name finds it too ("pal" starts "Palworld"); something unrelated does not ask for a category at all
        urls.clear();
        k.search("pal");
        QTRY_COMPARE(k.searchCategory(), QString("Palworld"));
        urls.clear();
        ft->handler = [&urls](const QUrl &u) -> NetReply {
            urls << u.toString();
            if (u.path() == "/api/search") return ok("{\"channels\":[{\"slug\":\"zzzz1\",\"user\":{\"username\":\"zzzz1\"}}],\"categories\":[{\"id\":99,\"name\":\"Minecraft\"}]}");
            return ok(streamsJson({"someone"}, ""));
        };
        k.search("zzzz");
        QTRY_VERIFY(!k.streams().isEmpty());
        QTest::qWait(60);
        QVERIFY(k.searchCategory().isEmpty());
        for (const QString &u : urls) QVERIFY2(!u.contains("category_id"), qPrintable(u));
        QCOMPARE(k.streams().first().toMap().value("slug").toString(), QString("zzzz1"));
        // english only reaches the category request too
        ft->handler = [&urls](const QUrl &u) -> NetReply {
            urls << u.toString();
            if (u.path() == "/api/search") return ok("{\"channels\":[],\"categories\":[{\"id\":7234,\"name\":\"Palworld\"}]}");
            return ok(streamsJson({"a_stream"}, ""));
        };
        k.setEnglishOnly(true);
        urls.clear();
        k.search("palworld");
        QTRY_COMPARE(k.searchCategory(), QString("Palworld"));
        bool english = false; for (const QString &u : urls) if (u.contains("category_id=7234") && u.contains("language=en")) english = true;
        QVERIFY(english);
        // clearing the search clears it
        k.search("");
        QVERIFY(k.searchCategory().isEmpty());
    }
    void liveSearchResultsKeepTheirPictures()
    {
        fresh();
        int channelLookups = 0;
        ft->handler = [&channelLookups](const QUrl &u) -> NetReply {
            if (u.path() == "/api/search")
                return ok("{\"channels\":[{\"slug\":\"eu_vtuber\",\"isLive\":true,\"user\":{\"username\":\"EU_Vtuber\"}},{\"slug\":\"alpha\",\"isLive\":true,\"user\":{\"username\":\"Alpha\"}},"
                          "{\"slug\":\"starvtuber\",\"isLive\":false,\"user\":{\"username\":\"StarVtuber\",\"profilePic\":\"https://files.kick.com/s.webp\"}}],\"categories\":[]}");
            if (u.path() == "/api/v2/channels/eu_vtuber") { ++channelLookups; return ok(channelJson("eu_vtuber", true)); }
            if (u.host() == "web.kick.com") return ok(streamsJson({"alpha", "bravo"}, ""));      // the ordinary live list: alpha is in it, with its picture
            return ok("{}");
        };
        KickClient k(&net);
        k.open();
        QTRY_VERIFY(k.streams().size() >= 2);                                              // (the list was seen: alpha's picture is known now)
        k.search("vtuber");
        QTRY_VERIFY(k.streams().size() == 3);
        auto entry = [&](const QString &slug) { for (const QVariant &v : k.streams()) if (v.toMap().value("slug").toString() == slug) return v.toMap(); return QVariantMap(); };
        QVERIFY(!entry("alpha").value("thumb").toString().isEmpty());                      // known from the list: no lookup needed
        QTRY_VERIFY(!entry("eu_vtuber").value("thumb").toString().isEmpty());              // live and unknown: looked up, and it appears
        QCOMPARE(channelLookups, 1);
        QVERIFY(entry("starvtuber").value("thumb").toString().isEmpty());                  // offline: no stream picture, its avatar is shown instead
        QVERIFY(!entry("starvtuber").value("avatar").toString().isEmpty());
        // typing on and clearing keeps what was learned: the next search shows it at once, with no new lookup
        k.search("vtuber2");
        k.search("vtuber");
        QTRY_VERIFY(k.streams().size() == 3);
        QVERIFY(!entry("eu_vtuber").value("thumb").toString().isEmpty());
        QCOMPARE(channelLookups, 1);
    }

private slots:
private slots:
    void downloadPicturesStayAndComeBackWhenMissing()
    {
        Rig r; rig(r, 3);
        QVariantMap info = streamInfo("s1");
        info["thumb"] = "https://images.kick.com/video_thumbnails/x/thumb.png";
        QSignalSpy finished(r.dl.get(), &OfflineDownloads::finished);
        QCOMPARE(r.dl->enqueue(info), QString());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QTRY_VERIFY(!r.dl->thumbPath("s1").isEmpty());                                    // the picture is kept with the download
        QVERIFY(QImage(r.dl->thumbPath("s1")).width() > 0);
        QCOMPARE(r.dl->item("s1").value("thumbUrl").toString(), info.value("thumb").toString());
        // lost (or never fetched): the next time the app opens it is asked for again, so the list never shows a blank tile for long
        QFile::remove(r.dl->thumbPath("s1"));
        QVERIFY(r.dl->thumbPath("s1").isEmpty());
        r.dl->reload();
        QTRY_VERIFY(!r.dl->thumbPath("s1").isEmpty());
        // a recording keeps its channel's picture too
        Rig rec; LiveRig lv; liveRig(rec, lv);
        QVariantMap ri = recInfo("rec-1");
        ri["thumb"] = "https://images.kick.com/video_thumbnails/x/thumb.png";
        QCOMPARE(rec.dl->startRecording(ri), QString());
        QTRY_VERIFY(!rec.dl->thumbPath("rec-1").isEmpty());
        rec.dl->stopRecording("rec-1");
    }

private slots:
private slots:
    void aSearchKeepsGameStreamsAndChannelNamesApart()
    {
        fresh();
        QStringList urls;
        ft->handler = [&urls](const QUrl &u) -> NetReply {
            urls << u.toString();
            if (u.path() == "/api/search")
                return ok("{\"channels\":[{\"slug\":\"palworld52\",\"user\":{\"username\":\"Palworld52\"}},{\"slug\":\"gamerx\",\"user\":{\"username\":\"GamerX\"}}],\"categories\":[{\"id\":7234,\"name\":\"Palworld\"}]}");
            if (u.host() == "web.kick.com" && QUrlQuery(u).queryItemValue("category_id") == "7234") return ok(streamsJson({"pal_one", "pal_two", "gamerx"}, ""));
            if (u.host() == "web.kick.com") return ok(streamsJson({"someone"}, ""));
            return ok("{}");
        };
        KickClient k(&net);
        k.open();
        QTRY_VERIFY(!k.streams().isEmpty());
        k.search("Palworld");
        QTRY_COMPARE(k.gameStreams().size(), 3);
        auto slugs = [](const QVariantList &l) { QStringList o; for (const QVariant &v : l) o << v.toMap().value("slug").toString(); return o; };
        // everything (the start): streams playing it first, then channels named like it, nobody twice
        QCOMPARE(k.searchScope(), QString("all"));
        QCOMPARE(slugs(k.gameStreams()), (QStringList{"pal_one", "pal_two", "gamerx"}));
        QCOMPARE(slugs(k.channelResults()), (QStringList{"palworld52"}));
        QCOMPARE(slugs(k.streams()), (QStringList{"pal_one", "pal_two", "gamerx", "palworld52"}));
        const int asked = urls.size();
        // only the streams playing a game
        k.setSearchScope("streams");
        QCOMPARE(slugs(k.streams()), (QStringList{"pal_one", "pal_two", "gamerx"}));
        QVERIFY(k.channelResults().isEmpty());
        // only channels by name (all of them, including one that is also streaming the game)
        k.setSearchScope("channels");
        QCOMPARE(slugs(k.streams()), (QStringList{"palworld52", "gamerx"}));
        QVERIFY(k.gameStreams().isEmpty());
        QCOMPARE(slugs(k.channelResults()), (QStringList{"palworld52", "gamerx"}));
        k.setSearchScope("nonsense");                                                 // anything else means everything
        QCOMPARE(k.searchScope(), QString("all"));
        QCOMPARE(urls.size(), asked);                                                 // changing the view asks nobody
        // a blocked streamer is left out of both kinds
        k.block("gamerx");
        QCOMPARE(slugs(k.gameStreams()), (QStringList{"pal_one", "pal_two"}));
        QCOMPARE(slugs(k.channelResults()), (QStringList{"palworld52"}));
        k.unblock("gamerx");
        // clearing the search puts the scope back to everything
        k.setSearchScope("streams");
        k.search("");
        QCOMPARE(k.searchScope(), QString("all"));
        QVERIFY(k.gameStreams().isEmpty());
    }

private slots:
    // A real clip, from the real servers, only when asked for: HOPTUNES_LIVE_KICK=<channel with clips>. Not run in CI.
    void liveClipDownloadAgainstTheRealServers()
    {
        const QString slug = qEnvironmentVariable("HOPTUNES_LIVE_KICK");
        if (slug.isEmpty()) QSKIP("set HOPTUNES_LIVE_KICK=<channel> to try the real servers");
        QNetworkProxyFactory::setUseSystemConfiguration(true);
        AppNet realNet;                                                    // the real transport
        realNet.setAllowed("kick", true);
        realNet.open("kick");
        KickClient k(&realNet);
        k.open();
        k.openChannel(slug);
        QTRY_VERIFY_WITH_TIMEOUT(!k.channel().value("loading").toBool(), 20000);
        k.loadClips();
        QTRY_VERIFY_WITH_TIMEOUT(!k.clips().isEmpty(), 20000);
        const QVariantMap clip = k.clips().first().toMap();
        QTemporaryDir tmp;
        OfflineStore store;
        store.setDefaultBase(tmp.filePath("offline"));
        store.setProfileId("live");
        OfflineDownloads dl(&realNet, &store);
        QSignalSpy finished(&dl, &OfflineDownloads::finished);
        QVariantMap info = clip;
        info["channel"] = slug;
        QCOMPARE(dl.enqueue(info), QString());
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1 || dl.item(clip.value("id").toString()).value("state").toString() == "failed", 120000);
        const QVariantMap it = dl.item(clip.value("id").toString());
        qInfo() << "live clip:" << it.value("state") << it.value("error") << it.value("bytes") << clip.value("title");
        QCOMPARE(it.value("state").toString(), QString("done"));
        const QByteArray data = readAll(dl.videoPath(clip.value("id").toString()));
        QVERIFY(data.size() > 10000);
        QCOMPARE(uchar(data[0]), uchar(0x47));                             // an MPEG-TS packet starts with the sync byte
        QCOMPARE(uchar(data[188]), uchar(0x47));
        QFile::copy(dl.videoPath(clip.value("id").toString()), qEnvironmentVariable("HOPTUNES_LIVE_OUT", tmp.filePath("clip-copy.ts")));
    }
    // A real live stream, only when asked for: HOPTUNES_LIVE_KICK=<a channel that is live now>. Records ~15 s. Not run in CI.
    void liveRecordingAgainstTheRealServers()
    {
        const QString slug = qEnvironmentVariable("HOPTUNES_LIVE_KICK");
        if (slug.isEmpty()) QSKIP("set HOPTUNES_LIVE_KICK=<live channel> to try the real servers");
        QNetworkProxyFactory::setUseSystemConfiguration(true);
        AppNet realNet;
        realNet.setAllowed("kick", true);
        realNet.open("kick");
        KickClient k(&realNet);
        k.open();
        k.openChannel(slug);
        QTRY_VERIFY_WITH_TIMEOUT(!k.channel().value("loading").toBool(), 20000);
        const QString addr = k.channel().value("playbackUrl").toString();
        if (addr.isEmpty()) QSKIP("that channel is not live right now");
        QTemporaryDir tmp;
        OfflineStore store;
        store.setDefaultBase(tmp.filePath("offline"));
        store.setProfileId("live");
        OfflineDownloads dl(&realNet, &store);
        QCOMPARE(dl.startRecording({{"id", "rec-live"}, {"title", "t"}, {"channel", slug}, {"url", addr}, {"maxHeight", 480}}), QString());
        QTest::qWait(15000);
        dl.stopRecording("rec-live");
        const QVariantMap it = dl.item("rec-live");
        qInfo() << "live recording:" << it.value("state") << it.value("error") << it.value("bytes") << it.value("seconds") << it.value("quality");
        QCOMPARE(it.value("state").toString(), QString("done"));
        const QByteArray data = readAll(dl.videoPath("rec-live"));
        QVERIFY(data.size() > 50000);
        QCOMPARE(uchar(data[0]), uchar(0x47));
        QCOMPARE(uchar(data[188]), uchar(0x47));
        QFile::copy(dl.videoPath("rec-live"), qEnvironmentVariable("HOPTUNES_LIVE_OUT", tmp.filePath("rec-copy.ts")));
    }

    // ---- SteamGridDB: cover search with the person's own key ----

    // ---- the health lights above the apps grid ----
    void healthLightsAskOnlyAllowedAppsAndOnlyWhileWatching()
    {
        fresh();
        for (const char *a : {"kick", "archive", "deviantart"}) net.setAllowed(a, false);   // (fresh() allowed kick, other tests others: start from nothing allowed)
        ft->handler = [](const QUrl &) { return ok("{}"); };
        AppHealth h(&net);
        auto state = [&](const char *id) { return h.stateOf(id); };
        QCOMPARE(h.items().size(), 3);
        QCOMPARE(h.items().at(0).toMap().value("id").toString(), QString("archive"));      // the order: internet archive, kick, deviantart
        QCOMPARE(h.items().at(1).toMap().value("id").toString(), QString("kick"));
        QCOMPARE(h.items().at(2).toMap().value("id").toString(), QString("deviantart"));
        h.setWatching(true);
        QCOMPARE(state("archive"), QString("off"));
        QCOMPARE(state("kick"), QString("off"));
        QTest::qWait(100);
        QCOMPARE(ft->asked.size(), 0);                                   // nothing is asked for an app that is not allowed
        QVERIFY(h.items().at(0).toMap().value("text").toString().contains("not allowed"));

        net.setAllowed("archive", true);                                 // allowing one starts its light, only its own
        QTRY_COMPARE(state("archive"), QString("good"));
        QCOMPARE(ft->asked.size(), 1);
        QCOMPARE(ft->asked.first().host(), QString("archive.org"));
        QCOMPARE(state("deviantart"), QString("off"));
        QVERIFY(net.contacted("archive").isEmpty());                     // a health question is not listed as the app's own contact

        h.setWatching(false);                                            // off the apps screen: nothing more is asked
        const int before = ft->asked.size();
        net.setAllowed("kick", true);
        QTest::qWait(150);
        QCOMPARE(ft->asked.size(), before);
        QCOMPARE(state("kick"), QString("unknown"));                     // allowed but not yet checked: a neutral light, not a green one
    }

    void healthLightsTellUpFromSlowFromDown()
    {
        QCOMPARE(AppHealth::stateFrom({}), QString());
        QCOMPARE(AppHealth::stateFrom({0}), QString("good"));
        QCOMPARE(AppHealth::stateFrom({0, 1}), QString("slow"));
        QCOMPARE(AppHealth::stateFrom({2}), QString("slow"));            // one failure is not "down"
        QCOMPARE(AppHealth::stateFrom({2, 2}), QString("slow"));
        QCOMPARE(AppHealth::stateFrom({2, 2, 2}), QString("down"));
        NetReply r; r.status = 200;
        QCOMPARE(AppHealth::classify(r, 100), 0);
        QCOMPARE(AppHealth::classify(r, 9000), 1);
        r.status = 404; QCOMPARE(AppHealth::classify(r, 100), 0);        // the site answered
        r.status = 403; QCOMPARE(AppHealth::classify(r, 100), 1);
        r.status = 429; QCOMPARE(AppHealth::classify(r, 100), 1);
        r.status = 503; QCOMPARE(AppHealth::classify(r, 100), 2);
        r.status = 0;   QCOMPARE(AppHealth::classify(r, 100), 2);

        fresh();
        net.setAllowed("deviantart", true);
        ft->handler = [](const QUrl &) { NetReply x; x.status = 503; x.error = "the site answered 503"; return x; };
        AppHealth h(&net);
        h.setIntervalMs(30);
        h.setWatching(true);
        QTRY_COMPARE_WITH_TIMEOUT(h.stateOf("deviantart"), QString("down"), 8000);
        ft->handler = [](const QUrl &) { return ok("<rss/>"); };
        QTRY_COMPARE_WITH_TIMEOUT(h.stateOf("deviantart"), QString("good"), 8000);   // three good answers clear it
    }

    void deviantArtIntroducesItselfHonestlyAndAKeepAwayAnswerIsSaidPlainly()
    {
        const QByteArray ua = AppNet::userAgentFor("deviantart");
        QVERIFY(ua.startsWith("Mozilla/5.0 (compatible; Hop-tunes/"));      // not a bare "Mozilla/5.0", and not a pretend Chrome
        QVERIFY(ua.contains("github.com/theStyleWithin/Hop-tunes"));
        QVERIFY(!ua.contains("Chrome") && !ua.contains("Safari"));
        QVERIFY(AppNet::acceptFor("deviantart").startsWith("application/rss+xml"));
        QCOMPARE(AppNet::userAgentFor("kick"), AppNet::userAgent());         // the other apps are untouched

        fresh();
        net.setAllowed("deviantart", true);
        ft->handler = [](const QUrl &) { NetReply r; r.status = 403; r.error = "the site answered 403"; return r; };
        DeviantArtClient da(&net);
        da.open();
        QTRY_VERIFY(da.message().contains("not answering right now"));
        QVERIFY(da.message().contains("403"));
        QTest::qWait(300);
        QCOMPARE(ft->asked.size(), 1);                                      // asked once: nothing is retried behind the person's back
        QVERIFY(ft->agents.first().startsWith("Mozilla/5.0 (compatible; Hop-tunes/"));
    }

    void coresComeOnlyFromLibretrosServerAfterYes()
    {
        QCOMPARE(AppNet::hostsFor("cores"), QStringList{"buildbot.libretro.com"});
        QString why;
        QVERIFY(!AppNet::urlAllowed("cores", QUrl("https://github.com/x/mgba_libretro.so.zip"), &why));
        QVERIFY(!AppNet::urlAllowed("cores", QUrl("http://buildbot.libretro.com/x"), &why));
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://buildbot.libretro.com/x")));            // the other apps cannot reach it
        QTemporaryDir tmp;
        AppNet gw;
        auto t = std::make_unique<FakeTransport>();
        FakeTransport *f = t.get();
        gw.setTransport(std::move(t));
        CoreClient c(&gw);
        c.setFolder(tmp.path());
        QVERIFY(!c.download("mgba").isEmpty());                                                     // not allowed yet: nothing goes out
        QCOMPARE(f->asked.size(), 0);
        gw.setAllowed("cores", true);
        QVERIFY(!c.download("not_a_core").isEmpty());
        QVERIFY(!c.download("../mgba").isEmpty());
        QCOMPARE(f->asked.size(), 0);
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
        if (CoreCatalog::buildbotPlatform().isEmpty()) QSKIP("no build for this computer");
        // a good download is kept
        f->handler = [](const QUrl &) { return ok(storedZip("mgba_libretro.so", QByteArray("\x7f" "ELF", 4) + QByteArray(64, 'x'))); };
        QCOMPARE(c.download("mgba"), QString());
        QVERIFY(!c.download("gambatte").isEmpty());                                                 // one at a time
        QTRY_COMPARE(c.status().value("state").toString(), QStringLiteral("done"));
        QCOMPARE(f->asked.size(), 1);
        QCOMPARE(f->asked.first().host(), QStringLiteral("buildbot.libretro.com"));
        QVERIFY(!CoreInstall::installedPath("mgba", tmp.path()).isEmpty());
        QVERIFY(!gw.isOpen("cores"));                                                               // closed again afterwards
        // an error page, then another core's file, are refused and nothing is kept
        f->handler = [](const QUrl &) { return ok("<html>nope</html>"); };
        QCOMPARE(c.download("gambatte"), QString());
        QTRY_COMPARE(c.status().value("state").toString(), QStringLiteral("failed"));
        f->handler = [](const QUrl &) { return ok(storedZip("mgba_libretro.so", QByteArray("\x7f" "ELF", 4) + QByteArray(8, 'x'))); };
        QCOMPARE(c.download("gambatte"), QString());
        QTRY_COMPARE(c.status().value("state").toString(), QStringLiteral("failed"));
        QVERIFY(CoreInstall::installedPath("gambatte", tmp.path()).isEmpty());
        f->handler = [](const QUrl &) { NetReply r; r.status = 404; return r; };
        QCOMPARE(c.download("gambatte"), QString());
        QTRY_VERIFY(c.status().value("error").toString().contains("404"));
#endif
    }

    void steamGridDbHostsAndTheKeyGoOnlyWhereTheyShould()
    {
        QCOMPARE(AppNet::hostsFor("steamgriddb"), QStringList{"www.steamgriddb.com"});
        QVERIFY(AppNet::urlAllowed("steamgriddb", QUrl("https://www.steamgriddb.com/api/v2/search/autocomplete/x")));
        QVERIFY(AppNet::urlAllowed("steamgriddb", QUrl("https://cdn2.steamgriddb.com/grid/abc.png")));          // its picture servers
        QString why;
        for (const char *bad : {"http://www.steamgriddb.com/api/v2/x", "https://steamgriddb.com.evil.example/x.png", "https://evilsteamgriddb.com/x.png",
                                "https://user@www.steamgriddb.com/x", "https://www.steamgriddb.com:8443/x", "https://s3.amazonaws.com/steamgriddb/grid/x.png", "https://kick.com/x"})
            QVERIFY2(!AppNet::urlAllowed("steamgriddb", QUrl(bad), &why), bad);
        QVERIFY(!AppNet::urlAllowed("kick", QUrl("https://www.steamgriddb.com/api/v2/x")));                      // the other apps cannot reach it
        QVERIFY(AppNet::mayAuthorize("steamgriddb"));
        for (const char *app : {"kick", "archive", "deviantart", "nosuchapp"}) QVERIFY(!AppNet::mayAuthorize(app));

        AppNet gw;
        auto t = std::make_unique<FakeTransport>();
        FakeTransport *f = t.get();
        gw.setTransport(std::move(t));
        gw.setAllowed("steamgriddb", true); gw.open("steamgriddb");
        gw.setAllowed("kick", true); gw.open("kick");
        NetLimits withKey; withKey.authorization = "Bearer secretsecret1";
        // another app may not send a key at all, and nothing goes out
        QString err;
        gw.get("kick", QUrl("https://kick.com/x"), [&](NetReply r) { err = r.error; }, withKey);
        QVERIFY(err.contains("may not send a key"));
        QCOMPARE(f->asked.size(), 0);
        // the key goes to the API host ...
        bool got = false;
        f->handler = [](const QUrl &) { return ok("{}"); };
        gw.get("steamgriddb", QUrl("https://www.steamgriddb.com/api/v2/search/autocomplete/x"), [&](NetReply) { got = true; }, withKey);
        QTRY_VERIFY(got);
        QCOMPARE(f->limitsAsked.last().authorization, QByteArray("Bearer secretsecret1"));
        // ... never to a picture server ...
        got = false;
        gw.get("steamgriddb", QUrl("https://cdn2.steamgriddb.com/grid/a.png"), [&](NetReply) { got = true; }, withKey);
        QTRY_VERIFY(got);
        QVERIFY(f->limitsAsked.last().authorization.isEmpty());
        // ... and not on to wherever a redirect points
        f->asked.clear(); f->limitsAsked.clear();
        f->handler = [](const QUrl &u) {
            if (u.host() == "www.steamgriddb.com") { NetReply r; r.status = 302; r.location = QUrl("https://cdn2.steamgriddb.com/grid/moved.png"); return r; }
            return ok("png");
        };
        got = false;
        gw.get("steamgriddb", QUrl("https://www.steamgriddb.com/api/v2/grids/game/1"), [&](NetReply r) { got = r.error.isEmpty(); }, withKey);
        QTRY_VERIFY(got);
        QCOMPARE(f->asked.size(), 2);
        QCOMPARE(f->limitsAsked.at(0).authorization, QByteArray("Bearer secretsecret1"));
        QVERIFY(f->limitsAsked.at(1).authorization.isEmpty());
        // a redirect off SteamGridDB altogether is refused
        f->handler = [](const QUrl &) { NetReply r; r.status = 302; r.location = QUrl("https://evil.example/steal"); return r; };
        err.clear();
        gw.get("steamgriddb", QUrl("https://www.steamgriddb.com/api/v2/grids/game/2"), [&](NetReply r) { err = r.error; }, withKey);
        QTRY_VERIFY(err.contains("redirect refused"));
        // what the app has contacted lists hosts, never a key
        for (const QString &h : gw.contacted("steamgriddb")) QVERIFY(!h.contains("secret"));
    }

    void steamGridDbAnswersAreParsedSafely()
    {
        const QByteArray games = "{\"success\":true,\"data\":[{\"id\":5,\"name\":\"Wuthering Waves\",\"verified\":true},{\"id\":0,\"name\":\"bad id\"},{\"id\":9,\"name\":\"\"},{\"id\":12,\"name\":\"Wuthering   Waves 2\"},{\"name\":\"no id\"},7]}";
        const QVariantList g = GridDbClient::parseGames(games);
        QCOMPARE(g.size(), 2);
        QCOMPARE(g[0].toMap().value("name").toString(), QString("Wuthering Waves"));
        QVERIFY(g[0].toMap().value("verified").toBool());
        QCOMPARE(g[1].toMap().value("name").toString(), QString("Wuthering Waves 2"));
        QVERIFY(GridDbClient::parseGames("{\"success\":false,\"errors\":[\"nope\"]}").isEmpty());
        QVERIFY(GridDbClient::parseGames("not json").isEmpty());
        QVERIFY(GridDbClient::parseGames("[1,2]").isEmpty());
        const QByteArray grids = "{\"success\":true,\"data\":[ {\"id\":1,\"url\":\"https://cdn2.steamgriddb.com/grid/a.png\",\"thumb\":\"https://cdn2.steamgriddb.com/thumb/a.jpg\",\"width\":600,\"height\":900,\"score\":3,\"author\":{\"name\":\"Ana\"}}, {\"id\":2,\"url\":\"https://cdn2.steamgriddb.com/grid/b.png\",\"thumb\":\"https://evil.example/t.jpg\",\"width\":600,\"height\":900}, {\"id\":3,\"url\":\"https://evil.example/c.png\",\"thumb\":\"https://cdn2.steamgriddb.com/thumb/c.jpg\"}, {\"id\":4,\"url\":\"http://cdn2.steamgriddb.com/grid/d.png\"}, {\"id\":5}]}";
        const QVariantList gr = GridDbClient::parseGrids(grids);
        QCOMPARE(gr.size(), 2);                                                              // only pictures from SteamGridDB's own servers, over https
        QCOMPARE(gr[0].toMap().value("author").toString(), QString("Ana"));
        QCOMPARE(gr[1].toMap().value("thumb").toString(), QString("https://cdn2.steamgriddb.com/grid/b.png"));   // an odd thumbnail address falls back to the picture itself
        QJsonArray many;
        for (int i = 0; i < 100; ++i) many.append(QJsonObject{{"id", i + 1}, {"url", "https://cdn2.steamgriddb.com/grid/" + QString::number(i) + ".png"}});
        QCOMPARE(GridDbClient::parseGrids(QJsonDocument(QJsonObject{{"success", true}, {"data", many}}).toJson()).size(), int(GridDbClient::kMaxGrids));
        // addresses: the term is percent-encoded and shortened, ids are numbers
        QVERIFY(GridDbClient::searchUrl("a b/c?d&e").startsWith("https://www.steamgriddb.com/api/v2/search/autocomplete/a%20b%2Fc%3Fd%26e"));
        QCOMPARE(GridDbClient::searchUrl(QString(300, 'x')).size(), QString("https://www.steamgriddb.com/api/v2/search/autocomplete/").size() + 100);
        QVERIFY(GridDbClient::gridsUrl(5).contains("/grids/game/5?dimensions=600x900"));
        QVERIFY(GridDbClient::gridsUrl(5).contains("nsfw=false"));
        QVERIFY(GridDbClient::gridsSteamUrl("620").contains("/grids/steam/620?"));
        QVERIFY(GridDbClient::gridsSteamUrl("../../x").contains("/grids/steam/0?"));         // not a number: never put into the address
        QVERIFY(GridDbClient::explain(401, "x").contains("did not accept that key"));
        QVERIFY(GridDbClient::explain(429, "x").contains("slow down"));
        QVERIFY(GridDbClient::explain(404, "x").contains("found nothing"));
        QVERIFY(GridDbClient::explain(500, "x").contains("trouble"));
        QCOMPARE(GridDbClient::explain(0, "could not connect: boom"), QString("could not connect: boom"));
        QVERIFY(GridDbClient::validKey("abcdEFGH-1234_x"));
        for (const char *bad : {"", "short", "has space in it 123", "semi;colon12345", "new\nline12345"}) QVERIFY2(!GridDbClient::validKey(bad), bad);
        QVERIFY(!GridDbClient::validKey(QString(200, 'a')));
    }

    void steamGridDbSearchesListsPicksAndDownloads()
    {
        AppNet gw;
        auto t = std::make_unique<FakeTransport>();
        FakeTransport *f = t.get();
        gw.setTransport(std::move(t));
        GridDbClient db(&gw);
        // nothing happens without the person's key and permission
        db.open();
        QVERIFY(!db.isOpen());
        QVERIFY(db.message().contains("key"));
        db.setKey("abc");                                                                    // not a key
        QVERIFY(!db.hasKey());
        db.setKey("  abcdEFGH1234  ");
        QVERIFY(db.hasKey());
        db.open();
        QVERIFY(!db.isOpen());
        QVERIFY(db.message().contains("not allowed"));
        db.search("Wuthering Waves");
        QCOMPARE(f->asked.size(), 0);
        gw.setAllowed("steamgriddb", true);
        db.open();
        QVERIFY(db.isOpen());

        f->handler = [](const QUrl &u) {
            const QString s = u.toString();
            if (s.contains("/search/autocomplete/")) return ok("{\"success\":true,\"data\":[{\"id\":5,\"name\":\"Wuthering Waves\",\"verified\":true}]}");
            if (s.contains("/grids/game/5")) return ok("{\"success\":true,\"data\":[{\"id\":1,\"url\":\"https://cdn2.steamgriddb.com/grid/a.png\",\"thumb\":\"https://cdn2.steamgriddb.com/thumb/a.jpg\",\"width\":600,\"height\":900}]}");
            if (s.contains("/grids/steam/620")) return ok("{\"success\":true,\"data\":[{\"id\":2,\"url\":\"https://cdn2.steamgriddb.com/grid/p.png\",\"width\":600,\"height\":900}]}");
            if (s.contains("/grid/a.png")) return ok("PNGBYTES");
            return NetReply{};
        };
        db.search("   ");                                                                    // nothing typed: nothing sent
        QCOMPARE(f->asked.size(), 0);
        db.search("Wuthering Waves");
        QTRY_COMPARE(db.games().size(), 1);
        QCOMPARE(f->asked.last(), QUrl(GridDbClient::searchUrl("Wuthering Waves")));
        QCOMPARE(f->limitsAsked.last().authorization, QByteArray("Bearer abcdEFGH1234"));   // the key (trimmed) goes with the search
        db.gridsForGame(db.games().first().toMap().value("id").toInt());
        QTRY_COMPARE(db.grids().size(), 1);
        QCOMPARE(f->asked.last(), QUrl(GridDbClient::gridsUrl(5)));
        QVERIFY(db.message().isEmpty());
        // a Steam game asks by its own app id
        db.gridsForSteam("620");
        QTRY_VERIFY(db.grids().size() == 1 && db.grids().first().toMap().value("id").toInt() == 2);
        QVERIFY(db.games().isEmpty());
        // the picked cover is downloaded without the key, and only from SteamGridDB's servers
        QByteArray bytes; QString err = "unset";
        db.download("https://cdn2.steamgriddb.com/grid/a.png", [&](QByteArray b, QString e) { bytes = b; err = e; });
        QTRY_VERIFY(err != "unset");
        QCOMPARE(bytes, QByteArray("PNGBYTES"));
        QVERIFY(err.isEmpty());
        QVERIFY(f->limitsAsked.last().authorization.isEmpty());
        const int asked = f->asked.size();
        err.clear();
        db.download("https://evil.example/a.png", [&](QByteArray, QString e) { err = e; });
        QVERIFY(!err.isEmpty());
        QCOMPARE(f->asked.size(), asked);
        // failures are said in plain words
        f->handler = [](const QUrl &) { NetReply r; r.status = 401; r.error = "the site answered 401"; return r; };
        db.search("x");
        QTRY_VERIFY(db.message().contains("did not accept that key"));
        f->handler = [](const QUrl &) { NetReply r; r.status = 429; r.error = "the site answered 429"; return r; };
        db.search("x");
        QTRY_VERIFY(db.message().contains("slow down"));
        // closing drops what is still on the way and forgets the lists
        f->handler = [](const QUrl &) { return ok("{\"success\":true,\"data\":[{\"id\":5,\"name\":\"Late\"}]}"); };
        f->delayMs = 80;
        db.search("late");
        db.close();
        QVERIFY(!db.isOpen());
        QTest::qWait(250);
        QVERIFY(db.games().isEmpty());
        QVERIFY(!gw.isOpen("steamgriddb"));
        // and a request while closed goes nowhere
        const int before = f->asked.size();
        db.search("again");
        QCOMPARE(f->asked.size(), before);
    }

    // ---- the recomps part of the game shelf ----
    static QByteArray recompList()
    {
        auto app = [](const QString &id, const QString &name, const QString &origin, int downloads, const QString &released, const QJsonObject &extra = {}) {
            QJsonObject o{{"id", id}, {"name", name}, {"game", name + " (original)"}, {"origin", origin}, {"repo", "dev/" + id}, {"version", "v1.0"}, {"released", released},
                          {"size", "28 MB"}, {"blurb", "a native version"}, {"downloads", downloads}, {"stars", 5}, {"systems", QJsonArray{"windows", "linux"}},
                          {"tags", QJsonArray{"Widescreen", "60 FPS"}}, {"cover", "https://recompstore.com/media/" + id + "/cover.webp"},
                          {"needs", "Your own copy of the game"}, {"about", QJsonObject{{"summary", "the original game"}, {"rating", 88}}}};
            for (auto it = extra.begin(); it != extra.end(); ++it) o.insert(it.key(), it.value());
            return o;
        };
        QJsonArray apps{app("zelda64", "Zelda 64: Recompiled", "n64", 900, "2025-08-27"), app("sm64", "Mario 64 Port", "n64", 500, "2025-01-01"),
                        app("halo", "Halo Recomp", "x360", 700, "2026-02-02", {{"systems", QJsonArray{"windows"}}}),
                        app("evil", "Evil <b>Entry</b>", "n64", 1, "2025-01-01", {{"cover", "https://evil.example/c.png"}, {"repo", "dev/evil"}}),
                        app("norepo", "No Repo", "n64", 1, "2025-01-01", {{"repo", "not a repo"}}),
                        app("../bad", "Bad Id", "n64", 1, "2025-01-01"), app("zelda64", "Doubled", "n64", 1, "2025-01-01")};
        return QJsonDocument(QJsonObject{{"updated", "2026-12-22T06:22:27+00:00"}, {"origins", QJsonArray{QJsonObject{{"id", "n64"}, {"name", "Nintendo 64"}}, QJsonObject{{"id", "x360"}, {"name", "Xbox 360"}}}},
                                         {"apps", apps}}).toJson();
    }

    void recompListIsReadStrictly()
    {
        const hop::RecompList l = hop::parseRecompCatalog(recompList());
        QVERIFY(l.ok);
        QStringList ids; for (const auto &e : l.entries) ids << e.id;
        QCOMPARE(ids, QStringList({"zelda64", "sm64", "halo", "evil"}));       // no repo, a bad id and a double are left out
        QCOMPARE(l.originName("n64"), QString("Nintendo 64"));
        QCOMPARE(l.entries.at(0).aboutRating, 88);
        QVERIFY(l.entries.at(3).cover.isEmpty());                               // a picture on any other host is dropped
        QCOMPARE(l.entries.at(0).cover, QString("https://recompstore.com/media/zelda64/cover.webp"));
        QVERIFY(!hop::parseRecompCatalog("[]").ok);
        QVERIFY(!hop::parseRecompCatalog("{\"apps\": 5}").ok);
        QVERIFY(!hop::parseRecompCatalog("nonsense").ok);
        QVERIFY(hop::validRecompRepo("owner/name-1.x") && !hop::validRecompRepo("a/b/c") && !hop::validRecompRepo("../x") && !hop::validRecompRepo("a b/c"));
        QCOMPARE(hop::recompRepoUrl("dev/zelda64"), QString("https://github.com/dev/zelda64"));
        QVERIFY(hop::recompRepoUrl("x").isEmpty());
        QVERIFY(!hop::safeRecompMediaUrl("http://recompstore.com/media/a.png") && !hop::safeRecompMediaUrl("https://user@recompstore.com/media/a.png")
                && !hop::safeRecompMediaUrl("https://recompstore.com.evil.example/media/a.png") && hop::safeRecompMediaUrl("https://recompstore.com/media/a.png"));
        // what is kept on disk reads back the same
        const hop::RecompList back = hop::recompListFromDisk(hop::recompListToDisk(l));
        QVERIFY(back.ok);
        QCOMPARE(back.entries.size(), l.entries.size());
        QCOMPARE(back.entries.at(2).name, QString("Halo Recomp"));
        QCOMPARE(back.originName("x360"), QString("Xbox 360"));
    }

    void recompSearchFiltersAndSorts()
    {
        const hop::RecompList l = hop::parseRecompCatalog(recompList());
        auto names = [&](const hop::RecompQuery &q) { QStringList n; for (int i : hop::searchRecomps(l, q)) n << l.entries.at(i).id; return n; };
        QCOMPARE(names({}), QStringList({"zelda64", "halo", "sm64", "evil"}));                                // most downloaded first
        hop::RecompQuery q; q.sort = "name";
        QCOMPARE(names(q).first(), QString("evil"));
        q = {}; q.sort = "new";
        QCOMPARE(names(q).first(), QString("halo"));
        q = {}; q.text = "zelda recompiled";
        QCOMPARE(names(q), QStringList({"zelda64"}));                                                         // every word must match
        q = {}; q.text = "xbox";
        QCOMPARE(names(q), QStringList({"halo"}));                                                            // the console's name counts
        q = {}; q.origin = "n64";
        QCOMPARE(names(q).size(), 3);
        q = {}; q.system = "linux";
        QVERIFY(!names(q).contains("halo"));                                                                  // a build for windows only
        q = {}; q.text = "widescreen";
        QCOMPARE(names(q).size(), 4);                                                                         // tags are searched
    }

    void recompsStayOnYourOwnListAndAskTheSiteOnlyWhenToldTo()
    {
        fresh();
        QTemporaryDir dir;
        net.setAllowed("recomps", true);
        ft->handler = [](const QUrl &u) {
            if (u.host() == "recomplauncher.com") return ok(recompList());
            QImage img(4, 4, QImage::Format_RGB32); img.fill(Qt::red);
            QByteArray png; QBuffer b(&png); b.open(QIODevice::WriteOnly); img.save(&b, "PNG");
            return ok(png);
        };
        hop::RecompClient rc(&net);
        rc.setDataDir(dir.path() + "/recomps");
        QCOMPARE(rc.total(), 0);
        QCOMPARE(rc.state(), QString("none"));
        rc.open();
        QVERIFY(ft->asked.isEmpty());                                   // opening asks nothing: the list is fetched when the person presses the button
        rc.refresh();
        QTRY_COMPARE(rc.total(), 4);
        QCOMPARE(rc.state(), QString("ready"));
        QCOMPARE(ft->asked.size(), 1);
        QCOMPARE(ft->asked.first().toString(), QString("https://recomplauncher.com/pc-catalog.json"));
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("recomps", u), qPrintable(u.toString()));
        QCOMPARE(rc.updated(), QString("2026-12-22"));
        QVERIFY(rc.results().size() >= 1);
        // on this computer's system only, to begin with: halo (windows only) is not shown on linux, and is when the switch is off
        rc.setOnlyThisComputer(false);
        QCOMPARE(rc.matches(), 4);
        // adding keeps it in the profile, with its cover for offline
        QVERIFY(!rc.isAdded("zelda64"));
        QVERIFY(rc.add("zelda64"));
        QVERIFY(!rc.add("zelda64"));                                    // already there
        QVERIFY(!rc.add("unknown"));
        QVERIFY(rc.isAdded("zelda64"));
        QTRY_VERIFY(QFile::exists(dir.path() + "/recomps/covers/zelda64.cover"));
        const QJsonObject saved = rc.listsJson();
        QCOMPARE(saved.value("library").toArray().size(), 1);
        // a new session, with no connection: the list kept on this computer and the person's own list are both still there
        net.close("recomps");
        hop::RecompClient again(&net);
        again.setDataDir(dir.path() + "/recomps");
        again.setListsJson(saved);
        QCOMPARE(again.total(), 4);
        QCOMPARE(again.libraryCount(), 1);
        QVERIFY(again.coverUrl("zelda64").startsWith("file://"));
        QCOMPARE(again.detail("zelda64").value("name").toString(), QString("Zelda 64: Recompiled"));
        // even without the big list, what was added can be read up on
        hop::RecompClient bare(&net);
        bare.setListsJson(saved);
        QCOMPARE(bare.total(), 0);
        QCOMPARE(bare.detail("zelda64").value("repoUrl").toString(), QString("https://github.com/dev/zelda64"));
        QVERIFY(bare.detail("zelda64").value("added").toBool());
        again.remove("zelda64");
        QCOMPARE(again.libraryCount(), 0);
        QVERIFY(!QFile::exists(dir.path() + "/recomps/covers/zelda64.cover"));
        // a damaged saved list is read strictly
        QJsonObject hurt{{"library", QJsonArray{QJsonObject{{"id", "../x"}, {"name", "x"}, {"repo", "a/b"}}, QJsonObject{{"id", "ok"}, {"name", "Ok"}, {"repo", "a/b"}}, 5, "text"}}};
        again.setListsJson(hurt);
        QCOMPARE(again.libraryCount(), 1);
    }

    void recompsStayShutWithoutPermissionAndNeverTouchOtherSites()
    {
        fresh();
        hop::RecompClient rc(&net);
        rc.open();
        QVERIFY(!rc.isOpen());                                          // not allowed: nothing happens
        QVERIFY(ft->asked.isEmpty());
        net.setAllowed("recomps", true);
        QVERIFY(AppNet::urlAllowed("recomps", QUrl("https://recomplauncher.com/pc-catalog.json")));
        QVERIFY(AppNet::urlAllowed("recomps", QUrl("https://recompstore.com/media/a/cover.webp")));
        QVERIFY(!AppNet::urlAllowed("recomps", QUrl("https://recomplauncher.com.evil.example/pc-catalog.json")));
        QVERIFY(!AppNet::urlAllowed("recomps", QUrl("http://recomplauncher.com/pc-catalog.json")));
        QVERIFY(!AppNet::urlAllowed("recomps", QUrl("https://example.com/dev/zelda64")));
        QFile src(QStringLiteral(HOPTUNES_SOURCE_DIR "/src/apps/RecompClient.cpp"));      // no account calls (RecompLauncher's sign-in and cloud saves) are made anywhere
        QVERIFY(src.open(QIODevice::ReadOnly));
        QVERIFY(!src.readAll().contains("launcher.php"));
    }

    // ---- installing recomps and noticing updates ----
public:
    struct ZipFile { QString name; QByteArray data; quint32 mode = 0100644; bool deflate = false; };
    static QByteArray zipOf(const QList<ZipFile> &files)
    {
        auto le16 = [](QByteArray &b, quint16 v) { b.append(char(v & 0xFF)); b.append(char(v >> 8)); };
        auto le32 = [&](QByteArray &b, quint32 v) { le16(b, quint16(v & 0xFFFF)); le16(b, quint16(v >> 16)); };
        QByteArray z, cd;
        for (const ZipFile &f : files) {
            const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(f.data.constData()), uInt(f.data.size())));
            const QByteArray n = f.name.toUtf8();
            const quint32 at = quint32(z.size());
            QByteArray body = f.data;
            if (f.deflate) {                                                    // raw deflate, as zip programs write it (an empty file too)
                z_stream zs{};
                deflateInit2(&zs, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
                body.resize(int(deflateBound(&zs, uLong(f.data.size())) + 16));
                zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(f.data.constData())); zs.avail_in = uInt(f.data.size());
                zs.next_out = reinterpret_cast<Bytef *>(body.data()); zs.avail_out = uInt(body.size());
                deflate(&zs, Z_FINISH);
                body.resize(int(zs.total_out));
                deflateEnd(&zs);
            }
            const quint16 method = f.deflate ? 8 : 0;
            le32(z, 0x04034b50); le16(z, 20); le16(z, 0); le16(z, method); le16(z, 0); le16(z, 0);
            le32(z, crc); le32(z, quint32(body.size())); le32(z, quint32(f.data.size())); le16(z, quint16(n.size())); le16(z, 0);
            z.append(n); z.append(body);
            le32(cd, 0x02014b50); le16(cd, 0x031E); le16(cd, 20); le16(cd, 0); le16(cd, method); le16(cd, 0); le16(cd, 0);
            le32(cd, crc); le32(cd, quint32(body.size())); le32(cd, quint32(f.data.size())); le16(cd, quint16(n.size())); le16(cd, 0); le16(cd, 0);
            le16(cd, 0); le16(cd, 0); le32(cd, f.mode << 16); le32(cd, at);
            cd.append(n);
        }
        const quint32 cdAt = quint32(z.size());
        z.append(cd);
        le32(z, 0x06054b50); le16(z, 0); le16(z, 0); le16(z, quint16(files.size())); le16(z, quint16(files.size())); le32(z, quint32(cd.size())); le32(z, cdAt); le16(z, 0);
        return z;
    }
    static QByteArray releaseJson(const QString &repo, const QString &tag, const QList<QPair<QString, QString>> &assets /* name, digest */, bool pre = false)
    {
        QJsonArray a;
        for (const auto &x : assets)
            a.append(QJsonObject{{"name", x.first}, {"size", 1000}, {"browser_download_url", "https://github.com/" + repo + "/releases/download/" + tag + "/" + x.first}, {"digest", x.second}});
        return QJsonDocument(QJsonObject{{"tag_name", tag}, {"name", tag}, {"published_at", "2026-12-01T10:00:00Z"}, {"prerelease", pre}, {"assets", a}}).toJson();
    }

private slots:
    // what a Steam shortcut for one recomp runs: `hop-tunes --play-recomp <folder> <id>` starts it the way the play button does and waits for it
    void aRecompStartsAndIsWaitedForTheWayThePlayButtonDoesIt()
    {
        using namespace hop;
        QTemporaryDir dir;
        const QString root = dir.path() + "/root", out = dir.path() + "/out.txt";
        auto put = [](const QString &path, const QByteArray &body) { QDir().mkpath(QFileInfo(path).absolutePath()); QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(body); };
        // a "game" that writes down what it was given, takes a moment and ends with exit code 7
        put(root + "/zelda64/v1/Zelda", ("#!/bin/sh\necho \"$RECOMPLAUNCHER_DATA|$RECOMPLAUNCHER|$1|$(pwd)\" > '" + out + "'\nsleep 1\nexit 7\n").toUtf8());
        QFile::setPermissions(root + "/zelda64/v1/Zelda", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        put(root + "/zelda64/v1/recomplauncher.json", "{\"start\":{\"program\":[\"Zelda\"],\"args\":[\"--data\",\"{data}\"]}}");
        RecompInstall::Installed rec; rec.id = "zelda64"; rec.tag = "v1"; rec.version = "v1"; rec.dir = "zelda64/v1"; rec.entry = "Zelda"; rec.at = 5; rec.sys = thisComputersSystem();
        QVERIFY(RecompInstall::writeInstalled(root, {rec}));
        const QVariantMap spec = RecompClient::launchSpecFor(root, "zelda64");
        QVERIFY2(spec.value("problem").toString().isEmpty(), qPrintable(spec.value("problem").toString()));
        QCOMPARE(spec.value("program").toString(), QFileInfo(root + "/zelda64/v1/Zelda").absoluteFilePath());
        QCOMPARE(spec.value("args").toStringList(), (QStringList{"--data", RecompSaves::dataDir(root, "zelda64")}));
        QCOMPARE(spec.value("system").toString(), thisComputersSystem());
        // the same spec the window's object gives (one code path for the button and for Steam)
        AppNet net;
        RecompClient rc(&net);
        rc.setInstallRoot(root);
        QCOMPARE(rc.launchSpec("zelda64").value("program").toString(), spec.value("program").toString());
        QElapsedTimer t; t.start();
        QString why;
        QCOMPARE(RecompClient::playAndWait(root, "zelda64", &why), 7);                             // its exit code comes back
        QVERIFY2(why.isEmpty(), qPrintable(why));
        QVERIFY(t.elapsed() >= 900);                                                               // it waited for the game to end
        QFile f(out); QVERIFY(f.open(QIODevice::ReadOnly));
        const QStringList seen = QString::fromUtf8(f.readAll()).trimmed().split('|');
        QCOMPARE(seen.value(0), RecompSaves::dataDir(root, "zelda64"));                            // the data folder, RECOMPLAUNCHER=1, the args, the game's own folder
        QCOMPARE(seen.value(1), QString("1"));
        QCOMPARE(seen.value(2), QString("--data"));
        QCOMPARE(QFileInfo(seen.value(3)).canonicalFilePath(), QFileInfo(root + "/zelda64/v1").canonicalFilePath());
        // refusals are plain sentences, with a failing exit code
        QVERIFY(RecompClient::playAndWait(root, "nothere", &why) != 0 && why.contains("not installed"));
        QVERIFY(RecompClient::playAndWait(root, "../x", &why) != 0 && !why.isEmpty());
        QVERIFY(RecompClient::playAndWait("relative/path", "zelda64", &why) != 0 && why.contains("not there"));
        QVERIFY(RecompClient::playAndWait(dir.path() + "/none", "zelda64", &why) != 0 && !why.isEmpty());
        // a build for another system is not started
        rec.sys = thisComputersSystem() == "windows" ? "linux" : "windows";
        QVERIFY(RecompInstall::writeInstalled(root, {rec}));
        QVERIFY(RecompClient::playAndWait(root, "zelda64", &why) != 0 && why.contains("cannot start on"));
    }

    void recompLauncherSavesCanBeBroughtOverToHopTunesOwnFolder()
    {
        using namespace hop;
        QTemporaryDir dir;
        const QString root = dir.path() + "/root", other = dir.path() + "/rl/zelda64";
        auto put = [](const QString &path, const QByteArray &body) { QDir().mkpath(QFileInfo(path).absolutePath()); QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(body); };
        // RecompLauncher's own copy of the game, with its saves (and a cache and a log that are not saves)
        put(other + "/Zelda", "#!/bin/sh\n");
        put(other + "/recompdata/saves/slot1.sav", "RL-ONE");
        put(other + "/recompdata/saves/slot2.sav", "RL-TWO");
        put(other + "/recompdata/cache/shaders.bin", "junk");
        put(other + "/recompdata/game.log", "log");
        const QString lib = dir.path() + "/rl/library.json";
        put(lib, QJsonDocument(QJsonObject{{"installed", QJsonObject{{"zelda64", QJsonObject{{"id", "zelda64"}, {"path", other}, {"tag", "v1"}, {"exe", "Zelda"}}}}}}).toJson());
        QCOMPARE(RecompAdopt::folderOfGame(lib, "zelda64"), other);
        QVERIFY(RecompAdopt::folderOfGame(lib, "nothere").isEmpty());
        QVERIFY(RecompAdopt::folderOfGame(lib, "../x").isEmpty());
        // the same game installed by Hop-tunes itself, with a save of its own
        put(root + "/zelda64/v1/Zelda", "#!/bin/sh\n");
        QFile(root + "/zelda64/v1/Zelda").setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        RecompInstall::Installed rec; rec.id = "zelda64"; rec.tag = "v1"; rec.version = "v1"; rec.dir = "zelda64/v1"; rec.entry = "Zelda"; rec.at = 5;
        QVERIFY(RecompInstall::writeInstalled(root, {rec}));
        const QString mine = RecompSaves::dataDir(root, "zelda64");
        put(mine + "/saves/slot1.sav", "HOP-OLD");                                                       // older than RecompLauncher's (set below)
        { QFile old(mine + "/saves/slot1.sav"); QVERIFY(old.open(QIODevice::ReadWrite)); QVERIFY(old.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime)); }
        put(mine + "/saves/slot3.sav", "HOP-THREE");                                                     // only here
        AppNet net;
        RecompClient rc(&net);
        rc.setInstallRoot(root);
        QVERIFY(rc.useListForTests(recompListWithAssets("Z-*-x86_64.zip", QString(), QString())));
        const QVariantMap info = rc.recompLauncherSaves("zelda64", lib);
        QVERIFY(info.value("available").toBool() && !info.value("shared").toBool());
        QCOMPARE(info.value("files").toInt(), 2);                                                        // the two saves: not the cache, not the log
        const QString msg = rc.importRecompLauncherSaves("zelda64", lib);
        QVERIFY2(msg.startsWith("copied 2 save files"), qPrintable(msg));
        auto read = [](const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); };
        QCOMPARE(read(mine + "/saves/slot1.sav"), QByteArray("RL-ONE"));                                // the newer one wins
        QCOMPARE(read(mine + "/saves/slot2.sav"), QByteArray("RL-TWO"));
        QCOMPARE(read(mine + "/saves/slot3.sav"), QByteArray("HOP-THREE"));                              // what only Hop-tunes had stays
        QVERIFY(!QFileInfo::exists(mine + "/cache/shaders.bin") && !QFileInfo::exists(mine + "/game.log"));
        QCOMPARE(read(other + "/recompdata/saves/slot1.sav"), QByteArray("RL-ONE"));                    // RecompLauncher's own files are never touched
        QCOMPARE(RecompSaves::listBackups(root, "zelda64").size(), 1);                                   // a copy of the old ones was made first
        // again: nothing newer is overwritten
        put(mine + "/saves/slot2.sav", "HOP-NEWER");
        { QFile nf(mine + "/saves/slot2.sav"); QVERIFY(nf.open(QIODevice::ReadWrite)); QVERIFY(nf.setFileTime(QDateTime::currentDateTime().addDays(1), QFileDevice::FileModificationTime)); }
        QVERIFY(rc.importRecompLauncherSaves("zelda64", lib).contains("left alone"));
        QCOMPARE(read(mine + "/saves/slot2.sav"), QByteArray("HOP-NEWER"));
        // used where RecompLauncher keeps it: the same saves already, nothing to copy
        RecompClient adopted(&net);
        QTemporaryDir dir2;
        adopted.setInstallRoot(dir2.path() + "/root2");
        QVERIFY(adopted.useListForTests(recompListWithAssets("Z-*-x86_64.zip", QString(), QString())));
        QVERIFY(adopted.adoptFromRecompLauncher("zelda64", lib).value("adopted").toInt() == 1);
        const QVariantMap sh = adopted.recompLauncherSaves("zelda64", lib);
        QVERIFY(sh.value("shared").toBool() && !sh.value("available").toBool());
        QVERIFY(adopted.importRecompLauncherSaves("zelda64", lib).contains("nothing to copy"));
        // not installed here, or no RecompLauncher: refused plainly
        QVERIFY(!rc.recompLauncherSaves("zelda64", dir.path() + "/none.json").value("available").toBool());
        QVERIFY(!rc.importRecompLauncherSaves("zelda64", dir.path() + "/none.json").isEmpty());
        QVERIFY(!RecompSaves::inspectForeignData(dir.path() + "/nowhere").found);
    }

    void recompInstallReadsReleasesAndUnpacksSafely()
    {
        using namespace hop;
        const QByteArray rel = releaseJson("dev/zelda64", "v1.3.0", {{"Z-1.3.0-Linux.zip", "sha256:" + QString(64, 'a')}, {"Z-1.3.0-Windows.zip", ""}});
        const auto r = RecompInstall::parseRelease(rel, "dev/zelda64");
        QVERIFY(r.ok);
        QCOMPARE(r.tag, QString("v1.3.0"));
        QCOMPARE(r.published, QString("2026-12-01"));
        QCOMPARE(r.assets.size(), 2);
        QCOMPARE(r.assets.first().sha256, QString(64, 'a'));
        QVERIFY(RecompInstall::parseRelease(rel, "someone/else").assets.isEmpty());                       // files that are not of that project are not trusted
        QVERIFY(!RecompInstall::parseRelease(releaseJson("dev/zelda64", "../x", {}), "dev/zelda64").ok);  // a tag that is no folder name
        QVERIFY(!RecompInstall::parseRelease("nonsense", "dev/zelda64").ok);
        QCOMPARE(RecompInstall::pickAsset(r, "Z-*-linux.zip").name, QString("Z-1.3.0-Linux.zip"));        // not case sensitive
        QVERIFY(RecompInstall::pickAsset(r, "Nothing-*.zip").name.isEmpty());
        QVERIFY(RecompInstall::globMatches("a?c*", "abcdef") && !RecompInstall::globMatches("a?c", "abcd") && !RecompInstall::globMatches("", "x"));
        QVERIFY(RecompInstall::sameRelease("v1.2.2", "1.2.2") && !RecompInstall::sameRelease("v1.2.2", "v1.2.3") && !RecompInstall::sameRelease("", ""));
        // the list of releases: a plain release before a newer pre-release is not skipped for it, drafts never count
        QJsonArray list{QJsonDocument::fromJson(releaseJson("dev/x", "v3", {}, true)).object(), QJsonDocument::fromJson(releaseJson("dev/x", "v2", {})).object()};
        QCOMPARE(RecompInstall::newestFromList(QJsonDocument(list).toJson(), "dev/x").tag, QString("v2"));
        QJsonArray only{QJsonDocument::fromJson(releaseJson("dev/x", "v3-beta", {}, true)).object()};
        QCOMPARE(RecompInstall::newestFromList(QJsonDocument(only).toJson(), "dev/x").tag, QString("v3-beta"));
        // checksums
        bool verified = true;
        const QByteArray data = "hello";
        const QString good = RecompInstall::sha256Hex(data);
        QCOMPARE(RecompInstall::checkDownload(data, good, QString(), &verified), QString());
        QVERIFY(verified);
        QVERIFY(!RecompInstall::checkDownload(data, good, QString(64, '0'), &verified).isEmpty());          // one of the two disagrees
        QCOMPARE(RecompInstall::checkDownload(data, QString(), QString(), &verified), QString());
        QVERIFY(!verified);                                                                                 // nothing to compare with: said so
        QVERIFY(!RecompInstall::checkDownload(QByteArray(), good, QString(), &verified).isEmpty());
        // unpacking
        QTemporaryDir dir;
        int files = 0;
        const QByteArray z = zipOf({{"Game/", {}, 040755}, {"Game/run", "#!bin", 0100755}, {"Game/data/a.txt", "a"}, {"Game/link", "run", 0120777}, {"__MACOSX/x", "junk"}});
        QCOMPARE(RecompInstall::extractZip(z, dir.path() + "/ok", &files), QString());
        QCOMPARE(files, 2);
        QVERIFY(QFileInfo(dir.path() + "/ok/Game/run").isExecutable());
        QVERIFY(!QFileInfo(dir.path() + "/ok/Game/data/a.txt").isExecutable());
        QVERIFY(!QFileInfo::exists(dir.path() + "/ok/Game/link"));                                          // links are not unpacked
        QVERIFY(!QFileInfo::exists(dir.path() + "/ok/__MACOSX"));
        QCOMPARE(RecompInstall::findEntry(dir.path() + "/ok"), QString("Game/run"));
        const QByteArray evil = zipOf({{"../outside.txt", "x"}});
        QVERIFY(!RecompInstall::extractZip(evil, dir.path() + "/bad1").isEmpty());
        QVERIFY(!QFileInfo::exists(dir.path() + "/outside.txt"));
        QVERIFY(!RecompInstall::extractZip(zipOf({{"/abs.txt", "x"}}), dir.path() + "/bad2").isEmpty());
        QVERIFY(!RecompInstall::extractZip(zipOf({{"a\\..\\..\\b.txt", "x"}}), dir.path() + "/bad3").isEmpty());
        QVERIFY(!RecompInstall::extractZip("not a zip at all, really not", dir.path() + "/bad4").isEmpty());
        QByteArray damaged = zipOf({{"f.bin", "0123456789"}});
        damaged[30 + 5 + 3] = char(damaged[30 + 5 + 3] ^ 0x55);                                               // a byte inside the stored file
        QVERIFY(RecompInstall::extractZip(damaged, dir.path() + "/bad5").contains("checksum"));
        // packed files (deflate), an empty packed file, and a file much bigger than one piece
        QByteArray big(3 * 1024 * 1024 + 17, 'x');
        for (int k = 0; k < big.size(); k += 997) big[k] = char(k / 997);
        const QByteArray packed = zipOf({{"P/empty.txt", {}, 0100644, true}, {"P/big.bin", big, 0100644, true}, {"P/small.txt", "hello hello hello hello", 0100644, true}, {"P/stored.bin", big.left(2000000), 0100644, false}});
        QCOMPARE(RecompInstall::extractZip(packed, dir.path() + "/packed", &files), QString());
        QCOMPARE(files, 4);
        QCOMPARE(QFileInfo(dir.path() + "/packed/P/empty.txt").size(), qint64(0));
        { QFile bf(dir.path() + "/packed/P/big.bin"); QVERIFY(bf.open(QIODevice::ReadOnly)); QCOMPARE(bf.readAll(), big); }
        { QFile sf(dir.path() + "/packed/P/stored.bin"); QVERIFY(sf.open(QIODevice::ReadOnly)); QCOMPARE(sf.readAll(), big.left(2000000)); }
        QByteArray cut = packed.left(packed.size() / 2);                                                    // cut short: said so, no crash
        QVERIFY(!RecompInstall::extractZip(cut, dir.path() + "/cut").isEmpty());
        QByteArray rot = packed;
        for (int k = 200; k < 400; ++k) rot[k] = char(rot[k] ^ 0x5A);                                       // junk inside a packed file: caught
        QVERIFY(!RecompInstall::extractZip(rot, dir.path() + "/rot").isEmpty());
        // the record of what is installed
        QList<RecompInstall::Installed> all;
        RecompInstall::Installed i; i.id = "zelda64"; i.tag = "v1.3.0"; i.dir = "zelda64/v1.3.0"; i.verified = true; i.at = 5; all << i;
        QVERIFY(RecompInstall::writeInstalled(dir.path() + "/root", all));
        QCOMPARE(RecompInstall::readInstalled(dir.path() + "/root").size(), 1);
        QFile bad(dir.path() + "/root/installed.json");
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write(R"([{"id":"../x","tag":"v1","dir":"../x/v1"},{"id":"ok","tag":"v1","dir":"ok/v1"},{"id":"a","tag":"v1","dir":"somewhere/else"}])");
        bad.close();
        const auto back = RecompInstall::readInstalled(dir.path() + "/root");
        QCOMPARE(back.size(), 1);                                                                           // a damaged record cannot point outside the folder
        QCOMPARE(back.first().id, QString("ok"));
    }

public:
    static QByteArray recompListWithAssets(const QString &pattern, const QString &sha, const QString &fileName)
    {
        const QString sys = hop::thisComputersSystem();
        QJsonObject app{{"id", "zelda64"}, {"name", "Zelda 64: Recompiled"}, {"origin", "n64"}, {"repo", "dev/zelda64"}, {"version", "1.2.2"},
                        {"assets", QJsonObject{{sys, pattern}}}};
        if (!sha.isEmpty()) app.insert("files", QJsonObject{{sys, QJsonObject{{"name", fileName}, {"sha256", sha}}}});
        return QJsonDocument(QJsonObject{{"origins", QJsonArray{QJsonObject{{"id", "n64"}, {"name", "Nintendo 64"}}}}, {"apps", QJsonArray{app}}}).toJson();
    }

private slots:
    void recompsCanCarryAStarThatIsKeptAndFiltersTheShelf()
    {
        fresh();
        QTemporaryDir dir;
        auto app = [](const QString &id) { return QJsonObject{{"id", id}, {"name", "Game " + id}, {"origin", "n64"}, {"repo", "dev/" + id}}; };
        const QByteArray list = QJsonDocument(QJsonObject{{"origins", QJsonArray{QJsonObject{{"id", "n64"}, {"name", "Nintendo 64"}}}},
            {"apps", QJsonArray{app("a1"), app("a2"), app("a3")}}}).toJson();
        hop::RecompClient rc(&net);
        rc.setInstallRoot(dir.path() + "/installed");
        QVERIFY(rc.useListForTests(list));
        QVERIFY(rc.add("a1")); QVERIFY(rc.add("a2"));
        QCOMPARE(rc.favoriteCount(), 0);
        rc.setFavorite("a2", true);
        rc.setFavorite("../bad", true);                                                    // not an id: ignored
        QCOMPARE(rc.favoriteCount(), 1);
        QVERIFY(rc.isFavorite("a2") && !rc.isFavorite("a1"));
        QCOMPARE(rc.shelfItems("library").size(), 2);
        const QVariantList only = rc.shelfItems("library", QString(), true);
        QCOMPARE(only.size(), 1);
        QCOMPARE(only.first().toMap().value("id").toString(), QStringLiteral("a2"));
        QVERIFY(only.first().toMap().value("favorite").toBool());
        QVERIFY(rc.results().at(1).toMap().value("favorite").toBool() || rc.results().at(0).toMap().value("favorite").toBool() || rc.results().at(2).toMap().value("favorite").toBool());
        // kept with the profile
        hop::RecompClient other(&net);
        other.setInstallRoot(dir.path() + "/other");
        QVERIFY(other.useListForTests(list));
        other.setListsJson(rc.listsJson());
        QVERIFY(other.isFavorite("a2"));
        rc.setFavorite("a2", false);
        QCOMPARE(rc.favoriteCount(), 0);
        QVERIFY(rc.shelfItems("library", QString(), true).isEmpty());
    }

    void recompsCanBeBlockedByGameDeveloperSeriesAndTagButNeverTheInstalledOnes()
    {
        fresh();
        QTemporaryDir dir;
        auto app = [](const QString &id, const QString &author, const QString &series, const QStringList &tags) {
            QJsonObject o{{"id", id}, {"name", "Game " + id}, {"origin", "n64"}, {"repo", "dev/" + id}, {"author", author}, {"tags", QJsonArray::fromStringList(tags)}};
            if (!series.isEmpty()) o.insert("about", QJsonObject{{"series", series}});
            return o;
        };
        const QByteArray list = QJsonDocument(QJsonObject{{"origins", QJsonArray{QJsonObject{{"id", "n64"}, {"name", "Nintendo 64"}}}},
            {"apps", QJsonArray{app("a1", "Studio A", "Zelda", {"Widescreen"}), app("a2", "Studio A", QString(), {"60 FPS"}), app("a3", "Studio B", "Zelda", {}), app("a4", "Studio C", QString(), {"Widescreen"})}}}).toJson();
        hop::RecompClient rc(&net);
        rc.setInstallRoot(dir.path() + "/installed");
        QVERIFY(rc.useListForTests(list));
        QCOMPARE(rc.matches(), 4);
        QCOMPARE(rc.blockedCount(), 0);
        QCOMPARE(rc.wouldHide("developer", "studio a"), 2);                                // (the name is not case sensitive)
        QVERIFY(rc.block("developer", "Studio A"));
        QVERIFY(!rc.block("developer", "studio a"));                                       // already
        QCOMPARE(rc.matches(), 2);                                                         // every game of the developer is gone from the list
        QVERIFY(rc.block("series", "Zelda"));
        QCOMPARE(rc.matches(), 1);                                                         // a3 as well (a1 was already hidden)
        QVERIFY(rc.block("tag", "widescreen"));
        QCOMPARE(rc.matches(), 0);
        QCOMPARE(rc.blockedCount(), 3);
        QVERIFY(!rc.block("nonsense", "x") && !rc.block("game", "../etc"));
        QCOMPARE(rc.blocked().size(), 3);
        // it is kept with the profile
        const QJsonObject kept = rc.listsJson();
        hop::RecompClient other(&net);
        other.setInstallRoot(dir.path() + "/other");
        QVERIFY(other.useListForTests(list));
        other.setListsJson(kept);
        QCOMPARE(other.blockedCount(), 3);
        QCOMPARE(other.matches(), 0);
        QVERIFY(other.isBlocked("tag", "Widescreen"));
        rc.unblock("tag", "WIDESCREEN");
        QCOMPARE(rc.matches(), 1);                                                         // a4
        rc.unblock("series", "zelda");
        rc.unblock("developer", "studio a");
        QCOMPARE(rc.matches(), 4);
        QCOMPARE(rc.blockedCount(), 0);
        // blocking one game, and what a block does to the library
        QVERIFY(rc.add("a2"));
        QCOMPARE(rc.sectionCount("library"), 1);
        QVERIFY(rc.block("game", "a2"));
        QCOMPARE(rc.matches(), 3);
        QCOMPARE(rc.sectionCount("library"), 0);                                           // out of sight, still kept
        QCOMPARE(rc.libraryCount(), 1);
        QVERIFY(rc.shelfItems("library").isEmpty());
        rc.unblock("game", "a2");
        QCOMPARE(rc.sectionCount("library"), 1);
        // an installed recomp is never hidden from the person's own installed shelf, whatever is blocked
        {
            const QString root = dir.path() + "/installed";
            QDir().mkpath(root + "/a2/v1");
            hop::RecompInstall::Installed rec; rec.id = "a2"; rec.tag = "v1"; rec.dir = "a2/v1"; rec.entry = "run"; rec.sys = hop::thisComputersSystem();
            QVERIFY(hop::RecompInstall::writeInstalled(root, {rec}));
            rc.setInstallRoot(root);
            QCOMPARE(rc.sectionCount("installed"), 1);
            QVERIFY(rc.block("developer", "Studio A"));
            QCOMPARE(rc.sectionCount("installed"), 1);
            QCOMPARE(rc.shelfItems("installed").size(), 1);
            QCOMPARE(rc.sectionCount("library"), 1);                                       // still in the library too, which holds everything added
            rc.unblock("developer", "Studio A");
        }
        // there is no filter of Hop-tunes' own: nothing about AI or anything else is hidden unless the person blocks it
        QCOMPARE(rc.matches(), 4);
    }

    void recompsInstallUpdateAndUninstallFromTheDevelopersRelease()
    {
        fresh();
        QTemporaryDir dir;
        net.setAllowed("recomps", true);
        const QByteArray zip1 = zipOf({{"Z/run", "#!one", 0100755}, {"Z/readme.txt", "one"}});
        const QByteArray zip2 = zipOf({{"Z/run", "#!two", 0100755}});
        QString latestTag = "v1.3.0";
        QByteArray body = zip1;
        QString digest = "sha256:" + hop::RecompInstall::sha256Hex(zip1);
        ft->handler = [&](const QUrl &u) {
            if (u.host() == "api.github.com") {
                if (u.path() == "/repos/dev/zelda64/releases/latest")
                    return ok(releaseJson("dev/zelda64", latestTag, {{"Z-" + latestTag + "-" + hop::thisComputersSystem() + ".zip", digest}, {"notes.txt", ""}}));
                return NetReply{};
            }
            if (u.host() == "github.com") { NetReply r; r.status = 302; r.location = QUrl("https://release-assets.githubusercontent.com/some/file"); return r; }
            if (u.host() == "release-assets.githubusercontent.com") return ok(body);
            return NetReply{};
        };
        hop::RecompClient rc(&net);
        rc.setDataDir(dir.path() + "/profile");
        rc.setInstallRoot(dir.path() + "/installed");
        QVERIFY(rc.useListForTests(recompListWithAssets("Z-*-" + hop::thisComputersSystem() + ".zip", QString(), QString())));
        QVERIFY(rc.canInstall());
        rc.open();
        QVERIFY(rc.detail("zelda64").value("installable").toBool());
        // installed from the release GitHub's own checksum covers; it is put on my list too
        rc.install("zelda64");
        QTRY_COMPARE_WITH_TIMEOUT(rc.installInfo("zelda64").value("status").toString(), QString("installed"), 10000);
        QVariantMap info = rc.installInfo("zelda64");
        QVERIFY(info.value("installed").toBool() && info.value("verified").toBool());
        QCOMPARE(info.value("tag").toString(), QString("v1.3.0"));
        QVERIFY(QFileInfo(info.value("folder").toString() + "/Z/run").isExecutable());
        QVERIFY(rc.isAdded("zelda64"));
        QCOMPARE(rc.folderOf("zelda64"), dir.path() + "/installed/zelda64/v1.3.0");
        QVERIFY(!info.value("update").toBool());
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("recomps", u) || hop::AppNet::streamUrlAllowed("recomps", u), qPrintable(u.toString()));
        // the developer publishes a new release: noticed on a check, not by itself
        latestTag = "v1.4.0"; body = zip2; digest = "sha256:" + hop::RecompInstall::sha256Hex(zip2);
        QCOMPARE(rc.updatesAvailable(), 0);
        rc.checkForUpdate("zelda64");
        QTRY_VERIFY(rc.installInfo("zelda64").value("update").toBool());
        QCOMPARE(rc.installInfo("zelda64").value("latest").toString(), QString("v1.4.0"));
        QCOMPARE(rc.updatesAvailable(), 1);
        rc.install("zelda64");                                                                                // update
        QTRY_COMPARE_WITH_TIMEOUT(rc.installInfo("zelda64").value("status").toString(), QString("installed"), 10000);
        QCOMPARE(rc.installInfo("zelda64").value("tag").toString(), QString("v1.4.0"));
        QVERIFY(!rc.installInfo("zelda64").value("update").toBool());
        QVERIFY(!QFileInfo::exists(dir.path() + "/installed/zelda64/v1.3.0"));                                // the old version is gone once the new one is in
        QVERIFY(QFileInfo::exists(dir.path() + "/installed/zelda64/v1.4.0/Z/run"));
        QCOMPARE(rc.updatesAvailable(), 0);
        // uninstalling removes the files, not the list entry
        rc.uninstall("zelda64");
        QVERIFY(!rc.installInfo("zelda64").value("installed").toBool());
        QVERIFY(!QFileInfo::exists(dir.path() + "/installed/zelda64"));
        QVERIFY(rc.isAdded("zelda64"));
    }

    void recompInstallRefusesWhatCannotBeChecked()
    {
        fresh();
        QTemporaryDir dir;
        net.setAllowed("recomps", true);
        const QByteArray zip = zipOf({{"Z/run", "#!x", 0100755}});
        QString name = "Z-linux.zip", digest;
        ft->handler = [&](const QUrl &u) {
            if (u.host() == "api.github.com") return ok(releaseJson("dev/zelda64", "v9", {{name, digest}}));
            return ok(zip);
        };
        hop::RecompClient rc(&net);
        rc.setInstallRoot(dir.path() + "/installed");
        const QString sys = hop::thisComputersSystem();
        name = "Z-" + sys + ".zip";
        // the list's checksum is wrong: thrown away, nothing installed
        QVERIFY(rc.useListForTests(recompListWithAssets("Z-*.zip", QString(64, '1'), name)));
        rc.open();
        rc.install("zelda64");
        QTRY_COMPARE_WITH_TIMEOUT(rc.installInfo("zelda64").value("status").toString(), QString("error"), 10000);
        QVERIFY(rc.installInfo("zelda64").value("message").toString().contains("checksum"));
        QVERIFY(!rc.installInfo("zelda64").value("installed").toBool());
        QVERIFY(!QFileInfo::exists(dir.path() + "/installed/zelda64"));
        // no checksum anywhere: asks first; "install anyway" goes ahead and says it could not check
        QVERIFY(rc.useListForTests(recompListWithAssets("Z-*.zip", QString(), QString())));
        rc.install("zelda64");
        QTRY_COMPARE(rc.installInfo("zelda64").value("status").toString(), QString("confirm"));
        QVERIFY(rc.installInfo("zelda64").value("needsConfirm").toBool());
        QVERIFY(!rc.installInfo("zelda64").value("installed").toBool());
        rc.installAnyway("zelda64");
        QTRY_COMPARE_WITH_TIMEOUT(rc.installInfo("zelda64").value("status").toString(), QString("installed"), 10000);
        QVERIFY(!rc.installInfo("zelda64").value("verified").toBool());
        rc.uninstall("zelda64");
        // a kind of file that cannot be unpacked is left to the developer's page; so is a system with no build listed
        name = "Z-" + sys + ".7z";
        QVERIFY(rc.useListForTests(recompListWithAssets("Z-*.7z", QString(), QString())));
        rc.install("zelda64");
        QTRY_VERIFY(rc.installInfo("zelda64").value("unsupported").toBool());
        QVERIFY(rc.useListForTests(QJsonDocument(QJsonObject{{"apps", QJsonArray{QJsonObject{{"id", "zelda64"}, {"name", "Z"}, {"repo", "dev/zelda64"}}}}}).toJson()));
        QVERIFY(!rc.detail("zelda64").value("installable").toBool());
        rc.install("zelda64");
        QVERIFY(rc.installInfo("zelda64").value("unsupported").toBool());
        // a guest session keeps nothing: nothing to install into
        rc.setInstallRoot(QString());
        QVERIFY(!rc.canInstall());
        rc.install("zelda64");
        QVERIFY(rc.installInfo("zelda64").value("message").toString().contains("guest"));
        // GitHub only for the developer's project of the recomp, over https, and nothing else
        QVERIFY(AppNet::urlAllowed("recomps", QUrl("https://api.github.com/repos/dev/zelda64/releases/latest")));
        QVERIFY(!AppNet::urlAllowed("recomps", QUrl("http://github.com/dev/zelda64")));
        QVERIFY(!AppNet::urlAllowed("recomps", QUrl("https://evil.example/dev/zelda64")));
    }

    void recompInstallLetsThePersonChooseTheBuild()
    {
        fresh();
        QTemporaryDir dir;
        net.setAllowed("recomps", true);
        const QString mine = hop::thisComputersSystem();
        const QByteArray winZip = zipOf({{"G/game.exe", "MZ", 0100755}});
        QString tag = "v1.0";
        ft->handler = [&](const QUrl &u) {
            if (u.host() == "api.github.com")
                return ok(releaseJson("dev/zelda64", tag, {{"Z-" + tag + "-Win64.zip", ""}, {"Z-" + tag + "-x86_64.AppImage", ""}, {"Z-" + tag + "-Linux.tar.gz", ""}, {"Z-" + tag + "-macOS.zip", ""}}));
            return ok(winZip);
        };
        hop::RecompClient rc(&net);
        rc.setInstallRoot(dir.path() + "/installed");
        QVERIFY(rc.useListForTests(recompListWithAssets("Z-*-x86_64.AppImage", QString(), QString())));
        rc.open();
        rc.showBuilds("zelda64");
        QTRY_COMPARE(rc.installInfo("zelda64").value("status").toString(), QString("choose"));
        const QVariantList choices = rc.installInfo("zelda64").value("choices").toList();
        QCOMPARE(choices.size(), 4);
        const QVariantMap first = choices.first().toMap();
        QVERIFY(first.value("recommended").toBool());                                       // what the list says is for this computer comes first
        if (mine == "linux") QCOMPARE(first.value("name").toString(), QString("Z-v1.0-x86_64.AppImage"));
        int tarAt = -1, winAt = -1;
        for (int i = 0; i < choices.size(); ++i) {
            if (choices[i].toMap().value("name").toString().endsWith(".tar.gz")) tarAt = i;
            if (choices[i].toMap().value("name").toString().contains("Win64")) winAt = i;
        }
        QVERIFY(tarAt >= 0 && !choices[tarAt].toMap().value("installable").toBool());          // not unpackable: shown, with why
        QVERIFY(!choices[tarAt].toMap().value("note").toString().isEmpty());
        QVERIFY(winAt >= 0 && choices[winAt].toMap().value("installable").toBool());
        QCOMPARE(choices[winAt].toMap().value("system").toString(), QString("windows"));
        QVERIFY(choices[winAt].toMap().value("note").toString().contains("will not run"));
        QVERIFY(!rc.installInfo("zelda64").value("installed").toBool());                    // choosing installs nothing by itself
        // pick the Windows zip: no checksum anywhere -> asks, then installs that very file
        rc.installBuild("zelda64", "Z-v1.0-Win64.zip");
        QTRY_COMPARE(rc.installInfo("zelda64").value("status").toString(), QString("confirm"));
        rc.installAnyway("zelda64");
        QTRY_VERIFY_WITH_TIMEOUT(rc.installInfo("zelda64").value("status").toString() != "working", 10000);
        qInfo() << rc.installInfo("zelda64").value("status") << rc.installInfo("zelda64").value("message");
        QTRY_COMPARE_WITH_TIMEOUT(rc.installInfo("zelda64").value("status").toString(), QString("installed"), 10000);
        QVERIFY(QFileInfo::exists(rc.folderOf("zelda64") + "/G/game.exe"));
        QCOMPARE(hop::RecompInstall::readInstalled(dir.path() + "/installed").first().sys, QString("windows"));
        // the update brings the same kind of build, though the list names no windows file
        tag = "v1.1";
        rc.checkForUpdate("zelda64");
        QTRY_VERIFY(rc.installInfo("zelda64").value("update").toBool());
        rc.install("zelda64");
        QTRY_COMPARE(rc.installInfo("zelda64").value("status").toString(), QString("confirm"));   // still no checksum anywhere: asks again
        rc.installAnyway("zelda64");
        QTRY_VERIFY_WITH_TIMEOUT(rc.installInfo("zelda64").value("status").toString() != "working", 10000);
        qInfo() << "UPD" << rc.installInfo("zelda64").value("status") << rc.installInfo("zelda64").value("message");
        QTRY_COMPARE_WITH_TIMEOUT(rc.installInfo("zelda64").value("status").toString(), QString("installed"), 10000);
        QCOMPARE(rc.installInfo("zelda64").value("tag").toString(), QString("v1.1"));
        QVERIFY(QFileInfo::exists(dir.path() + "/installed/zelda64/v1.1/G/game.exe"));
        QVERIFY(!QFileInfo::exists(dir.path() + "/installed/zelda64/v1.0"));
        // a file that is not in the release any more is refused
        rc.uninstall("zelda64");
        rc.installBuild("zelda64", "Nothing.zip");
        QTRY_COMPARE(rc.installInfo("zelda64").value("status").toString(), QString("error"));
    }

    void recompSavesAreKnownOnlyFromTheReleaseAndCopiedOnThisComputer()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        const QString ver = root + "/zelda64/v1.0";
        const QString data = hop::RecompSaves::dataDir(root, "zelda64");
        auto put = [](const QString &path, const QByteArray &body) { QDir().mkpath(QFileInfo(path).absolutePath()); QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(body); };
        put(ver + "/run", "#!/bin/sh\n");
        QFile(ver + "/run").setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        put(ver + "/recomplauncher.json", "{\"start\":{\"program\":[\"run\"],\"args\":[\"--data\",\"{data}\",\"--x={install}/y\"]},            \"saves\":[\"{data}/saves\",\"{install}/save/*.sav\",\"{data}/../escape\",\"{other}/y\",\"/etc\",\"{install}/a/../../b\",\"{data}/a?/b\"]}");
        auto man = hop::RecompSaves::readManifest(ver, data);
        QVERIFY(man.found);
        QCOMPARE(man.program, QString("run"));
        QCOMPARE(man.args, (QStringList{"--data", data, "--x=" + ver + "/y"}));
        QCOMPARE(man.saves, (QStringList{"{data}/saves", "{install}/save/*.sav"}));                 // a ".." part, another placeholder, an absolute path: dropped
        // a start section that needs something from Hop-tunes it does not have (the person's game file, ...) is not used
        put(ver + "/recomplauncher.json", "{\"start\":{\"program\":[\"run\"],\"args\":[\"--game\",\"{input:game}\"]}}");
        QVERIFY(hop::RecompSaves::readManifest(ver, data).program.isEmpty());
        put(ver + "/recomplauncher.json", "{\"start\":{\"program\":[\"../run\"]},\"saves\":[\"{data}/saves\",\"{install}/save/*.sav\"]}");
        QVERIFY(hop::RecompSaves::readManifest(ver, data).program.isEmpty());
        QVERIFY(hop::RecompSaves::expandPlace("{data}/x", ver, "").isEmpty());
        QCOMPARE(hop::RecompSaves::expandPlace("{data}", ver, data), data);
        // no release file at all: nothing is known and nothing is guessed
        QVERIFY(hop::RecompSaves::placesFor(hop::RecompSaves::readManifest(root + "/nothing", data), root + "/nothing", data).isEmpty());

        const auto places = hop::RecompSaves::placesFor(hop::RecompSaves::readManifest(ver, data), ver, data);
        QCOMPARE(places.size(), 2);
        QVERIFY(!places[0].exists);
        QVERIFY(hop::RecompSaves::backUp(root, "zelda64", places).contains("no save files"));     // nothing there yet
        put(data + "/saves/slot1.sav", "ONE");
        put(data + "/saves/cache/big.sav", "cache");                                                // a cache folder is never a save
        put(data + "/saves/Game.exe", "MZ");                                                        // a program is never a save
        put(ver + "/save/a.sav", "AAA");
        put(ver + "/save/b.txt", "not matched by *.sav");
        const auto now = hop::RecompSaves::placesFor(hop::RecompSaves::readManifest(ver, data), ver, data);
        QVERIFY(now[0].exists && now[1].exists);
        QCOMPARE(now[1].files, 1);
        QString copy;
        QCOMPARE(hop::RecompSaves::backUp(root, "zelda64", now, &copy), QString());
        QVERIFY(copy.endsWith(".zip"));
        QByteArray zip; { QFile f(hop::RecompSaves::backupDir(root, "zelda64") + "/" + copy); QVERIFY(f.open(QIODevice::ReadOnly)); zip = f.readAll(); }
        QTemporaryDir out;
        QCOMPARE(hop::RecompInstall::extractZip(zip, out.path() + "/x"), QString());
        QVERIFY(QFileInfo::exists(out.path() + "/x/data/saves/slot1.sav"));
        QVERIFY(QFileInfo::exists(out.path() + "/x/install/save/a.sav"));
        QVERIFY(!QFileInfo::exists(out.path() + "/x/data/saves/cache/big.sav"));
        QVERIFY(!QFileInfo::exists(out.path() + "/x/data/saves/Game.exe"));
        QVERIFY(!QFileInfo::exists(out.path() + "/x/install/save/b.txt"));
        // put it back: what is there now is kept first
        put(data + "/saves/slot1.sav", "CHANGED");
        QFile::remove(ver + "/save/a.sav");
        const int before = hop::RecompSaves::listBackups(root, "zelda64").size();
        QCOMPARE(hop::RecompSaves::restore(root, "zelda64", copy, ver, data, now), QString());
        { QFile f(data + "/saves/slot1.sav"); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("ONE")); }
        QVERIFY(QFileInfo::exists(ver + "/save/a.sav"));
        QCOMPARE(hop::RecompSaves::listBackups(root, "zelda64").size(), before + 1);
        QVERIFY(!hop::RecompSaves::restore(root, "zelda64", "../../x.zip", ver, data, now).isEmpty());   // only its own copies
        QVERIFY(!hop::RecompSaves::restore(root, "zelda64", "20200101-000000-000.zip", ver, data, now).isEmpty());
        // only the newest ten stay, newest first
        for (int i = 0; i < 12; ++i) QCOMPARE(hop::RecompSaves::backUp(root, "zelda64", now), QString());
        const auto all = hop::RecompSaves::listBackups(root, "zelda64");
        QCOMPARE(all.size(), 10);
        QVERIFY(all.first().value("name").toString() > all.last().value("name").toString());
        QVERIFY(hop::RecompSaves::removeUserData(root, "zelda64"));
        QVERIFY(!QFileInfo::exists(hop::RecompSaves::userRoot(root, "zelda64")));
    }

    void recompUninstallAndUpdateKeepSavesAndTheDataFolder()
    {
        fresh();
        QTemporaryDir dir;
        const QString root = dir.path() + "/installed";
        const QString ver = root + "/zelda64/v1.0";
        const QString data = hop::RecompSaves::dataDir(root, "zelda64");
        auto put = [](const QString &path, const QByteArray &body) { QDir().mkpath(QFileInfo(path).absolutePath()); QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(body); };
        put(ver + "/run", "#!/bin/sh\n");
        QFile(ver + "/run").setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        put(ver + "/recomplauncher.json", "{\"start\":{\"program\":[\"run\"],\"args\":[\"--data\",\"{data}\"]},\"saves\":[\"{install}/save/*.sav\"]}");
        put(ver + "/save/a.sav", "AAA");
        put(data + "/settings.cfg", "keep");
        hop::RecompInstall::Installed rec; rec.id = "zelda64"; rec.tag = "v1.0"; rec.dir = "zelda64/v1.0"; rec.entry = "run"; rec.sys = hop::thisComputersSystem();
        QVERIFY(hop::RecompInstall::writeInstalled(root, {rec}));
        hop::RecompClient rc(&net);
        rc.setInstallRoot(root);
        const QVariantMap spec = rc.launchSpec("zelda64");
        QCOMPARE(spec.value("program").toString(), QFileInfo(ver + "/run").absoluteFilePath());
        QCOMPARE(spec.value("args").toStringList(), (QStringList{"--data", data}));
        QVERIFY(spec.value("env").toStringList().contains("RECOMPLAUNCHER_DATA=" + data));
        QVERIFY(spec.value("env").toStringList().contains("RECOMPLAUNCHER=1"));
        const QVariantMap info = rc.savesInfo("zelda64");
        QVERIFY(info.value("known").toBool() && info.value("canBackUp").toBool());
        QCOMPARE(info.value("dataFolder").toString(), data);
        QCOMPARE(rc.savesFolderOf("zelda64"), ver + "/save");
        QCOMPARE(rc.backUpSaves("zelda64"), QString());
        QCOMPARE(rc.savesInfo("zelda64").value("backups").toList().size(), 1);
        QVERIFY(!rc.deleteSaveData("zelda64").isEmpty());                                           // not while it is installed
        // uninstall copies what lived inside the folder it is about to delete, and leaves the data folder and the copies
        rc.uninstall("zelda64");
        QVERIFY(!QFileInfo::exists(root + "/zelda64"));
        QVERIFY(QFileInfo::exists(data + "/settings.cfg"));
        QCOMPARE(hop::RecompSaves::listBackups(root, "zelda64").size(), 2);
        const QVariantMap gone = rc.savesInfo("zelda64");
        QVERIFY(!gone.value("installed").toBool() && gone.value("hasData").toBool());
        QCOMPARE(rc.deleteSaveData("zelda64"), QString());
        QVERIFY(!QFileInfo::exists(hop::RecompSaves::userRoot(root, "zelda64")));
    }

    void recompsInstalledByRecompLauncherAreUsedWhereTheyAre()
    {
        fresh();
        QTemporaryDir dir;
        const QString home = dir.path() + "/home", dataHome = home + "/.local/share", root = dir.path() + "/installed";
        auto put = [](const QString &path, const QByteArray &body) { QDir().mkpath(QFileInfo(path).absolutePath()); QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(body); };
        const QString game = home + "/Games/zelda64", other = home + "/Games/other";
        put(game + "/Zelda", "#!/bin/sh\n");
        QFile(game + "/Zelda").setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        put(game + "/recompdata/saves/slot1.sav", "ONE");
        put(other + "/Other", "#!/bin/sh\n");
        QDir().mkpath(root + "/mine");
        auto entry = [](const QString &id, const QString &path, const QString &tag, const QString &exe) {
            return QJsonObject{{"id", id}, {"name", id}, {"repo", "dev/" + id}, {"tag", tag}, {"path", path}, {"exe", exe}, {"asset", "Z-linux-x86_64.zip"}, {"sha256", QString(64, 'a')}, {"verified", true}};
        };
        QJsonObject installed;
        installed["zelda64"] = entry("zelda64", game, "v1.2.2", "Zelda");
        installed["other"] = entry("other", other, "v1", "Other");
        installed["relative"] = entry("relative", "Games/rel", "v1", "x");
        installed["climbs"] = entry("climbs", home + "/Games/../../etc", "v1", "x");
        installed["gone"] = entry("gone", home + "/Games/gone", "v1", "x");
        installed["badtag"] = entry("badtag", game, "../x", "Zelda");
        installed["ours"] = entry("ours", root + "/mine", "v1", "x");
        // everything else in the file (an account, settings, play history) is none of Hop-tunes' business
        put(dataHome + "/com.recomplauncher.app/library.json", QJsonDocument(QJsonObject{{"format", 4}, {"installed", installed}, {"settings", QJsonObject{{"token", "SECRET"}}}}).toJson());
        QCOMPARE(hop::RecompAdopt::libraryFiles(home, dataHome, "").size(), 1);
        put(home + "/.var/app/com.recomplauncher.RecompLauncher/data/com.recomplauncher.app/library.json", "{}");
        QCOMPARE(hop::RecompAdopt::libraryFiles(home, dataHome, "").size(), 2);                    // the Flatpak place too
        QString why;
        const auto found = hop::RecompAdopt::readLibrary(dataHome + "/com.recomplauncher.app/library.json", &why);
        QVERIFY(why.isEmpty());
        QStringList ids; for (const auto &f : found) ids << f.id;
        ids.sort();
        QCOMPARE(ids, (QStringList{"other", "ours", "zelda64"}));                                    // a relative path, a ".." path, a missing folder, a bad release name: left out
        QVERIFY(!hop::RecompAdopt::readLibrary(home + "/.var/app/com.recomplauncher.RecompLauncher/data/com.recomplauncher.app/library.json", &why).size() && !why.isEmpty());

        hop::RecompClient rc(&net);
        rc.setInstallRoot(root);
        QVERIFY(rc.useListForTests(recompListWithAssets("Z-*-x86_64.zip", QString(), QString())));
        const QString libFile = dataHome + "/com.recomplauncher.app/library.json";
        QVERIFY(!rc.installInfo("zelda64").value("installed").toBool());
        const QVariantMap r = rc.adoptFromRecompLauncher("zelda64", libFile);
        QVERIFY(r.value("libraryFound").toBool());
        QCOMPARE(r.value("adopted").toInt(), 1);
        const QVariantMap info = rc.installInfo("zelda64");
        QVERIFY(info.value("installed").toBool() && info.value("adopted").toBool());                // so the page shows play, saves, update
        QCOMPARE(info.value("folder").toString(), game);
        QCOMPARE(info.value("tag").toString(), QString("v1.2.2"));
        QVERIFY(rc.isAdded("zelda64"));
        const QVariantMap spec = rc.launchSpec("zelda64");
        QCOMPARE(spec.value("program").toString(), game + "/Zelda");                                // started where it is
        QVERIFY(spec.value("env").toStringList().contains("RECOMPLAUNCHER_DATA=" + game + "/recompdata"));   // the same data folder RecompLauncher uses: the same saves
        QCOMPARE(rc.savesInfo("zelda64").value("dataFolder").toString(), game + "/recompdata");
        QCOMPARE(rc.adoptFromRecompLauncher("zelda64", libFile).value("alreadyHere").toInt(), 1);   // no duplicates
        const QVariantMap all = rc.adoptFromRecompLauncher("", libFile);
        QCOMPARE(all.value("adopted").toInt(), 0);
        QCOMPARE(all.value("notInList").toInt(), 1);                                                // "other" is not in the list this person has
        QVERIFY(rc.adoptFromRecompLauncher("zelda64", dir.path() + "/nothing.json").value("message").toString().size() > 0);
        // it survives a restart, and uninstall only forgets it
        hop::RecompClient again(&net);
        again.setInstallRoot(root);
        QVERIFY(again.useListForTests(recompListWithAssets("Z-*-x86_64.zip", QString(), QString())));
        QVERIFY(again.installInfo("zelda64").value("adopted").toBool());
        again.uninstall("zelda64");
        QVERIFY(!again.installInfo("zelda64").value("installed").toBool());
        QVERIFY(QFileInfo::exists(game + "/Zelda"));
        QVERIFY(QFileInfo::exists(game + "/recompdata/saves/slot1.sav"));                           // nothing of RecompLauncher's was touched
    }
};

QTEST_MAIN(TestNet)
#include "test_net.moc"
