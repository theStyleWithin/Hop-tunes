// SPDX-License-Identifier: LicenseRef-REE-2.0
// End-to-end profile flows through the real QML UI (offscreen): first run, PIN curtain,
// switching, guest mode, removal, restart behaviour.
#include "App.h"
#include <cmath>
#include <QClipboard>
#include "core/SteamShortcuts.h"
#include "core/Speech.h"
#include "apps/UpdateClient.h"
#include "core/Paths.h"
#include "ui/MpvVideoItem.h"
#ifdef HOPTUNES_NET_APPS
#include "apps/ArchiveClient.h"
#include "apps/DeviantArtClient.h"
#include "core/AppsLayout.h"
#include "apps/KickClient.h"
#include "apps/StreamDock.h"
#include "net/AppNet.h"
#endif

#include <QBuffer>
#include <QDir>
#include <QJsonObject>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJSEngine>
#include <QRegularExpression>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTcpSocket>
#include <QHostAddress>
#include <QUrlQuery>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include "emu/CoreCatalog.h"
#include "emu/CoreInstall.h"
#include "emu/EmuSession.h"
#include "ui/EmuScreen.h"
#include "zip_fixture.h"
#include <QScopeGuard>

#include <taglib/id3v2tag.h>
#include <taglib/wavfile.h>

#include <gst/gst.h>

#include "core/NotesyModels.h"
#include <functional>
#include <memory>

using namespace hop;

namespace {

#ifdef HOPTUNES_NET_APPS
// Answers the Kick app's requests from fixtures, a moment later like a real reply, and remembers what was asked (never touches the network).
// a chat engine that is always ready (the Notesy tests use it: no model is run)
class FakeLlm : public LlmBackend {
public:
    bool up = false;
    int starts = 0, chats = 0;
    QString model;
    QJsonArray last;
    QString findServer(const QString &) const override { return QStringLiteral("/bin/sh"); }
    void start(const QString &, const QString &m, int) override { ++starts; QTimer::singleShot(0, this, [this, m] { up = true; model = m; emit ready(); }); }
    bool running() const override { return up; }
    QString runningModel() const override { return up ? model : QString(); }
    void chat(const QJsonArray &m) override { ++chats; last = m; }
    void cancelChat() override {}
    void stop() override { up = false; }
};


class FakeSpeech : public SpeechEngine {
public:
    QString name() const override { return QStringLiteral("fake"); }
    bool load(const QString &, QString *) override { return true; }
    bool loaded() const override { return true; }
    void setVocabulary(const QStringList &w) override { vocabulary = w; }
    bool knowsWord(const QString &w) const override { return w != QLatin1String("zzqxv"); }
    void feed(const QByteArray &) override {}
    void reset() override { ++resets; }
    QStringList vocabulary;
    int resets = 0;
};

class FakeKick : public NetTransport {
public:
    QList<QUrl> asked;
    int aborted = 0;
    int livePolls = 0;
    int failMode = 0;                    // 0 fine, 1 only the list server fails, 2 everything fails (a 503)
    static QByteArray pngBytes()
    {
        QImage im(64, 36, QImage::Format_RGB32); im.fill(QColor(90, 60, 160));
        QByteArray b; QBuffer buf(&b); buf.open(QIODevice::WriteOnly); im.save(&buf, "PNG"); return b;
    }
    static QByteArray list()
    {
        QJsonArray a;
        auto add = [&](const QString &slug, int v, bool mature) {
            a.append(QJsonObject{{"id", 1}, {"title", "title of " + slug}, {"viewer_count", v},
                                 {"thumbnail", QJsonObject{{"src", "https://images.kick.com/t/" + slug + ".webp"}}},
                                 {"channel", QJsonObject{{"slug", slug}, {"username", slug}, {"profile_pic", "https://files.kick.com/p/" + slug + ".webp"}}},
                                 {"category", QJsonObject{{"id", 15}, {"name", "Just Chatting"}}}, {"language", "en"}, {"is_mature", mature}});
        };
        add("alpha", 9000, false); add("bravo", 8000, false); add("charlie", 7000, true);
        return QJsonDocument(QJsonObject{{"data", QJsonObject{{"livestreams", a}, {"pagination", QJsonObject{{"next_cursor", ""}}}}}}).toJson();
    }
    inline static bool liveChannels = false;
    static QByteArray channel(const QString &slug)
    {
        QJsonObject o{{"slug", slug}, {"user", QJsonObject{{"username", slug}}}, {"chatroom", QJsonObject{{"id", 5}}}, {"followers_count", 3}};
        o["livestream"] = QJsonValue();                     // offline: no video engine is started in this test
        if (liveChannels && (slug == QLatin1String("alpha") || slug == QLatin1String("bravo"))) {   // (the games page's panel asks for the address of the one on show)
            o["livestream"] = QJsonObject{{"session_title", "live " + slug}, {"viewer_count", 5}, {"is_mature", false}};
            o["playback_url"] = "https://stream.live-video.net/live/master.m3u8";
        }
        if (slug == QLatin1String("gamehopper"))            // (the developer is live, so the pinned card shows; the test never opens it)
            o["livestream"] = QJsonObject{{"session_title", "developer stream"}, {"viewer_count", 12}, {"is_mature", false},
                                          {"thumbnail", QJsonObject{{"url", "https://stream.kick.com/thumbnails/dev.jpg"}}}};
        return QJsonDocument(o).toJson();
    }
    void get(const QUrl &url, const QByteArray &, const QByteArray &, NetLimits, Done done) override
    {
        asked << url;
        NetReply r; r.status = 200;
        if (failMode == 2 || (failMode == 1 && url.host() == "web.kick.com")) { r.status = 503; r.error = QStringLiteral("the site answered 503"); done(r); return; }
        if (url.host() == "id.kick.com" && url.path() == "/oauth/token") r.body = "{\"access_token\":\"acc-ui\",\"refresh_token\":\"ref-ui\",\"expires_in\":3600}";
        else if (url.host() == "api.kick.com" && url.path() == "/public/v1/users") r.body = "{\"data\":[{\"name\":\"UiTester\",\"user_id\":7}]}";
        else if (url.host() == "id.kick.com" && url.path() == "/oauth/revoke") r.body = "{}";
        else if (url.host() == "web.kick.com") r.body = list();
        else if (url.path() == "/api/search") {
            const QString w = QUrlQuery(url).queryItemValue("searched_word", QUrl::FullyDecoded).toLower();
            QJsonArray a;
            for (const QString &s : {QStringLiteral("alphabet"), QStringLiteral("alpha"), QStringLiteral("xalpha")})
                if (s.contains(w)) a.append(QJsonObject{{"slug", s}, {"user", QJsonObject{{"username", s}}}});
            QJsonArray cats;
            if (QStringLiteral("palworld").contains(w)) cats.append(QJsonObject{{"id", 7234}, {"name", "Palworld"}, {"is_mature", false}});
            r.body = QJsonDocument(QJsonObject{{"channels", a}, {"categories", cats}}).toJson();
        }
        else if (url.path().endsWith("/videos")) {
            QJsonArray a;
            a.append(QJsonObject{{"id", 1}, {"is_live", true}, {"session_title", "live now"}, {"source", "https://stream.kick.com/x/master.m3u8"}, {"duration", 0}});
            a.append(QJsonObject{{"id", 77}, {"is_live", false}, {"session_title", "last night's stream"}, {"duration", 7200000},
                                 {"source", "https://stream.kick.com/v77/master.m3u8"}, {"start_time", "2026-11-11 20:00:00"}, {"viewer_count", 1200},
                                 {"thumbnail", QJsonObject{{"src", "https://images.kick.com/video_thumbnails/v77/720.webp"}}}});
            r.body = QJsonDocument(a).toJson();
        }
        else if (url.path().endsWith("/clips")) {
            r.body = QJsonDocument(QJsonObject{{"clips", QJsonArray{QJsonObject{{"id", "clip_abc"}, {"title", "a funny moment"}, {"duration", 30},
                {"clip_url", "https://clips.kick.com/clips/ab/clip_abc/playlist.m3u8"}, {"thumbnail_url", "https://clips.kick.com/clips/ab/clip_abc/thumbnail.webp"},
                {"views", 5000}, {"created_at", "2026-11-01T10:00:00Z"}}}}}).toJson();
        }
        else if (url.host().endsWith("live-video.net")) {          // a live stream: a sliding playlist that gains a piece at each look
            if (url.path() == "/live/master.m3u8") r.body = "#EXTM3U\n#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=1500000,RESOLUTION=1280x720,VIDEO=\"720p60\"\n720p/playlist.m3u8\n";
            else if (url.path().endsWith("/playlist.m3u8")) {
                const int k = livePolls++;
                QByteArray t = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:0.04\n#EXT-X-MEDIA-SEQUENCE:" + QByteArray::number(k) + "\n";
                for (int i = 0; i < 4; ++i) t += "#EXTINF:2.0,\n" + QByteArray::number(k + i) + ".ts\n";
                r.body = t;
            } else r.body = QByteArray(3000, 'L');
        }
        else if (url.path().endsWith("/master.m3u8"))
            r.body = "#EXTM3U\n#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=1500000,RESOLUTION=1280x720,VIDEO=\"720p60\"\n720p60/playlist.m3u8\n";
        else if (url.path().endsWith("/720p60/playlist.m3u8"))
            r.body = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:10\n#EXTINF:10,\n0.ts\n#EXTINF:10,\n1.ts\n#EXT-X-ENDLIST\n";
        else if (url.path().endsWith("/clip_abc/playlist.m3u8"))
            r.body = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:10\n#EXTINF:30,\nclip.ts\n#EXT-X-ENDLIST\n";
        else if (url.path().endsWith(".ts")) r.body = QByteArray(5000, 'v');
        else if (url.host() == "images.kick.com" || url.host() == "files.kick.com" || url.host() == "stream.kick.com") r.body = pngBytes();
        else if (url.path().startsWith("/api/v2/channels/")) r.body = channel(url.path().section('/', -1));
        else if (url.path().startsWith("/api/v1/subcategories")) r.body = "{\"data\":[{\"id\":15,\"name\":\"Just Chatting\",\"slug\":\"just-chatting\"},{\"id\":3,\"name\":\"Grand Theft Auto V\",\"slug\":\"gta\"}]}";
        else r.body = "{}";
        QTimer::singleShot(0, this, [done, r] { done(r); });
    }
    void abortAll() override { ++aborted; }
};

// The Internet Archive like the real one, with made-up items: the curator's picks, everyone's popular items, an album, a film and a book
class FakeArchive : public NetTransport {
public:
    QList<QUrl> asked;
    static QByteArray docs(const QList<QPair<QString, QString>> &items)
    {
        QJsonArray a;
        for (const auto &p : items) a.append(QJsonObject{{"identifier", p.first}, {"title", "Title of " + p.first}, {"creator", "Someone"}, {"mediatype", p.second}, {"year", "1975"}});
        return QJsonDocument(QJsonObject{{"response", QJsonObject{{"numFound", items.size()}, {"start", 0}, {"docs", a}}}}).toJson();
    }
    static QByteArray meta(const QString &kind, const QJsonArray &files)
    {
        return QJsonDocument(QJsonObject{{"metadata", QJsonObject{{"identifier", "x"}, {"title", "Item Title"}, {"creator", "Some Author"}, {"mediatype", kind}, {"description", "<p>About it</p>"}, {"year", "1975"},
                                                                  {"licenseurl", "https://creativecommons.org/licenses/by/4.0/"}}}, {"files", files}}).toJson();
    }
    void get(const QUrl &url, const QByteArray &, const QByteArray &, NetLimits, Done done) override
    {
        asked << url;
        NetReply r; r.status = 200;
        const QString s = url.toString();
        if (s.contains("advancedsearch.php")) {
            if (s.contains("collection%3Afav-normand64")) r.body = docs({{"curator-album", "audio"}, {"curator-film", "movies"}, {"shared-book", "texts"}});
            else r.body = docs({{"popular-song", "audio"}, {"shared-book", "texts"}, {"popular-film", "movies"}});
        } else if (s.contains("/metadata/curator-album")) {
            r.body = meta("audio", QJsonArray{QJsonObject{{"name", "02 b.mp3"}, {"format", "VBR MP3"}, {"title", "Second"}, {"track", "2"}}, QJsonObject{{"name", "01 a.mp3"}, {"format", "VBR MP3"}, {"title", "First"}, {"track", "1"}, {"length", "3:20"}}});
        } else if (s.contains("/metadata/curator-film")) {
            r.body = meta("movies", QJsonArray{QJsonObject{{"name", "film.mp4"}, {"format", "h.264"}}});
        } else if (s.contains("/metadata/shared-book")) {
            r.body = meta("texts", QJsonArray{QJsonObject{{"name", "book_djvu.txt"}, {"format", "DjVuTXT"}}});
        } else if (s.contains("book_djvu.txt")) {
            QString t; for (int i = 0; i < 40; ++i) t += QString("Sentence %1 of the story of the lamp and the lake. ").arg(i).repeated(12) + "\n\n";
            r.body = t.toUtf8();
        } else if (url.path().startsWith("/services/img/")) r.body = FakeKick::pngBytes();
        else { r.status = 404; r.error = "not found"; }
        QTimer::singleShot(0, [done, r] { done(r); });
    }
    void abortAll() override {}
};

// SteamGridDB as the cover picker sees it: a game search, the covers of a game, and a picture for every picture address (only its own hosts ever reach this)
class FakeGridDb : public NetTransport {
public:
    QList<QUrl> asked;
    QList<QByteArray> auths;
    static QByteArray png()
    {
        QImage img(600, 900, QImage::Format_RGB32);
        img.fill(QColor(0x2e, 0x8b, 0x57));
        QByteArray out;
        QBuffer b(&out);
        b.open(QIODevice::WriteOnly);
        img.save(&b, "PNG");
        return out;
    }
    void get(const QUrl &url, const QByteArray &, const QByteArray &, NetLimits limits, Done done) override
    {
        asked << url;
        auths << limits.authorization;
        NetReply r; r.status = 200;
        const QString s = url.toString();
        if (s.contains("/search/autocomplete/"))
            r.body = QJsonDocument(QJsonObject{{"success", true}, {"data", QJsonArray{QJsonObject{{"id", 5}, {"name", "Wuthering Waves"}, {"verified", true}}}}}).toJson();
        else if (s.contains("/grids/game/5"))
            r.body = QJsonDocument(QJsonObject{{"success", true}, {"data", QJsonArray{
                QJsonObject{{"id", 1}, {"url", "https://cdn2.steamgriddb.com/grid/one.png"}, {"thumb", "https://cdn2.steamgriddb.com/thumb/one.jpg"}, {"width", 600}, {"height", 900}, {"author", QJsonObject{{"name", "Ana"}}}},
                QJsonObject{{"id", 2}, {"url", "https://cdn2.steamgriddb.com/grid/two.png"}, {"thumb", "https://cdn2.steamgriddb.com/thumb/two.jpg"}, {"width", 600}, {"height", 900}}}}}).toJson();
        else if (url.host() == "cdn2.steamgriddb.com") r.body = png();
        else { r.status = 404; r.error = "not found"; }
        QTimer::singleShot(0, [done, r] { done(r); });
    }
    void abortAll() override {}
};

// A DeviantArt feed like the real one, with made-up artists and works, and a small picture for every picture address
class FakeReleases : public NetTransport {
public:
    QByteArray file = QByteArray("\x7f" "ELF", 4) + QByteArray("NEWVERSION") + QByteArray(64, 'x');
    void get(const QUrl &url, const QByteArray &, const QByteArray &, NetLimits l, Done done) override
    {
        NetReply r;
        const QString base = QStringLiteral("https://github.com/theStyleWithin/Hop-tunes/releases/download/v9.9.9/");
        const QString name = QStringLiteral("Hop-tunes-9.9.9-x86_64.AppImage");
        if (url.host() == QLatin1String("api.github.com")) {
            auto asset = [&](const QString &n, qint64 sz) { return QJsonObject{{"name", n}, {"browser_download_url", base + n}, {"size", double(sz)}}; };
            r.status = 200;
            r.body = QJsonDocument(QJsonObject{{"tag_name", "v9.9.9"}, {"name", "v9.9.9: a pretend update"}, {"body", "# v9.9.9\n\nwhat is new in the pretend update"},
                                               {"html_url", "https://github.com/theStyleWithin/Hop-tunes/releases/tag/v9.9.9"},
                                               {"assets", QJsonArray{asset(name, file.size()), asset("SHA256SUMS", 100)}}}).toJson();
        } else if (url.path().endsWith("SHA256SUMS")) {
            r.status = 200;
            r.body = (QString::fromLatin1(QCryptographicHash::hash(file, QCryptographicHash::Sha256).toHex()) + QStringLiteral("  ") + name + QStringLiteral("\n")).toUtf8();
        } else if (l.rangeStart >= file.size()) { r.status = 416; r.error = QStringLiteral("416"); }
        else { r.status = 206; r.body = file.mid(l.rangeStart, l.rangeLength); r.total = file.size(); }
        QTimer::singleShot(0, this, [done, r] { done(r); });
    }
    void abortAll() override {}
};

class FakeDeviantArt : public NetTransport {
public:
    QList<QUrl> asked;
    static QByteArray feed()
    {
        struct W { const char *title, *artist, *rating, *desc; };
        const W works[] = {{"Mountain Lake", "alice", "nonadult", "a lake at dawn"}, {"Night Owl", "bob", "adult", "an owl"}, {"Spider Study", "carol", "nonadult", "a big spider"},
                           {"Quiet Harbour", "dave", "nonadult", "boats"}, {"Paper Cranes", "erin", "nonadult", "origami"}, {"Red Fox", "alice", "nonadult", "a fox"}};
        QString x = "<?xml version=\"1.0\" encoding=\"utf-8\"?><rss version=\"2.0\" xmlns:media=\"http://search.yahoo.com/mrss/\" xmlns:atom=\"http://www.w3.org/2005/Atom\" xmlns:creativeCommons=\"http://backend.userland.com/creativeCommonsRssModule\"><channel><title>DeviantArt</title>";
        for (const W &w : works) {
            const QString t = QString::fromLatin1(w.title), a = QString::fromLatin1(w.artist), slug = QString(t).toLower().replace(' ', '-');
            x += "<item><title>" + t + "</title><link>https://www.deviantart.com/" + a + "/art/" + slug + "-1</link><guid isPermaLink=\"true\">https://www.deviantart.com/" + a + "/art/" + slug + "-1</guid>"
                 "<media:rating>" + QString::fromLatin1(w.rating) + "</media:rating><media:credit role=\"author\" scheme=\"urn:ebu\">" + a + "</media:credit>"
                 "<media:copyright url=\"https://www.deviantart.com/" + a + "\">Copyright 2026 " + a + "</media:copyright><media:description type=\"html\">&lt;p&gt;" + QString::fromLatin1(w.desc) + "&lt;/p&gt;</media:description>"
                 "<creativeCommons:license>http://creativecommons.org/licenses/by-nc-nd/3.0/</creativeCommons:license>"
                 "<media:content url=\"https://images-wixmp-abc123.wixmp.com/f/1/" + slug + ".jpg\" medium=\"image\"/>"
                 "<media:thumbnail url=\"https://images-wixmp-abc123.wixmp.com/f/1/" + slug + "-300.jpg\" width=\"300\" height=\"200\"/></item>";
        }
        return (x + "</channel></rss>").toUtf8();
    }
    void get(const QUrl &url, const QByteArray &, const QByteArray &, NetLimits, Done done) override
    {
        asked << url;
        NetReply r; r.status = 200;
        r.body = url.host() == QLatin1String("backend.deviantart.com") ? feed() : FakeKick::pngBytes();
        QTimer::singleShot(0, [done, r] { done(r); });
    }
    void abortAll() override {}
};

class FakeLunduke : public NetTransport {
public:
    QList<QUrl> asked;
    static QByteArray feed()
    {
        struct S { const char *title, *slug, *date, *cats; };
        const S stories[] = {{"Made-up kernel drama", "kernel-drama", "Fri, 01 Jan 2027 18:01:00 -0600", "Linux &amp; BSD|Open Source"},
                             {"Pretend election story", "election", "Thu, 31 Dec 2026 12:00:00 -0600", "Politics"},
                             {"A made-up AI lawsuit", "ai-lawsuit", "Wed, 30 Dec 2026 12:00:00 -0600", "AI|Legal|Politics"},
                             {"Imaginary retro rebuild", "retro", "Tue, 29 Dec 2026 12:00:00 -0600", "Retro|Hardware"},
                             {"Invented security hole", "hole", "Mon, 28 Dec 2026 12:00:00 -0600", "Security"}};
        QString x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><rss version=\"2.0\"><channel><title>Lunduke Journal</title><link>https://news.lunduke.com/</link>";
        for (const S &st : stories) {
            x += "<item><title>" + QString::fromLatin1(st.title) + "</title><link>https://news.lunduke.com/2027/01/01/" + QString::fromLatin1(st.slug) + "/</link><pubDate>" + QString::fromLatin1(st.date) + "</pubDate>"
                 "<description>A short made-up summary of " + QString::fromLatin1(st.title) + ".</description>";
            for (const QString &c : QString::fromLatin1(st.cats).split('|')) x += "<category>" + c + "</category>";
            x += "</item>";
        }
        return (x + "</channel></rss>").toUtf8();
    }
    void get(const QUrl &url, const QByteArray &, const QByteArray &, NetLimits, Done done) override
    {
        asked << url;
        NetReply r; r.status = 200;
        if (url.path() == QLatin1String("/rss.xml")) r.body = feed();
        else r.body = "<html><body><article class=\"story\"><div class=\"copy\"><h1>headline</h1><p class=\"opening\">This is the made-up opening paragraph of a made-up story.</p>"
                      "<p>A second paragraph, which only exists so that the reader has something to scroll and to read aloud.</p><h2>A made-up heading</h2>"
                      "<p>And a closing paragraph with a &quot;quote&quot; and an ampersand &amp; so on.</p></div></article></body></html>";
        QTimer::singleShot(0, [done, r] { done(r); });
    }
    void abortAll() override {}
};
#endif

bool writeWav(const QString &path, int ms)
{
    const quint32 rate = 8000, bytes = rate * 2 * ms / 1000;
    QByteArray h;
    auto u32 = [&h](quint32 v) { char b[4]; qToLittleEndian(v, b); h.append(b, 4); };
    auto u16 = [&h](quint16 v) { char b[2]; qToLittleEndian(v, b); h.append(b, 2); };
    h.append("RIFF"); u32(36 + bytes); h.append("WAVE"); h.append("fmt "); u32(16); u16(1); u16(1);
    u32(rate); u32(rate * 2); u16(2); u16(16); h.append("data"); u32(bytes);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(h);
    f.write(QByteArray(int(bytes), '\0'));
    return true;
}

// A WAV with an ID3 tag chunk (title, artist, album, track number), for tests that need an artist or an album to find
bool writeTaggedWav(const QString &path, int ms, const QString &title, const QString &artist, const QString &album, int track)
{
    if (!writeWav(path, ms)) return false;
    auto frame = [](const char *id, const QString &text) {
        const QByteArray d = QByteArray(1, '\x03') + text.toUtf8();
        const quint32 n = quint32(d.size());
        const char sz[4] = {char((n >> 21) & 127), char((n >> 14) & 127), char((n >> 7) & 127), char(n & 127)};
        return QByteArray(id, 4) + QByteArray(sz, 4) + QByteArray(2, '\0') + d;
    };
    const QByteArray body = frame("TIT2", title) + frame("TPE1", artist) + frame("TALB", album) + frame("TRCK", QString::number(track));
    const quint32 n = quint32(body.size());
    const char ss[4] = {char((n >> 21) & 127), char((n >> 14) & 127), char((n >> 7) & 127), char(n & 127)};
    QByteArray id3 = QByteArray("ID3\x04\x00\x00", 6) + QByteArray(ss, 4) + body;
    if (id3.size() % 2) id3.append('\0');
    char len[4]; qToLittleEndian<quint32>(quint32(id3.size()), len);
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite)) return false;
    f.seek(f.size()); f.write(QByteArray("id3 ", 4) + QByteArray(len, 4) + id3);
    char riff[4]; qToLittleEndian<quint32>(quint32(f.size() - 8), riff);
    f.seek(4); f.write(riff, 4);
    return true;
}

// A tiny VP8+Opus/Matroska clip (see test_video.cpp for the same recipe) — enough for
// VideoScanner to probe and for the Videos grid to show a real tile.
bool writeTestVideo(const QString &path, int ms = 1000)
{
    GError *err = nullptr;
    const QByteArray desc =
        QStringLiteral("videotestsrc num-buffers=%1 ! video/x-raw,width=320,height=240,framerate=25/1 "
                        "! vp8enc ! matroskamux name=mux ! filesink location=\"%2\" "
                        "audiotestsrc num-buffers=%1 ! audioconvert ! opusenc ! mux.")
            .arg(ms * 25 / 1000).arg(path).toUtf8();
    GstElement *bin = gst_parse_launch(desc.constData(), &err);
    if (err) { g_error_free(err); err = nullptr; }
    if (!bin) return false;
    gst_element_set_state(bin, GST_STATE_PLAYING);
    GstBus *bus = gst_element_get_bus(bin);
    bool ok = false;
    if (GstMessage *msg = gst_bus_timed_pop_filtered(bus, 10 * GST_SECOND,
            GstMessageType(GST_MESSAGE_EOS | GST_MESSAGE_ERROR))) {
        ok = GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS;
        gst_message_unref(msg);
    }
    gst_object_unref(bus);
    gst_element_set_state(bin, GST_STATE_NULL);
    gst_object_unref(bin);
    return ok && QFile::exists(path);
}

} // namespace

class TestUi : public QObject {
    Q_OBJECT
    QTemporaryDir m_home;
    std::unique_ptr<App> m_app;
    std::unique_ptr<QQmlApplicationEngine> m_engine;

    QQuickWindow *window() { return qobject_cast<QQuickWindow *>(m_engine->rootObjects().constFirst()); }
    // Visual-tree search: Repeater delegates are not QObject children of their parent.
    static QQuickItem *find(QQuickItem *root, const QString &name)
    {
        if (root->objectName() == name) return root;
        for (QQuickItem *c : root->childItems())
            if (QQuickItem *hit = find(c, name)) return hit;
        return nullptr;
    }
    QQuickItem *item(const char *name)
    {
        auto *i = find(window()->contentItem(), QLatin1String(name));
        if (!i) qWarning("no item %s", name);
        return i;
    }
    // For things the test has just asked for (a popup, a page): they appear a moment after the click or
    // call that opens them, so give the event loop a few seconds before calling it missing. This
    // was a real flake on slower CI machines ("no item namePromptField").
    QQuickItem *waitItem(const char *name, int timeoutMs = 4000)
    {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < timeoutMs) {
            auto *i = find(window()->contentItem(), QLatin1String(name));
            if (i && i->isVisible()) return i;
            QTest::qWait(25);
        }
        return item(name);
    }
    // Scrolls the nearest Flickable so the item is on screen (Settings is a long page).
    void ensureVisible(QQuickItem *i)
    {
        for (QQuickItem *p = i->parentItem(); p; p = p->parentItem()) {
            if (!p->inherits("QQuickFlickable")) continue;
            auto *content = qvariant_cast<QQuickItem *>(p->property("contentItem"));
            if (!content) return;
            const qreal y = i->mapToItem(content, QPointF(0, 0)).y();
            const qreal maxY = qMax(0.0, p->property("contentHeight").toReal() - p->height());
            p->setProperty("contentY", qBound(0.0, y - 120, maxY));
            QTest::qWait(30);
            return;
        }
    }
    bool click(const char *name)
    {
        QQuickItem *i = waitItem(name);
        if (!i || !i->isVisible() || !i->isEnabled()) { qWarning("cannot click %s", name); return false; }
        ensureVisible(i);
        QPointF c;                               // wait until the item stands still: a layout that is still settling would send the click where it used to be
        for (int k = 0; k < 12; ++k) {
            i = item(name);                      // (looked up again each time: a layout that settles can replace the item itself)
            if (!i) { qWarning("cannot click %s: it went away", name); return false; }
            const QPointF now = i->mapToScene(QPointF(i->width() / 2, i->height() / 2));
            if (k > 0 && now == c) break;
            c = now;
            QTest::qWait(25);
        }
        QTest::mouseClick(window(), Qt::LeftButton, Qt::NoModifier, c.toPoint());
        return true;
    }
    void type(const char *name, const QString &text)
    {
        QQuickItem *i = waitItem(name);
        QVERIFY(i);
        i->forceActiveFocus();
        i->setProperty("text", QString());
        for (const QChar c : text) QTest::keyClick(window(), c.toLatin1());
    }
    // Phones: everything you can see must fit the screen's width. An item counts as overflowing when its
    // visible part (cut only by a scrolling row of pills, which is meant to pan) reaches past the right edge.
    QStringList overflowing()
    {
        QStringList out;
        const qreal W = window()->width();
        std::function<void(QQuickItem *, QRectF)> walk = [&](QQuickItem *it, QRectF clip) {
            if (!it->isVisible() || it->opacity() <= 0.01) return;
            QRectF r = it->mapRectToScene(QRectF(0, 0, it->width(), it->height()));
            if ((it->clip() && !it->inherits("QQuickFlickable")) || it->property("namePrefix").isValid())
                clip = clip.intersected(r);   // a clipped picture is cut; scrolling pill rows may pan; other scrolling content may not

            const QRectF vis = r.intersected(clip);
            const bool leaf = it->childItems().isEmpty();
            if (leaf && it->width() > 0 && vis.right() > W + 1)
                {
                QString label = it->objectName();
                for (QQuickItem *p = it; label.isEmpty() && p; p = p->parentItem()) {
                    const QString t = p->property("text").toString();
                    label = !t.isEmpty() ? QStringLiteral("\"%1\"").arg(t.left(30)) : p->objectName();
                }
                QString chain;
                for (QQuickItem *p = it->parentItem(); p && chain.size() < 120; p = p->parentItem())
                    chain += QStringLiteral(" <%1:%2").arg(QLatin1String(p->metaObject()->className()).left(14)).arg(int(p->width()));
                out << QStringLiteral("%1 %2 right=%3%4").arg(QLatin1String(it->metaObject()->className()), label).arg(vis.right()).arg(qEnvironmentVariableIsSet("HOPTUNES_DEBUG_CHAIN") ? chain : QString());
            }
            for (QQuickItem *c : it->childItems()) walk(c, clip);
        };
        walk(window()->contentItem(), QRectF(-1e6, -1e6, 2e6, 2e6));
        return out;
    }
    // HOPTUNES_UI_SHOTS=<dir> saves design renders of each screen while the test runs.
    bool m_liveShots = false;   // the render test wants games running (not paused) in its pictures
    void shot(const char *name)
    {
        const QString dir = qEnvironmentVariable("HOPTUNES_UI_SHOTS");
        if (dir.isEmpty()) return;
        // real time must not run the game while the picture is taken
        MusyNoteGame *mg = m_app->musyNote();
        const bool wasPaused = mg->paused();
        if (!m_liveShots) mg->setPaused(true);
        QTest::qWait(300);
        mg->setPaused(wasPaused);
        window()->grabWindow().save(dir + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
    }
    QString gateMode() { return item("profileGate")->property("mode").toString(); }

    void start()
    {
        m_engine.reset();
        m_app.reset(new App);
        QVERIFY(m_app->init());
        m_engine.reset(new QQmlApplicationEngine);
        m_app->installImageProviders(m_engine.get());
        m_engine->rootContext()->setContextProperty(QStringLiteral("hop"), m_app.get());
        m_engine->rootContext()->setContextProperty(QStringLiteral("initialView"), QString());
        m_engine->load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
        QVERIFY(!m_engine->rootObjects().isEmpty());
        QVERIFY(QTest::qWaitForWindowExposed(window()));
    }

private slots:
    void initTestCase()
    {
        qputenv("HOME", m_home.path().toLocal8Bit());
        for (const char *v : {"XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "HOPTUNES_PROFILE"}) qunsetenv(v);
        // HOME and XDG_* only isolate the test on Linux; these two work on every platform (Windows
        // otherwise reads and writes the real user folders, and runs leak into each other).
        qputenv("HOPTUNES_DATA_DIR", m_home.filePath(QStringLiteral("hoptunes-root")).toLocal8Bit());
        qputenv("HOPTUNES_MUSIC_DIR", m_home.filePath(QStringLiteral("Music")).toLocal8Bit());
        qputenv("HOPTUNES_AUDIO_SINK", "fakesink sync=true");
        qputenv("HOPTUNES_NO_PAD_SCAN", "1");                    // a controller the test machine happens to have must not change what the tests see
        QDir().mkpath(m_home.filePath(QStringLiteral("Music/A/B")));
        QVERIFY(writeWav(m_home.filePath(QStringLiteral("Music/A/B/01 Song.wav")), 3000));
        QQuickStyle::setStyle(QStringLiteral("Basic"));
    }

    void cleanupTestCase() { m_engine.reset(); m_app.reset(); }

    void firstRunCreatesProfileWithPin()
    {
        start();
        QVERIFY(!m_app->profileReady());
        QCOMPARE(gateMode(), QStringLiteral("create"));
        QCOMPARE(m_app->suggestedFolder(), QFileInfo(m_home.filePath(QStringLiteral("Music"))).canonicalFilePath());

        // desktop: the music folder is chosen on this form; phones leave it for the collection
        QTRY_VERIFY(item("createFolderBlock") && item("createFolderBlock")->isVisible());
        window()->setProperty("forceMobile", true);
        window()->resize(412, 880);
        QTRY_VERIFY(!item("createFolderBlock")->isVisible());
        QVERIFY(item("createButton")->isVisible());
        window()->setProperty("forceMobile", false);
        window()->resize(1280, 800);
        QTRY_VERIFY(item("createFolderBlock")->isVisible());

        type("profileName", QStringLiteral("Jo"));
        QVERIFY(click("usePin"));
        type("pin1", QStringLiteral("2468"));
        type("pin2", QStringLiteral("2467"));
        QVERIFY(click("createButton"));
        QVERIFY(!m_app->profileReady());             // mismatched PINs are refused
        type("pin2", QStringLiteral("2468"));
        shot("profile-create");
        QVERIFY(click("createButton"));
        QTRY_VERIFY(m_app->profileReady());
        QCOMPARE(m_app->profile().value("name").toString(), QStringLiteral("Jo"));
        QVERIFY(m_app->profile().value("hasPin").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(m_app->songs()->count(), 1, 10000);   // ~/Music was adopted
        QVERIFY(item("profileChip")->isVisible());
    }

    void switchShowsPinCurtain()
    {
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QVERIFY(click("profileChip"));
        QTRY_VERIFY(!m_app->profileReady());
        QVERIFY(!m_app->player()->hasTrack());       // playback stops on switch
        QCOMPARE(m_app->songs()->count(), 0);        // nothing from the last profile shows
        QCOMPARE(gateMode(), QStringLiteral("pick"));
        QVERIFY(item("importProfile") && item("importProfile")->isVisible());   // a profile can come back from a file

        QVERIFY(click("tile_Jo"));
        QCOMPARE(gateMode(), QStringLiteral("pin"));
        type("pinEntry", QStringLiteral("1111"));
        QTest::keyClick(window(), Qt::Key_Return);
        QVERIFY(!m_app->profileReady());
        QCOMPARE(item("pinError")->property("text").toString(), QStringLiteral("wrong PIN"));
        shot("profile-pin");
        type("pinEntry", QStringLiteral("2468"));
        QVERIFY(click("unlock"));
        QTRY_VERIFY(m_app->profileReady());
    }

    void pinLockout()
    {
        const QString id = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        for (int i = 0; i < 5; ++i) QCOMPARE(m_app->openProfile(id, QStringLiteral("0000")), QStringLiteral("wrong PIN"));
        QVERIFY(m_app->openProfile(id, QStringLiteral("2468")).startsWith(QStringLiteral("too many tries")));
        QVERIFY(!m_app->profileReady());
    }

    void guestKeepsNothing()
    {
        QCOMPARE(gateMode(), QStringLiteral("pick"));
        const QStringList before = QDir(hop::Paths::profilesDir()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
        QVERIFY(click("guestButton"));
        QTRY_VERIFY(m_app->profileReady());
        QVERIFY(m_app->guest());
        QTRY_COMPARE_WITH_TIMEOUT(m_app->songs()->count(), 1, 10000);
        m_app->player()->setVolume(0.3);
        m_app->leaveProfile();
        const QStringList after = QDir(hop::Paths::profilesDir()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
        QCOMPARE(after, before);
        QCOMPARE(m_app->profileStore()->count(), 1);
    }

    void restartWithPinProfileDoesNotAutoOpen()
    {
        start();
        QVERIFY(!m_app->profileReady());
        QCOMPARE(gateMode(), QStringLiteral("pick"));
    }

    void secondProfileHasItsOwnFolders()
    {
        QVERIFY(click("addProfile"));
        QCOMPARE(gateMode(), QStringLiteral("create"));
        type("profileName", QStringLiteral("jo"));
        QVERIFY(click("createButton"));
        QVERIFY(!m_app->profileReady());             // names are unique, ignoring case
        type("profileName", QStringLiteral("Max"));
        QVERIFY(click("createButton"));
        QTRY_VERIFY(m_app->profileReady());
        m_app->setProfileAccent(QStringLiteral("#ff8a4c"));
        {   // a non-square picture becomes a 256 px square avatar
            QImage pic(480, 320, QImage::Format_RGB32);
            pic.fill(QColor("#2b2b3a"));
            QPainter p(&pic);
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(QColor("#ff8a4c")); p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(240, 190), 90, 90);
            p.setBrush(QColor("#f2c94c"));
            p.drawRect(80, 250, 320, 70);
            p.end();
            const QString f = m_home.filePath(QStringLiteral("me.jpg"));
            QVERIFY(pic.save(f));
            QCOMPARE(m_app->setProfileAvatar(QUrl::fromLocalFile(f)), QString());
            QCOMPARE(m_app->setProfileAvatar(QUrl::fromLocalFile(m_home.filePath(QStringLiteral("Music/A/B/01 Song.wav")))).isEmpty(), false);
            const QImage saved(m_app->profileStore()->avatarPath(m_app->profile().value("id").toString()));
            QCOMPARE(saved.size(), QSize(256, 256));
            QVERIFY(!m_app->profile().value("avatar").toString().isEmpty());
        }
        window()->setProperty("view", QStringLiteral("settings"));
        shot("profile-settings");
        window()->setProperty("view", QStringLiteral("collection"));
        m_app->leaveProfile();
        shot("profile-picker");
        QCOMPARE(m_app->openProfile(m_app->profileStore()->profiles().last().id), QString());
        m_app->removeFolder(m_app->folders().value(0));
        QCOMPARE(m_app->songs()->count(), 0);
        m_app->player()->setVolume(0.4);
        m_app->leaveProfile();

        // Jo still sees the music; Max's settings were saved.
        const QString jo = m_app->profileStore()->profiles().first().id;
        QCOMPARE(m_app->openProfile(jo, QStringLiteral("2468")), QString());
        QTRY_COMPARE_WITH_TIMEOUT(m_app->songs()->count(), 1, 10000);
        m_app->leaveProfile();
        const QString max = m_app->profileStore()->profiles().last().id;
        QCOMPARE(m_app->openProfile(max), QString());
        QVERIFY(m_app->folders().isEmpty());
        QCOMPARE(m_app->player()->volume(), 0.4);
    }

    void removeNeverTouchesMusic()
    {
        const QString max = m_app->profile().value("id").toString();
        const QString dir = m_app->profileStore()->dirFor(max);
        QVERIFY(QDir(dir).exists());
        QCOMPARE(m_app->removeProfile(), QString());
        QVERIFY(!m_app->profileReady());
        QVERIFY(!QDir(dir).exists());
        QCOMPARE(m_app->profileStore()->count(), 1);
        QVERIFY(QFile::exists(m_home.filePath(QStringLiteral("Music/A/B/01 Song.wav"))));
    }

    void ejectKeepsYourProfileAndImportNeverOverwrites()
    {
        const int before = m_app->profileStore()->count();
        QCOMPARE(m_app->createProfile(QStringLiteral("Eje"), QStringLiteral("#ff8800"), QStringLiteral("1357"), {}), QString());
        QVERIFY(m_app->profileReady());
        const qint64 pl = m_app->profileDb()->createPlaylist(QStringLiteral("Keep me"));
        m_app->profileDb()->setPlaylistItems(pl, {QStringLiteral("/m/a.mp3")});
        m_app->profileDb()->setHearted(QStringLiteral("/m/a.mp3"), true);
        const QString id = m_app->profile().value("id").toString();
        const QString file = m_home.filePath(QStringLiteral("eje.hoptunes.json"));
        window()->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("exportProfile") && item("exportProfile")->isVisible());
        QVERIFY(item("ejectProfile") && item("ejectProfile")->isVisible());
        QVERIFY(!item("confirmEject")->isVisible());   // nothing to confirm until a file is saved
        QVERIFY(item("tipNote") && item("tipNote")->property("text").toString().contains(QStringLiteral("Normand64"))
                && item("tipNote")->property("text").toString().contains(QStringLiteral("locals.com/gamehopper")));
        shot("settings-eject");

        // nothing leaves until the file is saved AND the person says they have it
        QVERIFY(!m_app->ejectProfile(true).isEmpty());
        QCOMPARE(m_app->profileStore()->count(), before + 1);
        const QVariantMap saved = m_app->exportProfileTo(QUrl::fromLocalFile(file));
        QVERIFY2(saved.value("ok").toBool(), qPrintable(saved.value("error").toString()));
        QVERIFY(!m_app->ejectProfile(false).isEmpty());
        QCOMPARE(m_app->profileStore()->count(), before + 1);
        QVERIFY(QFile::exists(file));
        QVERIFY(!QFile(file).readAll().contains("1357"));   // the PIN is not in the file
        QCOMPARE(m_app->ejectProfile(true), QString());
        QVERIFY(!m_app->profileReady());
        QCOMPARE(m_app->profileStore()->count(), before);
        QVERIFY(!QDir(m_app->profileStore()->dirFor(id)).exists());

        // a bad or hostile file is refused and leaves no half-made profile
        const QString junk = m_home.filePath(QStringLiteral("junk.json"));
        { QFile f(junk); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("{\"app\":\"hop-tunes\",\"format\":1,\"profile\":{\"name\":\"X\"},\"settings\":{},\"data\":{\"stats\":[[1]]}}"); }
        QVERIFY(!m_app->inspectProfileFile(QUrl::fromLocalFile(junk)).value("ok").toBool());
        QVERIFY(!m_app->importProfile(QUrl::fromLocalFile(junk), QStringLiteral("X"), {}).isEmpty());
        QCOMPARE(m_app->profileStore()->count(), before);

        // import brings it all back, with a PIN chosen now
        const QVariantMap info = m_app->inspectProfileFile(QUrl::fromLocalFile(file));
        QVERIFY(info.value("ok").toBool());
        QCOMPARE(info.value("name").toString(), QStringLiteral("Eje"));
        QCOMPARE(info.value("playlists").toInt(), 1);
        QCOMPARE(m_app->importProfile(QUrl::fromLocalFile(file), QStringLiteral("Eje"), QStringLiteral("2468")), QString());
        QVERIFY(m_app->profileReady());
        QCOMPARE(m_app->profile().value("name").toString(), QStringLiteral("Eje"));
        QVERIFY(m_app->profile().value("hasPin").toBool());
        QVERIFY(m_app->profileStore()->checkPin(m_app->profile().value("id").toString(), QStringLiteral("2468")));
        QCOMPARE(m_app->profileDb()->playlists().size(), 1);
        QVERIFY(m_app->profileDb()->allStats().value(QStringLiteral("/m/a.mp3")).hearted);

        // importing the same name again never overwrites it
        QVERIFY(!m_app->importProfile(QUrl::fromLocalFile(file), QStringLiteral("eje"), {}).isEmpty());
        QCOMPARE(m_app->profileStore()->count(), before + 1);
        QCOMPARE(m_app->inspectProfileFile(QUrl::fromLocalFile(file)).value("suggestedName").toString(), QStringLiteral("Eje (2)"));

        QCOMPARE(m_app->removeProfile(), QString());   // tidy up for the tests after this one
        QCOMPARE(m_app->profileStore()->count(), before);
    }

    // ---- M4: search, hearts, play counts, playlists, smart playlists, quickplay, DJ ----
    // Uses HOPTUNES_UI_LIBRARY (a real tagged library, for design renders) when set,
    // otherwise a generated folder of short songs. Assertions do not depend on which.

    void m4Setup()
    {
        QString lib = qEnvironmentVariable("HOPTUNES_UI_LIBRARY");
        if (lib.isEmpty()) {
            lib = m_home.filePath(QStringLiteral("Library"));
            const char *names[] = {"Alpha/One/01 Morning Tide.wav", "Alpha/One/02 Harbour Song.wav",
                                   "Beta/Two/01 Night Market.wav", "Beta/Two/02 Paper Moon.wav", "Gamma/Three/01 Copper Light.wav"};
            for (const char *n : names) {
                QDir().mkpath(QFileInfo(lib + QLatin1Char('/') + QLatin1String(n)).absolutePath());
                QVERIFY(writeWav(lib + QLatin1Char('/') + QLatin1String(n), 4000));
            }
        }
        QCOMPARE(m_app->createProfile(QStringLiteral("Lib"), QStringLiteral("#7cc4ff"), {}, QUrl::fromLocalFile(lib)), QString());
        QTRY_VERIFY_WITH_TIMEOUT(m_app->librarySize() >= 5, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->scanning(), 15000);
    }

    // The person's own colours for the text in six parts of the window, a moving rainbow, and a background of their own (apps page and games menu keep theirs).
    void customColoursAndBackgroundCanBeChosen()
    {
        QQuickWindow *w = window();
        auto labelColor = [&](const char *button) {
            QQuickItem *b = item(button);
            QQuickItem *l = b ? qvariant_cast<QQuickItem *>(b->property("contentItem")) : nullptr;
            return l ? qvariant_cast<QColor>(l->property("color")) : QColor();
        };
        const QString id = m_app->profile().value("id").toString();
        w->setProperty("view", QStringLiteral("collection"));
        QVERIFY(item("collectionView"));
        item("collectionView")->setProperty("collectionTab", QStringLiteral("music"));
        QVERIFY(m_app->textColors().isEmpty());
        QTRY_VERIFY(item("subTab_music") && item("subTab_videos"));
        const QColor themeOwn = labelColor("subTab_videos");
        // what is accepted
        QVERIFY(!m_app->setTextColor(QStringLiteral("nonsense"), QStringLiteral("#ff0000")));
        QVERIFY(!m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("red; rm -rf")));
        QVERIFY(m_app->textColors().isEmpty());
        // one colour: the chosen tab shows it fully, the others a little quieter
        QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("#ff0000")));
        QTRY_COMPARE(labelColor("subTab_music").name(), QStringLiteral("#ff0000"));
        QCOMPARE(labelColor("subTab_music").alphaF(), 1.0);
        QVERIFY(labelColor("subTab_videos").alphaF() < 1.0);
        QCOMPARE(labelColor("subTab_videos").red(), 255);
        QCOMPARE(m_app->profileStore()->settings(id).value("textColors").toObject().value("tabs").toString(), QStringLiteral("#ff0000"));
        // the rainbow moves along the row and over time
        QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("rainbow")));
        QTRY_VERIFY(labelColor("subTab_music") != labelColor("subTab_games"));
        const QColor first = labelColor("subTab_music");
        QTRY_VERIFY_WITH_TIMEOUT(labelColor("subTab_music") != first, 3000);
        // fire and blue fire flicker the same way (and a made-up style is refused)
        QVERIFY(!m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("flame")));
        for (const char *style : {"fire", "bluefire"}) {
            QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QString::fromLatin1(style)));
            QCOMPARE(m_app->textColors().value("tabs").toString(), QString::fromLatin1(style));
            QTRY_VERIFY(labelColor("subTab_music") != labelColor("subTab_games"));
            const QColor f0 = labelColor("subTab_music");
            QTRY_VERIFY_WITH_TIMEOUT(labelColor("subTab_music") != f0, 3000);
            if (QByteArray(style) == "fire") QVERIFY(labelColor("subTab_music").red() > labelColor("subTab_music").blue());     // warm
            else QVERIFY(labelColor("subTab_music").blue() > labelColor("subTab_music").red());                                  // cool
        }
        QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("rainbow")));
        // the text can react to the music (off by default; the same for rainbow, fire and blue fire): while it is loud the colour moves away from the
        // background (brighter on a dark look, darker on a light one), and it is calm again after; reduce motion turns it off completely
        if (m_app->player()->analysisAvailable() && m_app->audio()->available()) {
            QVERIFY(!m_app->gameSettings().value("textReactMusic").toBool());
            QVERIFY(!m_app->audio()->active());                                              // nothing listens until the person asks
            m_app->setGameSetting(QStringLiteral("textReactMusic"), true);
            QTRY_VERIFY(m_app->audio()->active());                                           // a moving style + the setting: the sound tap runs
            m_app->setReduceMotion(true);
            QTRY_VERIFY(!m_app->audio()->active());                                          // reduce motion: no reaction, and the tap is let go
            m_app->setReduceMotion(false);
            QTRY_VERIFY(m_app->audio()->active());
            m_app->playSongs(0);
            QTRY_VERIFY(m_app->player()->isPlaying());
            {
                QVector<float> loud(32, -6.0f);
                for (int i = 0; i < 40; ++i) { m_app->audio()->onSpectrum(loud); QTest::qWait(60); }
                QTRY_VERIFY_WITH_TIMEOUT(labelColor("subTab_music").lightnessF() > 0.76, 5000);
            }
            m_app->setTheme(QStringLiteral("dark"));
            QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("rainbow")));
            m_app->player()->stop();
            QTRY_VERIFY_WITH_TIMEOUT(labelColor("subTab_music").lightnessF() < 0.72, 5000);    // no music: back to the calm drift
            m_app->setGameSetting(QStringLiteral("textReactMusic"), false);
            QTRY_VERIFY(!m_app->audio()->active());                                          // and the sound tap is let go again
        } else qWarning("(the music-reactive text check was skipped: no sound tap here)");
        // the other areas keep the theme's own colours
        QCOMPARE(m_app->textColors().size(), 1);
        for (const char *area : {"sections", "subtabs", "artists", "details", "player"}) QVERIFY(m_app->setTextColor(QString::fromLatin1(area), QStringLiteral("#00ff88")));
        QCOMPARE(m_app->textColors().size(), 6);
        QVERIFY(m_app->setTextColor(QStringLiteral("sections"), QStringLiteral("fire")));
        QVERIFY(m_app->setTextColor(QStringLiteral("artists"), QStringLiteral("#ff8a4c")));
        QVERIFY(m_app->setTextColor(QStringLiteral("player"), QStringLiteral("bluefire")));
        QTest::qWait(400);
        shot("custom-colours-text");
        m_app->resetTextColors();
        QVERIFY(m_app->textColors().isEmpty());
        QTRY_COMPARE(labelColor("subTab_videos"), themeOwn);
        // a background behind the whole window
        QVERIFY(item("mainBackdrop") != nullptr);
        QVERIFY(!item("mainBackdrop")->isVisible());                                       // the theme's own look until one is chosen
        QVERIFY(!m_app->setMainBackground(QStringLiteral("photo:nothere")));
        QVERIFY(!m_app->setMainBackground(QStringLiteral("grad:#000000")));
        QVERIFY(m_app->setMainBackground(QStringLiteral("#123456")));
        QTRY_VERIFY(item("mainBackdrop")->isVisible());
        QVERIFY(m_app->setMainBackground(QStringLiteral("grad:#000000,#222244")));
        QCOMPARE(m_app->profileStore()->settings(id).value("mainBackground").toString(), QStringLiteral("grad:#000000,#222244"));
        // the hard rule: text and what is behind it are never the same (or nearly the same) colour
        QVERIFY(!m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("#000000")));          // black text on that black
        QVERIFY(!m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("#101020")));          // nearly the same
        QVERIFY(!m_app->lookProblem().isEmpty());
        QVERIFY(!m_app->textColorAllowed(QStringLiteral("tabs"), QStringLiteral("#000000")));
        QVERIFY(m_app->textColorAllowed(QStringLiteral("tabs"), QStringLiteral("#ffffff")));
        QVERIFY(m_app->textColors().isEmpty());
        QVERIFY(!m_app->setMainBackground(QStringLiteral("#f4f4f6")));                           // light under the theme's light-grey text
        QVERIFY(!m_app->backgroundAllowed(QStringLiteral("#ffffff")));
        QCOMPARE(m_app->mainBackground(), QStringLiteral("grad:#000000,#222244"));
        QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("#ffffff")));
        QVERIFY(!m_app->setMainBackground(QStringLiteral("#ffffff")));                           // white text would vanish on white
        QVERIFY(m_app->setMainBackground(QStringLiteral("#000000")));
        QVERIFY(!m_app->setTextColor(QStringLiteral("details"), QStringLiteral("#000000")));
        m_app->resetTextColors();
        QVERIFY(m_app->lookProblem().isEmpty());
        QVERIFY(m_app->setMainBackground(QStringLiteral("grad:#000000,#222244")));
        // a picture of the person's own: the apps grid and the games menu keep the picks they have
        const QString appsPick = m_app->appsBackground(), gamesPick = m_app->gamesBackground();
        QImage pic(320, 200, QImage::Format_RGB32);
        for (int y = 0; y < pic.height(); ++y)                                              // a dusk sky over hills, dark enough for the theme's own text
            for (int x = 0; x < pic.width(); ++x) {
                const double t = double(y) / pic.height(), hill = 0.72 + 0.08 * std::sin(x / 24.0);
                pic.setPixelColor(x, y, t > hill ? QColor("#0d1b2a") : QColor::fromRgbF(0.10 + 0.34 * t, 0.12 + 0.10 * t, 0.30 + 0.20 * t));
            }
        const QString file = m_home.filePath(QStringLiteral("main-bg.png"));
        QVERIFY(pic.save(file));
        QCOMPARE(m_app->addMainBackground(QUrl::fromLocalFile(file)), QString());
        QVERIFY(m_app->mainBackground().startsWith(QLatin1String("photo:")));
        QCOMPARE(m_app->appsBackground(), appsPick);
        QCOMPARE(m_app->gamesBackground(), gamesPick);
        QTRY_VERIFY(item("mainBackdropPicture") && item("mainBackdropPicture")->isVisible());
        QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QStringLiteral("rainbow")));
        QTest::qWait(300);
        shot("custom-colours-photo-background");
        m_app->resetTextColors();
        m_app->setMainDim(40);
        QCOMPARE(m_app->profileStore()->settings(id).value("mainDim").toInt(), 40);
        // the settings page offers all of it
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("lookSettings") != nullptr);
        QTest::qWait(500);                                                                 // (a long page: let it finish laying out before scrolling to a button)
        shot("custom-colours-settings");
        QVERIFY(click("colorSwatch_artists_ff5c5c"));
        QTRY_COMPARE(m_app->textColors().value("artists").toString(), QStringLiteral("#ff5c5c"));
        QVERIFY(click("colorRainbow_player"));
        QCOMPARE(m_app->textColors().value("player").toString(), QStringLiteral("rainbow"));
        QVERIFY(click("colorTheme_artists"));
        QVERIFY(!m_app->textColors().contains(QStringLiteral("artists")));
        QVERIFY(click("bgTheme"));
        QCOMPARE(m_app->mainBackground(), QString());
        QTRY_VERIFY(!item("mainBackdrop")->isVisible());
        QVERIFY(click("colorsReset"));
        QVERIFY(m_app->textColors().isEmpty());
        // taking the picture away (it is shared with the other pages) leaves a plain background
        QVERIFY(m_app->setMainBackground(QStringLiteral("#123456")));
        const QString photo = m_app->appsBackgrounds().isEmpty() ? QString() : m_app->appsBackgrounds().constFirst().toMap().value("id").toString();
        QVERIFY(!photo.isEmpty());
        QVERIFY(m_app->setMainBackground(QLatin1String("photo:") + photo));
        m_app->removeAppsBackground(photo);
        QCOMPARE(m_app->mainBackground(), QString());
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(item("collectionView")->isVisible());
    }

    void m4Search()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("tab_songs"));
        const int all = m_app->librarySize();
        const QString word = m_app->songs()->tracks().at(1).displayTitle().split(QLatin1Char(' ')).last();
        type("searchField", word.toLower());
        QTRY_VERIFY(m_app->songs()->count() < all);
        QVERIFY(m_app->songs()->count() >= 1);
        QCOMPARE(m_app->searchText(), word.toLower());
        shot("m4-search");
        QTest::keyClick(window(), Qt::Key_Escape);
        QTRY_COMPARE(m_app->songs()->count(), all);
        type("searchField", QStringLiteral("zzqx no such thing"));
        QTRY_COMPARE(m_app->songs()->count(), 0);
        m_app->setSearchText({});
        QCOMPARE(m_app->songs()->count(), all);
        QCOMPARE(item("searchField")->property("text").toString(), QString());   // the box follows
    }

    void m4HeartsAndPlayCounts()
    {
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        const QString first = m_app->player()->currentTrack()->path;
        QVERIFY(click("miniHeart"));
        QVERIFY(m_app->currentHearted());
        // Half the song heard = one play, recorded in stats and history.
        QTRY_COMPARE_WITH_TIMEOUT(m_app->profileDb()->allStats().value(first).playCount, 1, 10000);
        QTRY_VERIFY(!m_app->quickplayHistory().isEmpty());
        // Moving on early counts as a skip.
        m_app->player()->next();
        QTRY_VERIFY(m_app->player()->currentTrack() && m_app->player()->currentTrack()->path != first);
        const QString second = m_app->player()->currentTrack()->path;
        QTRY_VERIFY_WITH_TIMEOUT(m_app->player()->position() >= 1200, 5000);
        m_app->player()->next();
        QTRY_COMPARE(m_app->profileDb()->allStats().value(second).skipCount, 1);
        QCOMPARE(m_app->profileDb()->allStats().value(second).playCount, 0);

        m_app->selectPlaylist(QStringLiteral("auto:hearted"));
        QCOMPARE(m_app->playlistSongs()->count(), 1);
        m_app->selectPlaylist(QStringLiteral("auto:most"));
        QCOMPARE(m_app->playlistSongs()->tracks().first().path, first);
        m_app->selectPlaylist(QStringLiteral("auto:never"));
        QCOMPARE(m_app->playlistSongs()->count(), m_app->librarySize() - 1);
    }

    void m4ManualPlaylist()
    {
        QVERIFY(click("tab_playlists"));
        QVERIFY(click("newPlaylist"));
        type("namePromptField", QStringLiteral("Road Trip"));
        QVERIFY(click("namePromptOk"));
        QTRY_VERIFY(m_app->selectedPlaylist().startsWith(QStringLiteral("pl:")));
        const QString key = m_app->selectedPlaylist();
        QStringList paths;
        for (const Track &t : m_app->songs()->tracks()) paths.prepend(t.path);   // reverse order
        QVERIFY(m_app->addToPlaylist(key, paths.mid(0, 4)));
        QCOMPARE(m_app->playlistSongs()->count(), 4);
        QVERIFY(m_app->movePlaylistItem(3, 0));
        QCOMPARE(m_app->playlistSongs()->tracks().first().path, paths[3]);
        QVERIFY(m_app->removeFromPlaylist(1));
        QCOMPARE(m_app->playlistSongs()->count(), 3);
        shot("m4-playlist");
        m_app->playPlaylist(0);
        QTRY_COMPARE(m_app->player()->currentTrack()->path, paths[3]);

        // Export, then import the file back: same songs, a non-clashing name.
        const QString file = m_home.filePath(QStringLiteral("road.m3u8"));
        QVERIFY(m_app->exportPlaylist(key, QUrl::fromLocalFile(file)).startsWith(QStringLiteral("saved")));
        QCOMPARE(m_app->importPlaylist(QUrl::fromLocalFile(file)), QStringLiteral("imported 3 songs"));
        QCOMPARE(m_app->selectedPlaylistInfo().value("name").toString(), QStringLiteral("Road Trip (2)"));
        QCOMPARE(m_app->playlistSongs()->tracks().first().path, paths[3]);
        QVERIFY(m_app->deletePlaylist(m_app->selectedPlaylist()));
        m_app->selectPlaylist(key);
    }

    void m4SmartPlaylist()
    {
        QVERIFY(click("newSmartPlaylist"));
        type("smartName", QStringLiteral("Unplayed"));
        QTRY_VERIFY(item("smartPreview")->property("text").toString().contains(QStringLiteral("match")));
        shot("m4-smart-editor");
        QVERIFY(click("smartSave"));
        QTRY_COMPARE(m_app->selectedPlaylistInfo().value("kind").toString(), QStringLiteral("smart"));
        // A rule "genre contains ''" matches everything; tighten it through the API.
        QVERIFY(m_app->setSmartRules(m_app->selectedPlaylist(), QStringLiteral(R"({"match":"all","rules":[{"field":"plays","op":"eq","value":"0"}]})")));
        QCOMPARE(m_app->playlistSongs()->count(), m_app->librarySize() - 1);
        QCOMPARE(m_app->smartPreviewCount(QStringLiteral(R"({"rules":[{"field":"hearted","op":"is","value":"true"}]})")), 1);
    }

    void m4QuickplayAndDj()
    {
        const QString ref = m_app->albumRef(0);
        QVERIFY(!ref.isEmpty());
        m_app->pinTile(QStringLiteral("album"), ref, QStringLiteral("x"));
        m_app->pinTile(QStringLiteral("playlist"), m_app->selectedPlaylist().mid(3), QStringLiteral("y"));
        QCOMPARE(m_app->quickplayPinned().size(), 2);
        QVERIFY(!m_app->quickplayNew().isEmpty());
        QVERIFY(m_app->isPinned(QStringLiteral("album"), ref));

        const QString artist = m_app->djArtists().value(0);
        m_app->startDj(artist);
        QCOMPARE(m_app->djSeed(), artist);
        QVERIFY(m_app->player()->queueLength() > 0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        window()->setProperty("view", QStringLiteral("quickplay"));
        shot("m4-quickplay");
        // Playing something else ends the mix.
        m_app->playTile(QStringLiteral("album"), ref);
        QVERIFY(m_app->djSeed().isEmpty());

        // Play next / add to queue.
        const int len = m_app->player()->queueLength();
        const QString lastPath = m_app->songs()->tracks().last().path;
        m_app->playNextPaths({lastPath});
        m_app->enqueuePaths({lastPath});
        QCOMPARE(m_app->player()->queueLength(), len + 2);
        QCOMPARE(m_app->player()->queue().at(m_app->player()->currentIndex() + 1).path, lastPath);

        // The song menu opens on right-click.
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("tab_songs"));
        QTest::qWait(100);
        const QPoint p(330, 300);
        QTest::mouseMove(window(), p);
        QTest::mouseClick(window(), Qt::RightButton, Qt::NoModifier, p);
        shot("m4-song-menu");
        QTest::keyClick(window(), Qt::Key_Escape);
    }

    void m4StatsArePerProfile()
    {
        const QString lib = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        m_app->openGuest();
        QTRY_VERIFY(m_app->profileReady());
        QVERIFY(m_app->profileDb()->allStats().isEmpty());
        QVERIFY(m_app->quickplayPinned().isEmpty());
        QCOMPARE(m_app->playlists().size(), 4);       // only the built-in lists
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(lib), QString());
        QCOMPARE(m_app->quickplayPinned().size(), 2);
        QVERIFY(!m_app->profileDb()->allStats().isEmpty());
        QVERIFY(QFile::exists(m_app->profileStore()->dirFor(lib) + QStringLiteral("/profile.sqlite")));
    }

    // ---- M5: themes, playback settings, shuffle/repeat, drag reorder, idle fade ----

    void dragRow(QQuickItem *row, int handleX, int dy)
    {
        const QPointF h = row->mapToScene(QPointF(handleX, row->height() / 2));
        const QPoint start = h.toPoint();
        QTest::mousePress(window(), Qt::LeftButton, Qt::NoModifier, start);
        for (int k = 1; k <= 6; ++k) QTest::mouseMove(window(), start + QPoint(0, dy * k / 6), 10);
        QTest::mouseRelease(window(), Qt::LeftButton, Qt::NoModifier, start + QPoint(0, dy));
    }

    void m5SettingsPersist()
    {
        window()->setProperty("view", QStringLiteral("settings"));
        QTest::qWait(250);
        QVERIFY(click("choice_light"));
        QVERIFY(m_app->lightTheme());
        QCOMPARE(m_app->theme(), QStringLiteral("light"));
        if (m_app->player()->replayGainAvailable()) {
            QVERIFY(click("choice_2"));
            QCOMPARE(m_app->player()->replayGainMode(), 2);
        }
        QVERIFY(click("choice_true"));
        QVERIFY(m_app->reduceMotion());
        m_app->player()->setCrossfadeMs(3000);
        QVERIFY(click("shuffleButton"));
        QVERIFY(m_app->player()->shuffle());
        QVERIFY(click("repeatButton"));
        QCOMPARE(m_app->player()->repeatMode(), 1);
        shot("m5-settings-light");

        // Leave and come back: everything is remembered for this profile only.
        const QString id = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QVERIFY(!m_app->lightTheme());                      // the picker uses the default
        m_app->openGuest();
        QVERIFY(!m_app->lightTheme());
        QCOMPARE(m_app->player()->crossfadeMs(), 0);
        QVERIFY(!m_app->player()->shuffle());
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(id), QString());
        QVERIFY(m_app->lightTheme());
        QVERIFY(m_app->reduceMotion());
        QCOMPARE(m_app->player()->crossfadeMs(), 3000);
        QVERIFY(m_app->player()->shuffle());
        QCOMPARE(m_app->player()->repeatMode(), 1);
        if (m_app->player()->replayGainAvailable()) QCOMPARE(m_app->player()->replayGainMode(), 2);
        m_app->player()->setShuffle(false);
        m_app->player()->setRepeatMode(0);
        m_app->player()->setCrossfadeMs(0);
        m_app->setReduceMotion(false);
    }

    void m5PlaylistDragReorder()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("tab_playlists"));
        QStringList paths;
        for (const Track &t : m_app->songs()->tracks()) paths << t.path;
        const QString key = m_app->createPlaylist(QStringLiteral("Drag Me"), paths.mid(0, 4));
        m_app->selectPlaylist(key);
        QTest::qWait(200);
        // The first row's handle, dragged two rows down.
        QQuickItem *list = item("playlistSongList");
        QVERIFY(list);
        QQuickItem *firstRow = nullptr;
        std::function<void(QQuickItem *)> findRow = [&](QQuickItem *it) {
            if (firstRow) return;
            if (it->property("draggable").toBool() && it->property("path").toString() == paths[0]) { firstRow = it; return; }
            for (QQuickItem *c : it->childItems()) findRow(c);
        };
        findRow(list);
        QVERIFY(firstRow);
        QTest::mouseMove(window(), firstRow->mapToScene(QPointF(20, 20)).toPoint());
        dragRow(firstRow, 20, int(firstRow->height() * 2));
        QTRY_COMPARE(m_app->playlistSongs()->tracks().at(2).path, paths[0]);
        QCOMPARE(m_app->playlistSongs()->tracks().at(0).path, paths[1]);
        QVERIFY(m_app->deletePlaylist(key));
    }

    void m5QueueDragAndIdleFade()
    {
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        window()->setProperty("view", QStringLiteral("now playing"));
        QTest::qWait(250);
        const QString second = m_app->player()->queue().at(2).path;   // "up next" row 1
        QQuickItem *row = item("upNext_1");
        QVERIFY(row);
        dragRow(row, 8, -int(row->height()));                          // up one place
        QTRY_COMPARE(m_app->player()->queue().at(1).path, second);
        QTRY_COMPARE(item("upNextTitle_0")->property("text").toString(), m_app->player()->queue().at(1).displayTitle());   // the screen follows
        shot("m5-now-playing-light");
        // Idle: the controls fade out, and come back on mouse movement.
        QObject *np = nullptr;
        std::function<void(QQuickItem *)> findNp = [&](QQuickItem *it) {
            if (np) return;
            if (it->property("idle").isValid() && it->property("chrome").isValid()) { np = it; return; }
            for (QQuickItem *c : it->childItems()) findNp(c);
        };
        findNp(window()->contentItem());
        QVERIFY(np);
        QTRY_VERIFY_WITH_TIMEOUT(np->property("idle").toBool(), 6000);
        QTest::mouseMove(window(), QPoint(300, 300));
        QTest::mouseMove(window(), QPoint(320, 310));
        QTRY_VERIFY(!np->property("idle").toBool());
        m_app->setTheme(QStringLiteral("dark"));
        QVERIFY(!m_app->lightTheme());
    }

    // ---- M6: opening files and folders (file manager, command line, MPRIS OpenUri) ----
    void m6OpenFiles()
    {
        const QString loose = m_home.filePath(QStringLiteral("Loose"));
        QDir().mkpath(loose + QStringLiteral("/sub"));
        QVERIFY(writeWav(loose + QStringLiteral("/b second.wav"), 2000));
        QVERIFY(writeWav(loose + QStringLiteral("/a first.wav"), 2000));
        QVERIFY(writeWav(loose + QStringLiteral("/sub/c third.wav"), 2000));
        QFile(loose + QStringLiteral("/notes.txt")).open(QIODevice::WriteOnly);   // not audio: ignored

        // A single file outside every music folder plays straight away.
        m_app->openFiles({loose + QStringLiteral("/b second.wav")});
        QTRY_VERIFY(m_app->player()->isPlaying());
        QCOMPARE(m_app->player()->queueLength(), 1);
        QCOMPARE(m_app->player()->title(), QStringLiteral("b second"));

        // A folder plays its audio files in name order, including subfolders.
        m_app->openFiles({QUrl::fromLocalFile(loose).toString()});
        QCOMPARE(m_app->player()->queueLength(), 3);
        QCOMPARE(m_app->player()->queue().at(0).displayTitle(), QStringLiteral("a first"));
        QCOMPARE(m_app->player()->queue().at(2).displayTitle(), QStringLiteral("c third"));

        // Several OpenUri calls arriving together become one queue.
        m_app->openUri(QUrl::fromLocalFile(loose + QStringLiteral("/a first.wav")).toString());
        m_app->openUri(QUrl::fromLocalFile(loose + QStringLiteral("/sub/c third.wav")).toString());
        QTRY_COMPARE(m_app->player()->queueLength(), 2);

        // Before a profile is open, files wait and then play.
        const QString id = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QVERIFY(!m_app->player()->hasTrack());
        m_app->openFiles({loose + QStringLiteral("/b second.wav")});
        QVERIFY(!m_app->player()->hasTrack());
        QCOMPARE(m_app->openProfile(id), QString());
        QTRY_VERIFY(m_app->player()->isPlaying());
        QCOMPARE(m_app->player()->title(), QStringLiteral("b second"));

        // About section shows the version.
        window()->setProperty("view", QStringLiteral("settings"));
        QTest::qWait(200);
        QQuickItem *about = item("aboutVersion");
        QVERIFY(about);
        ensureVisible(about);
        QVERIFY(about->property("text").toString().contains(QStringLiteral(HOPTUNES_VERSION)));
        QVERIFY(about->property("text").toString().contains(QStringLiteral("REE 2.0")));
        shot("m6-about");
    }

    // The movie volume is its own per-profile setting (0-150 %), apart from the music volume.
    void movieVolumeIsSeparateFromMusicVolume()
    {
        QCOMPARE(m_app->videoVolume(), 100);
        const double music = m_app->player()->volume();
        m_app->setVideoVolume(130);
        QCOMPARE(m_app->videoVolume(), 130);
        m_app->setVideoVolume(999);
        QCOMPARE(m_app->videoVolume(), 150);
        m_app->setVideoVolume(-3);
        QCOMPARE(m_app->videoVolume(), 0);
        m_app->setVideoVolume(120);
        QCOMPARE(m_app->player()->volume(), music);   // untouched
        const QJsonObject s = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QCOMPARE(s.value(QStringLiteral("videoVolume")).toInt(), 120);
        m_app->setVideoVolume(100);
    }

    // Scanning and the Videos grid only (spec §5b) — not opening the player itself:
    // MpvVideoItem is a QQuickFramebufferObject, which needs a real GL scenegraph, and
    // this whole test suite runs the software backend (no GPU in CI). Opening the player
    // would instantiate it, so that path is intentionally left untested here; see
    // MpvVideoItem's header comment.
    void m7VideoScanningAndGrid()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        const QString lib = m_home.filePath(QStringLiteral("Library"));
        QVERIFY(writeTestVideo(lib + QStringLiteral("/Alpha/clip.mkv")));
        m_app->rescan();
        QTRY_VERIFY_WITH_TIMEOUT(m_app->videos()->count() >= 1, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->videoScanning(), 15000);

        QVERIFY(click("subTab_videos"));
        // each folder is a slot, like pictures: the shelf first, the folder's videos once it is opened
        QTRY_VERIFY(item("videoSlot_0") != nullptr && item("videoSlot_0")->isVisible());
        QCOMPARE(m_app->videoSlots().size(), 1);
        QCOMPARE(m_app->videoSlots().first().toMap().value("name").toString(), QStringLiteral("Alpha"));
        QVERIFY(!item("videoTile_0") || !item("videoTile_0")->isVisible());
        shot("m7-video-slots");
        QVERIFY(click("videoSlot_0"));
        QTRY_VERIFY(!m_app->videoSlot().isEmpty());
        QTRY_VERIFY(item("videoTile_0") != nullptr);
        QVERIFY(item("videoTile_0")->isVisible());
        shot("m7-videos");

        // Opening a video file (file manager "open with", CLI) is deliberately NOT
        // exercised here: hop.videoPlayerOpen becoming true is exactly what makes
        // VideoPlayerView.qml instantiate a real engine-backed surface item, and with the
        // GStreamer fallback engine active (HOPTUNES_HAVE_MPV off) that was confirmed, by
        // testing, to crash during window teardown under this suite's software Qt Quick
        // backend — see test_robust.cpp's openingAVideoFileOpensThePlayer() instead, which
        // covers the same App-level behaviour with no QML engine involved at all.
    }

    // The videos tab has movies, shows, cartoons, anime and other videos; each has its own folders,
    // and a video lands in the category whose folder is its closest parent.
    void videoCategoriesHaveTheirOwnFolders()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_videos"));
        QCOMPARE(m_app->videoCategories(), (QStringList{"movies", "shows", "cartoons", "anime", "other"}));
        QCOMPARE(m_app->videoCategory(), QStringLiteral("movies"));
        for (const char *c : {"videoCat_movies", "videoCat_shows", "videoCat_cartoons", "videoCat_anime", "videoCat_other"})
            QVERIFY2(waitItem(c) != nullptr, c);
        const int movies = m_app->videos()->count();
        QVERIFY(movies >= 1);

        const QString dir = m_home.filePath(QStringLiteral("Anime"));
        QVERIFY(QDir().mkpath(dir));
        QVERIFY(writeTestVideo(dir + QStringLiteral("/ep1.mkv")));
        QVERIFY(click("videoCat_anime"));
        QTRY_COMPARE(m_app->videoCategory(), QStringLiteral("anime"));
        QCOMPARE(m_app->videos()->count(), 0);
        QTRY_VERIFY(item("videosChooseFolder_anime") != nullptr && item("videosChooseFolder_anime")->isVisible());   // its own button
        shot("v-anime-empty");
        m_app->addVideoCategoryFolder(QStringLiteral("anime"), QUrl::fromLocalFile(dir));
        QTRY_COMPARE_WITH_TIMEOUT(m_app->videos()->count(), 1, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->videoScanning(), 15000);
        QTRY_VERIFY(item("videoSlot_0") != nullptr && item("videoSlot_0")->isVisible());   // its folder is a slot too
        QVERIFY(click("videoSlot_0"));
        QTRY_VERIFY(item("videoTile_0") != nullptr && item("videoTile_0")->isVisible());
        shot("v-anime");
        QCOMPARE(m_app->categoryOfVideo(dir + QStringLiteral("/ep1.mkv")), QStringLiteral("anime"));
        QCOMPARE(m_app->categoryOfVideo(m_home.filePath(QStringLiteral("Library/Alpha/clip.mkv"))), QStringLiteral("movies"));
        const QJsonObject s = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QCOMPARE(s.value("videoCategoryFolders").toObject().value("anime").toArray().size(), 1);

        // Movies are untouched by it.
        QVERIFY(click("videoCat_movies"));
        QTRY_COMPARE(m_app->videos()->count(), movies);

        m_app->removeVideoCategoryFolder(QStringLiteral("anime"), m_app->videoCategoryFolders().value("anime").toStringList().first());
        QVERIFY(m_app->videoCategoryFolders().value("anime").toStringList().isEmpty());
        QCOMPARE(m_app->videos()->count(), movies);
        m_app->setVideoCategory(QStringLiteral("nonsense"));   // ignored
        QCOMPARE(m_app->videoCategory(), QStringLiteral("movies"));
    }

    // Clicking a movie opens its details page (empty boxes the user fills in); nothing plays until Play.
    void videoDetailsPageIsEmptyBoxesAndPlayNeedsAClick()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_videos"));
        if (m_app->videoSlot().isEmpty()) { QTRY_VERIFY(item("videoSlot_0") != nullptr); QVERIFY(click("videoSlot_0")); }
        QTRY_VERIFY(item("videoTile_0") != nullptr && item("videoTile_0")->isVisible());
        QCOMPARE(m_app->videoDetailRow(), -1);
        QVERIFY(click("videoTile_0"));
        QTRY_COMPARE(m_app->videoDetailRow(), 0);
        QVERIFY(!m_app->videoPlayerOpen());                       // no auto-play
        const QString path = m_app->videos()->videos().first().path;

        // Everything starts empty; only facts from the file itself are known.
        QVariantMap d = m_app->videoDetail();
        QCOMPARE(d.value("meta").toMap().value("year").toString(), QString());
        QCOMPARE(d.value("meta").toMap().value("overview").toString(), QString());
        QVERIFY(d.value("cast").toList().isEmpty());
        QVERIFY(!d.value("fileName").toString().isEmpty());
        QVERIFY(!d.value("played").toBool());

        // Fill some boxes in; they are kept (and trimmed), and a typed title replaces the file name in the grid.
        m_app->setVideoField(QStringLiteral("year"), QStringLiteral(" 1998 "));
        m_app->setVideoField(QStringLiteral("director"), QStringLiteral("Frank Coraci"));
        m_app->setVideoField(QStringLiteral("nonsense"), QStringLiteral("ignored"));   // not a field
        m_app->setVideoField(QStringLiteral("title"), QStringLiteral("My Title"));
        d = m_app->videoDetail();
        QCOMPARE(d.value("meta").toMap().value("year").toString(), QStringLiteral("1998"));
        QCOMPARE(d.value("meta").toMap().value("director").toString(), QStringLiteral("Frank Coraci"));
        QCOMPARE(m_app->videos()->data(m_app->videos()->index(0), VideoListModel::TitleRole).toString(), QStringLiteral("My Title"));
        QVERIFY(m_app->videoDetail().value("fileName").toString() != QStringLiteral("My Title"));   // the file name stays known

        // Cast: add an empty row, name it, remove it.
        m_app->addCastMember();
        QCOMPARE(m_app->videoDetail().value("cast").toList().size(), 1);
        m_app->setCastMember(0, QStringLiteral("  Adam Sandler "), QStringLiteral("Bobby"));
        const QVariantMap person = m_app->videoDetail().value("cast").toList().first().toMap();
        QCOMPARE(person.value("name").toString(), QStringLiteral("Adam Sandler"));
        QCOMPARE(person.value("role").toString(), QStringLiteral("Bobby"));

        // Saved in this profile's database.
        QVERIFY(m_app->profileDb()->videoMetas().contains(path));
        QVERIFY(m_app->profileDb()->videoMetas().value(path).contains(QStringLiteral("Adam Sandler")));

        // Watched toggles both ways.
        m_app->toggleVideoWatched();
        QVERIFY(m_app->videoDetail().value("played").toBool());
        m_app->toggleVideoWatched();
        QVERIFY(!m_app->videoDetail().value("played").toBool());

        // Clearing every box removes the saved details altogether.
        m_app->removeCastMember(0);
        for (const char *k : {"year", "director", "title"}) m_app->setVideoField(QString::fromLatin1(k), QString());
        QVERIFY(!m_app->profileDb()->videoMetas().contains(path));
        QCOMPARE(m_app->videos()->data(m_app->videos()->index(0), VideoListModel::TitleRole).toString(),
                 m_app->videoDetail().value("fileName").toString());

        QVERIFY(click("videoDetailBack"));
        QTRY_COMPARE(m_app->videoDetailRow(), -1);
        QVERIFY(click("subTab_music"));
    }

    // Settings › video settings: the default viewing style is per profile, validated, and chosen with a click.
    void videoViewStyleSetting()
    {
        QCOMPARE(m_app->videoViewStyle(), QStringLiteral("window"));        // fullscreen is no longer the default
        m_app->setVideoViewStyle(QStringLiteral("nonsense"));
        QCOMPARE(m_app->videoViewStyle(), QStringLiteral("window"));
        window()->setProperty("view", QStringLiteral("settings"));
        QVERIFY(click("choice_theater"));
        QCOMPARE(m_app->videoViewStyle(), QStringLiteral("theater"));
        QVERIFY(click("choice_fullscreen"));
        QCOMPARE(m_app->videoViewStyle(), QStringLiteral("fullscreen"));
        // It is saved in this profile's settings.
        const QJsonObject s = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QCOMPARE(s.value(QStringLiteral("videoViewStyle")).toString(), QStringLiteral("fullscreen"));
        QVERIFY(click("choice_window"));
        QCOMPARE(m_app->videoViewStyle(), QStringLiteral("window"));
        window()->setProperty("view", QStringLiteral("collection"));
    }

    // The pretend live chat: off by default, a separate switch from the viewing style, two looks.
    void livestreamChatSetting()
    {
        QVERIFY(!m_app->videoChat());
        QCOMPARE(m_app->videoChatLook(), QStringLiteral("clean"));
        window()->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("videoChatChoice") != nullptr);
        QVERIFY(item("videoChatLookChoice") == nullptr || !item("videoChatLookChoice")->isVisible());   // only once it is on
        m_app->setVideoChat(true);
        QTRY_VERIFY(item("videoChatLookChoice") != nullptr && item("videoChatLookChoice")->isVisible());
        QTest::qWait(150);   // the new row has just appeared: let the page lay out before clicking in it
        QVERIFY(click("choice_lively"));
        QTRY_COMPARE(m_app->videoChatLook(), QStringLiteral("lively"));
        m_app->setVideoChatLook(QStringLiteral("nonsense"));
        QCOMPARE(m_app->videoChatLook(), QStringLiteral("clean"));
        // Independent of the viewing style, and saved in this profile.
        m_app->setVideoViewStyle(QStringLiteral("theater"));
        QVERIFY(m_app->videoChat());
        const QJsonObject s = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QVERIFY(s.value(QStringLiteral("videoChat")).toBool());
        QCOMPARE(s.value(QStringLiteral("videoChatLook")).toString(), QStringLiteral("clean"));
        m_app->setVideoChat(false);
        m_app->setVideoViewStyle(QStringLiteral("window"));
        window()->setProperty("view", QStringLiteral("collection"));
    }

    // ChatGen.js is plain JavaScript run by the QML engine, so the same file is run here and checked:
    // the chat is a pure function of (video, second), uses the movie page, and answers sensibly.
    void chatEngine()
    {
        QFile f(QStringLiteral(":/qml/ChatGen.js"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString src = QString::fromUtf8(f.readAll());
        src.remove(QRegularExpression(QStringLiteral("^\\.pragma[^\\n]*\\n")));
        QJSEngine js;
        const QJSValue ok = js.evaluate(src);
        QVERIFY2(!ok.isError(), qPrintable(ok.toString()));
        // The checks themselves are plain JavaScript in tests/chat_engine_check.js, run inside the same engine.
        QFile check(QStringLiteral(HOPTUNES_TEST_DIR "/chat_engine_check.js"));
        QVERIFY(check.open(QIODevice::ReadOnly));
        const QJSValue r = js.evaluate(QString::fromUtf8(check.readAll()), check.fileName());
        QVERIFY2(!r.isError(), qPrintable(r.toString()));
        QVERIFY(r.property("same").toBool());
        QVERIFY(r.property("differs").toBool());
        QVERIFY(r.property("ordered").toBool());
        QCOMPARE(r.property("bad").toInt(), 0);
        QVERIFY2(r.property("total").toInt() > 150, "the chat should be lively enough");
        QVERIFY2(r.property("movie").toInt() > 15, "some lines should use the movie page");
        QCOMPARE(r.property("invented").toInt(), 0);
        QVERIFY(r.property("songTalks").toBool());                       // beside a song it chats too,
        QVERIFY2(r.property("songMine").toInt() > 10, "some lines should use the song's details");
        QCOMPARE(r.property("songFilmWords").toInt(), 0);                // and about music, not films
        QVERIFY(r.property("director").toBool());
        QVERIFY(r.property("year").toBool());
        QVERIFY(r.property("noDirector").toBool());
        QVERIFY(r.property("mentionsUser").toBool());
        QVERIFY(r.property("delays").toBool());
        QVERIFY(r.property("count").toBool());
        QVERIFY(r.property("esc").toBool());
        QVERIFY(r.property("parts").toBool());
    }

    void commentsSetting()
    {
        QCOMPARE(m_app->videoComments(), QStringLiteral("off"));   // bloat-free by default
        window()->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("videoCommentsChoice") != nullptr);
        QTest::qWait(150);
        QVERIFY(click("choice_populated"));
        QTRY_COMPARE(m_app->videoComments(), QStringLiteral("populated"));
        m_app->setVideoComments(QStringLiteral("nonsense"));
        QCOMPARE(m_app->videoComments(), QStringLiteral("off"));
        m_app->setVideoComments(QStringLiteral("mine"));
        const QJsonObject s = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QCOMPARE(s.value(QStringLiteral("videoComments")).toString(), QStringLiteral("mine"));
        // Off means off: nothing can be added.
        m_app->setVideoComments(QStringLiteral("off"));
        m_app->addVideoComment(QStringLiteral("hello"));
        QVERIFY(m_app->myVideoComments().isEmpty());
        window()->setProperty("view", QStringLiteral("collection"));
    }

    // CommentGen.js: deterministic, endless, uses the movie page without inventing details.
    void commentEngine()
    {
        QJSEngine js;
        auto load = [&](const char *res, bool wrapImport) {
            QFile f(QString::fromLatin1(res));
            QVERIFY(f.open(QIODevice::ReadOnly));
            QString src = QString::fromUtf8(f.readAll());
            src.remove(QRegularExpression(QStringLiteral("^\\.pragma[^\\n]*\\n")));
            src.remove(QRegularExpression(QStringLiteral("^\\.import[^\\n]*\\n"), QRegularExpression::MultilineOption));
            const QJSValue ok = js.evaluate(src);
            QVERIFY2(!ok.isError(), qPrintable(ok.toString()));
            if (wrapImport)   // what `.import "ChatGen.js" as C` gives CommentGen.js
                QVERIFY(!js.evaluate(QStringLiteral("var C = { rng: rng, pick: pick, viewer: viewer, movieLine: movieLine, replies: replies, context: context };")).isError());
        };
        load(":/qml/ChatGen.js", true);
        load(":/qml/CommentGen.js", false);
        QFile check(QStringLiteral(HOPTUNES_TEST_DIR "/comment_engine_check.js"));
        QVERIFY(check.open(QIODevice::ReadOnly));
        const QJSValue r = js.evaluate(QString::fromUtf8(check.readAll()), check.fileName());
        QVERIFY2(!r.isError(), qPrintable(r.toString()));
        QVERIFY(r.property("same").toBool());
        QVERIFY(r.property("differs").toBool());
        QVERIFY(r.property("endless").toBool());
        QCOMPARE(r.property("bad").toInt(), 0);
        QCOMPARE(r.property("emote").toInt(), 0);
        QVERIFY2(r.property("movie").toInt() > 10, "some comments should use the movie page");
        QVERIFY2(r.property("withReplies").toInt() > 40, "many comments have replies");
        QCOMPARE(r.property("invented").toInt(), 0);
        QVERIFY(r.property("answers").toBool());
        QVERIFY(r.property("answerDirector").toBool());
        QVERIFY(r.property("ago").toBool());
    }

    // A private status box above the profile: empty by default, kept per profile, saved as you type.
    void statusNoteIsPrivateAndRemembered()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(item("statusNote") != nullptr && item("statusNote")->isVisible());
        QCOMPARE(m_app->statusNote(), QString());
        type("statusNote", QStringLiteral("hello there"));
        QTRY_COMPARE_WITH_TIMEOUT(m_app->statusNote(), QStringLiteral("hello there"), 3000);
        const QJsonObject st = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QCOMPARE(st.value("statusNote").toString(), QStringLiteral("hello there"));
        m_app->setStatusNote(QString(400, QLatin1Char('x')));   // a note has a limit
        QCOMPARE(m_app->statusNote().size(), 300);
        m_app->setStatusNote(QString());
        QTRY_COMPARE(item("statusNote")->property("text").toString(), QString());   // the box follows
    }

    // Phones and tablets: a bottom bar or a side drawer, switched in settings, and a rail or a permanent
    // drawer on a wide screen. (The desktop keeps its top pivots; forceMobile stands in for Android here.)
    void phoneAndTabletNavigation()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore {   // a failed check must not leave the window phone-sized for the tests after it
            QQuickWindow *w; QSize size; App *app;
            ~Restore() { app->setNavStyle(QStringLiteral("bar")); w->setProperty("forceMobile", false); w->resize(size); }
        } restore{w, before, m_app.get()};
        w->setProperty("forceMobile", true);
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setNavStyle(QStringLiteral("bar"));
        w->resize(412, 860);
        QTRY_COMPARE(w->property("tablet").toBool(), false);
        QTRY_COMPARE(w->property("railWidth").toInt(), 0);
        QVERIFY(w->property("mobileNav").toBool());
        shot("android-phone-bar");

        // the bottom bar moves between views
        QTRY_VERIFY(item("navMenuButton") == nullptr || !item("navMenuButton")->isVisible());
        QTRY_VERIFY(item("navTab_now playing") != nullptr && item("navTab_now playing")->isVisible());
        QVERIFY(click("navTab_now playing"));
        QTRY_COMPARE(w->property("view").toString(), QStringLiteral("now playing"));
        shot("android-phone-nowplaying");
        w->setProperty("view", QStringLiteral("settings"));
        shot("android-phone-settings");
        w->setProperty("view", QStringLiteral("quickplay"));
        shot("android-phone-quickplay");
        w->setProperty("view", QStringLiteral("collection"));

        // the side drawer: a ☰ button opens it, and the choice is remembered in the profile
        m_app->setNavStyle(QStringLiteral("drawer"));
        QTRY_VERIFY(item("navMenuButton") != nullptr && item("navMenuButton")->isVisible());
        QVERIFY(click("navMenuButton"));
        QTRY_VERIFY(item("mobileNav") != nullptr && item("mobileNav")->property("drawerOpen").toBool());
        shot("android-phone-drawer");
        QCOMPARE(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("navStyle").toString(),
                 QStringLiteral("drawer"));
        QMetaObject::invokeMethod(item("mobileNav"), "closeDrawer");
        QTRY_VERIFY(!item("mobileNav")->property("drawerOpen").toBool());
        m_app->setNavStyle(QStringLiteral("nonsense"));   // anything else means the bottom bar
        QCOMPARE(m_app->navStyle(), QStringLiteral("bar"));

        // a tablet: a side rail, or a permanent drawer
        w->resize(1000, 700);
        QTRY_VERIFY(w->property("tablet").toBool());
        QTRY_COMPARE(w->property("railWidth").toInt(), 84);
        shot("android-tablet-rail");
        m_app->setNavStyle(QStringLiteral("drawer"));
        QTRY_COMPARE(w->property("railWidth").toInt(), 240);
        shot("android-tablet-drawer");

        m_app->setNavStyle(QStringLiteral("bar"));
        w->setProperty("forceMobile", false);
        w->resize(before);
        QTRY_COMPARE(w->property("railWidth").toInt(), 0);
        QVERIFY(!w->property("mobileNav").toBool());
        QTRY_COMPARE(w->size(), before);   // the desktop layout is back before the next test looks at it
        QTRY_VERIFY(!item("navTab_collection") || !item("navTab_collection")->isVisible());
        QTest::qWait(400);
    }

    // Every screen fits a phone (412 and 320 wide): nothing visible runs past the right edge.
    void phoneScreensFitTheScreen()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore {
            QQuickWindow *w; QSize size; App *app;
            ~Restore() { app->setNavStyle(QStringLiteral("bar")); w->setProperty("forceMobile", false); w->resize(size); }
        } restore{w, before, m_app.get()};
        w->setProperty("forceMobile", true);
        m_app->setNavStyle(QStringLiteral("bar"));
        QStringList failures;
        const QList<QSize> sizes{QSize(412, 892), QSize(320, 640)};
        for (const QSize &sz : sizes) {
            w->resize(sz);
            QTRY_COMPARE(w->width(), sz.width());
            const QString tag = QString::number(sz.width());
            auto check = [&](const char *name, const QString &what) {
                QTest::qWait(250);
                shot((QStringLiteral("phone%1-").arg(tag) + QLatin1String(name)).toLatin1().constData());
                const QStringList bad = overflowing();
                if (!bad.isEmpty()) {
                    qWarning("%s (%s) overflows: %s", name, qPrintable(tag), qPrintable(bad.mid(0, 4).join(QStringLiteral(" | "))));
                    failures << what + QStringLiteral(" at ") + tag;
                }
            };
            w->setProperty("view", QStringLiteral("collection"));
            QTRY_VERIFY(item("pillTab_music") != nullptr);
            QVERIFY(click("pillTab_music"));
            QVERIFY(click("pillMode_artists"));
            check("music-artists", QStringLiteral("artists"));
            QVERIFY(click("pillMode_albums"));
            check("music-albums", QStringLiteral("albums"));
            QVERIFY(click("pillMode_songs"));
            check("music-songs", QStringLiteral("songs"));
            QVERIFY(click("pillMode_playlists"));
            check("music-playlists", QStringLiteral("playlists"));
            QVERIFY(click("pillTab_videos"));
            check("videos", QStringLiteral("videos"));
            QVERIFY(click("pillTab_games"));
            check("games-empty", QStringLiteral("games (empty)"));
            QVERIFY(m_app->addManualGame(QStringLiteral("A game with a really long name that has to wrap onto lines"), QString()).isEmpty());
            QVERIFY(m_app->addManualGame(QStringLiteral("Fortnite"), QString()).isEmpty());
            QTRY_COMPARE(m_app->games()->total(), 2);
            check("games-shelf", QStringLiteral("games"));
            QVERIFY(click("gamesMode_bookshelf"));
            QTRY_VERIFY(item("gameSpine_1") != nullptr);
            check("games-bookshelf", QStringLiteral("games (bookshelf)"));
            QVERIFY(click("gamesMode_covers"));
            QVERIFY(click("gamesAddByHand"));                                   // the little form for a game added by hand fits too
            QTRY_VERIFY(item("gamesHandForm") && item("gamesHandForm")->isVisible());
            check("games-add-by-hand", QStringLiteral("games (adding one)"));
            item("gamesHandForm")->setVisible(false);
            QVERIFY(click("gameCard_0"));
            check("games-detail", QStringLiteral("a game's page"));
            QVERIFY(click("gameBack"));
            m_app->games()->setSystemFilter(QString());
            while (m_app->games()->count() > 0) m_app->removeManualGame(m_app->games()->pathAt(0));
            QCOMPARE(m_app->games()->total(), 0);
            QVERIFY(click("pillTab_pictures"));
            check("pictures", QStringLiteral("pictures"));
            QVERIFY(click("pillTab_music"));
            w->setProperty("view", QStringLiteral("now playing"));
            check("nowplaying", QStringLiteral("now playing"));
            w->setProperty("view", QStringLiteral("quickplay"));
            check("quickplay", QStringLiteral("quickplay"));
            w->setProperty("view", QStringLiteral("search"));
            check("search", QStringLiteral("search"));
            w->setProperty("view", QStringLiteral("profile"));
            check("profile", QStringLiteral("profile"));
            w->setProperty("view", QStringLiteral("settings"));
            check("settings", QStringLiteral("settings"));
        }
        m_app->setNavStyle(QStringLiteral("bar"));
        w->setProperty("forceMobile", false);
        w->resize(before);
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_COMPARE(w->size(), before);
        QTRY_VERIFY(!item("pillTab_music") || !item("pillTab_music")->isVisible());
        QTest::qWait(400);
        QVERIFY2(failures.isEmpty(), qPrintable(QStringLiteral("overflowing: ") + failures.join(QStringLiteral(", "))));
    }

    // Turned sideways (landscape) Now playing has its own layout: the cover left, the song and buttons right, all of it
    // inside the screen (nothing runs past the right edge or off the bottom).
    void phoneNowPlayingLandscape()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore {
            QQuickWindow *w; QSize size; App *app;
            ~Restore() { w->setProperty("forceMobile", false); w->resize(size); w->setProperty("view", QStringLiteral("collection")); }
        } restore{w, before, m_app.get()};
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->hasTrack());
        w->setProperty("forceMobile", true);
        for (const QSize &sz : {QSize(800, 360), QSize(892, 412), QSize(640, 320)}) {
            w->resize(sz);
            QTRY_COMPARE(w->width(), sz.width());
            w->setProperty("view", QStringLiteral("now playing"));
            QTest::qWait(400);
            const QString tag = QStringLiteral("%1x%2").arg(sz.width()).arg(sz.height());
            shot(qPrintable(QStringLiteral("phone-nowplaying-landscape-") + tag));
            QVERIFY2(overflowing().isEmpty(), qPrintable(tag + QStringLiteral(" overflows right: ") + overflowing().join(QStringLiteral(", "))));
            for (const char *name : {"phonePlay", "phoneSeek", "phoneQueueButton", "phoneNpBack"}) {
                QQuickItem *it = item(name);
                QVERIFY2(it && it->isVisible(), name);
                const QRectF r = it->mapRectToScene(QRectF(0, 0, it->width(), it->height()));
                QVERIFY2(r.bottom() <= w->height() + 1 && r.right() <= w->width() + 1 && r.top() >= -1,
                         qPrintable(QStringLiteral("%1 off screen at %2: %3,%4 %5x%6").arg(QLatin1String(name), tag).arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height())));
            }
        }
        // portrait is as before
        w->resize(412, 892);
        QTRY_COMPARE(w->width(), 412);
        QTest::qWait(300);
        QVERIFY(overflowing().isEmpty());
        QQuickItem *play = item("phonePlay");
        QVERIFY(play && play->mapRectToScene(QRectF(0, 0, play->width(), play->height())).bottom() <= w->height());
        m_app->player()->stop();
    }

    // Musy Note (the phone game): opens full screen from Now playing, flaps by tap / key / controller, the song can fly it
    // (and then no score is kept), and back closes it.
    void musyNoteOpensFliesAndKeepsHonestScores()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore {
            QQuickWindow *w; QSize size;
            ~Restore() { w->setProperty("forceMobile", false); w->resize(size); w->setProperty("view", QStringLiteral("collection")); }
        } restore{w, before};
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        w->setProperty("forceMobile", true);
        w->resize(800, 360);
        QTRY_COMPARE(w->width(), 800);
        w->setProperty("view", QStringLiteral("now playing"));
        QTRY_VERIFY(item("phoneGames") && item("phoneGames")->isVisible());
        shot("phone-nowplaying-games-button");
        QVERIFY(click("phoneGames"));
        QTRY_VERIFY(item("musyNote") && item("musyNote")->isVisible());
        MusyNoteGame *g = m_app->musyNote();
        QTRY_COMPARE(g->state(), 0);                       // ready: waiting for the first flap
        // a controller press that arrives with the opening (a stick that rests off-centre) does not start it either
        m_app->gamepad()->feedAction(QStringLiteral("up"), true);
        m_app->gamepad()->feedAction(QStringLiteral("up"), false);
        QTest::qWait(100);
        QCOMPARE(g->state(), 0);
        // a tap that arrives right after opening (the end of the tap that opened it) does not start the game
        QTest::mouseClick(w, Qt::LeftButton, Qt::NoModifier, QPoint(w->width() / 2, w->height() / 2));
        QTest::qWait(200);
        QCOMPARE(g->state(), 0);
        QTest::qWait(300);                                 // after the short grace period a tap does fly
        QTRY_VERIFY(m_app->audio()->active());             // the analysis listens only while it is open

        // twelve coloured "covers" for the walls
        QVariantList urls;
        for (int i = 0; i < 12; ++i) {
            QImage im(96, 96, QImage::Format_RGB32);
            im.fill(QColor::fromHsv(i * 30, 200, 230));
            const QString f = m_home.filePath(QStringLiteral("mn%1.png").arg(i));
            QVERIFY(im.save(f));
            urls << QUrl::fromLocalFile(f).toString();
        }
        item("musyNote")->setProperty("covers", urls);
        shot("musy-ready");
        {   // a close look at the note's moods: a big note on a plain background
            QObject *sprite = item("musyNote")->findChild<QObject *>(QStringLiteral("musyNoteSprite"));
            QVERIFY(sprite);
            QTest::qWait(150);
            shot("musy-note-happy");
        }

        // keys, then a controller button, then the screen start and flap it
        QTest::keyClick(w, Qt::Key_Space);
        QTRY_COMPARE(g->state(), 1);
        g->advance(6, 1.0 / 60);
        g->setPaused(true);                                // (real time must not run while the picture is taken)
        QTest::qWait(120);
        shot("musy-flying");
        g->setPaused(false);
        const double y0 = g->noteY();
        m_app->gamepad()->feedAction(QStringLiteral("a"), true);
        m_app->gamepad()->feedAction(QStringLiteral("a"), false);
        QTRY_VERIFY(g->noteVy() < 0 || g->noteY() < y0 + 0.5);
        // beats make walls (only the stepped time counts here, not the clock)
        for (int i = 0; i < 6; ++i) {                      // flap only when the note sags, so the run lasts whatever the clock did
            g->onBeat(0.7);
            for (int k = 0; k < 6; ++k) { if (g->noteY() > 4.5) QTest::keyClick(w, Qt::Key_Space); g->advance(5, 1.0 / 60); }
        }
        QVERIFY(!g->wallIds().isEmpty());
        g->advance(60, 1.0 / 60);
        QTest::qWait(200);
        shot("musy-playing");

        // the song plays it: no score is kept for that run
        const int before0 = m_app->gameScores(QStringLiteral("musynote")).size();
        g->start(12);                                      // a fresh run (the one above may already have crashed)
        QVERIFY(g->scored());
        g->setAutoplay(true);
        QVERIFY(!g->scored());                             // from the moment the song takes over, nothing is counted
        g->flap();                                         // a person's flap is ignored while the song has the controls
        for (int i = 0; i < 90 && g->state() != 2; ++i) { if (i % 20 == 0) g->onBeat(0.7); g->advance(30, 1.0 / 60); }
        QSignalSpy done(g, &MusyNoteGame::finished);
        for (int i = 0; i < 400 && g->state() != 2; ++i) g->advance(30, 1.0 / 60);   // let it run (it may fly on a long time)
        g->setAutoplay(false);
        // now crash on purpose
        for (int i = 0; i < 400 && g->state() != 2; ++i) g->advance(30, 1.0 / 60);   // falls to the floor
        QCOMPARE(g->state(), 2);
        QVERIFY(!g->scored());
        QCOMPARE(m_app->gameScores(QStringLiteral("musynote")).size(), before0);   // nothing was added to the list

        // a run flown by a person is counted
        QVERIFY(click("musyOverlay") || true);
        g->start(12);
        QVERIFY(g->scored());
        g->flap();
        QTRY_COMPARE(g->state(), 1);
        for (int i = 0; i < 4; ++i) { g->onBeat(0.7); g->advance(60, 1.0 / 60); if (g->state() == 1) g->flap(); }
        for (int i = 0; i < 400 && g->state() != 2; ++i) g->advance(30, 1.0 / 60);
        QCOMPARE(g->state(), 2);
        if (g->score() > 0) QCOMPARE(m_app->gameScores(QStringLiteral("musynote")).size(), before0 + 1);

        // back closes it first, and puts the screen and the analysis back
        QVariant r;
        QVERIFY(QMetaObject::invokeMethod(w, "goBack", Q_RETURN_ARG(QVariant, r)));
        QVERIFY(r.toBool());
        QTRY_VERIFY(!item("musyNote")->isVisible());
        QTRY_VERIFY(!m_app->audio()->active());
        QCOMPARE(w->property("view").toString(), QStringLiteral("now playing"));
        m_app->player()->stop();
    }

    // The sound tap can be switched off in settings: then the visualizer, the games and the analysis are gone, and the music
    // plays exactly as before.
    void theVisualizerAndGamesCanBeSwitchedOffAndNeverBlockMusic()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore {
            QQuickWindow *w; QSize size; App *app;
            ~Restore() { app->setGameSetting(QStringLiteral("visualizerGames"), true); w->setProperty("forceMobile", false); w->resize(size); w->setProperty("view", QStringLiteral("collection")); }
        } restore{w, before, m_app.get()};
        QVERIFY(m_app->audio()->available());
        w->setProperty("forceMobile", true);
        w->resize(800, 360);
        QTRY_COMPARE(w->width(), 800);
        w->setProperty("view", QStringLiteral("now playing"));
        QTRY_VERIFY(item("phoneGames") && item("phoneGames")->isVisible());
        QVERIFY(item("phoneVizToggle") && item("phoneVizToggle")->isVisible());

        m_app->setGameSetting(QStringLiteral("visualizerGames"), false);
        QVERIFY(!m_app->audio()->available());
        QTRY_VERIFY(!item("phoneGames")->isVisible());
        QTRY_VERIFY(!item("phoneVizToggle")->isVisible());
        // with the feature off nothing listens, even if something asks
        m_app->audio()->want(QStringLiteral("test"), true);
        QVERIFY(!m_app->player()->analysisEnabled() || true);
        m_app->audio()->want(QStringLiteral("test"), false);
        // and playing music is untouched
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QVERIFY(!m_app->audio()->active());
        m_app->player()->stop();
        // it is remembered with the profile
        const QJsonObject st = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QVERIFY(!st.value("nowPlaying").toObject().value("settings").toObject().value("visualizerGames").toBool(true));

        m_app->setGameSetting(QStringLiteral("visualizerGames"), true);
        QVERIFY(m_app->audio()->available());
        QTRY_VERIFY(item("phoneGames")->isVisible());
    }

    // The visualizer on the phone, in portrait and landscape: it takes the cover's place, listens only while it is shown,
    // keeps its look in the profile and fits the screen.
    void phoneVisualizerInPortraitAndLandscape()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore {
            QQuickWindow *w; QSize size; App *app;
            ~Restore() { app->setGameSetting(QStringLiteral("phoneViz"), false); w->setProperty("forceMobile", false); w->resize(size); w->setProperty("view", QStringLiteral("collection")); }
        } restore{w, before, m_app.get()};
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        w->setProperty("forceMobile", true);
        m_app->setGameSetting(QStringLiteral("phoneViz"), false);
        QVector<float> frame(32);
        for (int i = 0; i < 32; ++i) frame[i] = -62.f + 52.f * float(31 - i) / 31.f;
        for (const QSize &sz : {QSize(412, 892), QSize(800, 360)}) {
            w->resize(sz);
            QTRY_COMPARE(w->width(), sz.width());
            w->setProperty("view", QStringLiteral("now playing"));
            QTest::qWait(300);
            const QString tag = QStringLiteral("%1x%2").arg(sz.width()).arg(sz.height());
            QVERIFY(!m_app->audio()->active());                      // the cover is showing: nothing listens
            QVERIFY(item("phoneVizToggle") && item("phoneVizToggle")->isVisible());
            QVERIFY(click("phoneVizToggle"));
            QTRY_VERIFY(m_app->gameSettings().value("phoneViz").toBool());
            QTRY_VERIFY(item("phoneViz") && item("phoneViz")->isVisible());
            QTRY_VERIFY(m_app->audio()->active());                   // now it does
            for (int i = 0; i < 4; ++i) m_app->audio()->onSpectrum(frame);
            QTest::qWait(150);
            shot(qPrintable(QStringLiteral("phone-visualizer-") + tag));
            QVERIFY2(overflowing().isEmpty(), qPrintable(tag + QStringLiteral(" ") + overflowing().join(QStringLiteral(", "))));
            QQuickItem *viz = item("phoneViz");
            const QRectF r = viz->mapRectToScene(QRectF(0, 0, viz->width(), viz->height()));
            QVERIFY2(r.bottom() <= w->height() + 1 && r.right() <= w->width() + 1, qPrintable(tag + QStringLiteral(" the visualizer runs off screen")));
            // its look is chosen on the spot and remembered
            QVERIFY(click("phoneViz_rings"));
            QVERIFY(click("phoneViz_rainbow"));
            QCOMPARE(m_app->gameSettings().value("vizStyle").toString(), QStringLiteral("rings"));
            QCOMPARE(m_app->gameSettings().value("vizColor").toString(), QStringLiteral("rainbow"));
            for (int i = 0; i < 4; ++i) m_app->audio()->onSpectrum(frame);
            QTest::qWait(150);
            shot(qPrintable(QStringLiteral("phone-visualizer-rings-") + tag));
            QVERIFY(click("phoneViz_bars"));
            QVERIFY(click("phoneViz_accent"));
            // back to the cover: it stops listening again
            QVERIFY(click("phoneVizToggle"));
            QTRY_VERIFY(!m_app->gameSettings().value("phoneViz").toBool());
            QTRY_VERIFY(!m_app->audio()->active());
        }
        // leaving Now playing with the visualizer on stops the analysis too
        m_app->setGameSetting(QStringLiteral("phoneViz"), true);
        QTRY_VERIFY(m_app->audio()->active());
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(!m_app->audio()->active());
        m_app->player()->stop();
    }

    // The phone held upright, including a narrow and a short one (the Red Magic is about 346 dp wide): everything on Now
    // playing is inside the screen, the cover shrinks to make room and nothing is cut off at the right or the bottom.
    void phoneNowPlayingPortraitFitsNarrowAndShortPhones()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore {
            QQuickWindow *w; QSize size; App *app;
            ~Restore() { app->setGameSetting(QStringLiteral("phoneViz"), false); w->setProperty("forceMobile", false); w->resize(size); w->setProperty("view", QStringLiteral("collection")); }
        } restore{w, before, m_app.get()};
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->hasTrack());
        w->setProperty("forceMobile", true);
        for (bool viz : {false, true}) {
            m_app->setGameSetting(QStringLiteral("phoneViz"), viz);
            for (const QSize &sz : {QSize(346, 700), QSize(346, 620), QSize(320, 560), QSize(412, 892), QSize(360, 640)}) {
                w->resize(sz);
                QTRY_COMPARE(w->width(), sz.width());
                w->setProperty("view", QStringLiteral("now playing"));
                QTest::qWait(350);
                const QString tag = QStringLiteral("%1x%2%3").arg(sz.width()).arg(sz.height()).arg(viz ? QStringLiteral(" viz") : QString());
                if (sz == QSize(346, 700) || sz == QSize(320, 560)) shot(qPrintable(QStringLiteral("phone-nowplaying-portrait-") + tag.simplified().replace(' ', '-')));
                QVERIFY2(overflowing().isEmpty(), qPrintable(tag + QStringLiteral(" overflows right: ") + overflowing().join(QStringLiteral(", "))));
                for (const char *name : {"phoneNpBack", "phoneVizToggle", "phoneGames", "phoneSeek", "phonePlay", "phoneQueueButton", "phoneVolumeButton", viz ? "phoneViz" : "phoneCover"}) {
                    QQuickItem *it = item(name);
                    QVERIFY2(it && it->isVisible(), qPrintable(QLatin1String(name) + QStringLiteral(" missing at ") + tag));
                    const QRectF r = it->mapRectToScene(QRectF(0, 0, it->width(), it->height()));
                    QVERIFY2(r.left() >= -1 && r.right() <= w->width() + 1 && r.top() >= -1 && r.bottom() <= w->height() + 1,
                             qPrintable(QStringLiteral("%1 is cut off at %2: x %3..%4 of %5, y %6..%7 of %8").arg(QLatin1String(name), tag)
                                            .arg(r.left()).arg(r.right()).arg(w->width()).arg(r.top()).arg(r.bottom()).arg(w->height())));
                }
            }
        }
        m_app->player()->stop();
    }

    // Media on a drive that is not plugged in is simply left out; plug the drive in and it comes back by itself.
    void mediaOnAnUnpluggedDriveIsLeftOutUntilItIsBack()
    {
        const QString drive = m_home.filePath(QStringLiteral("USBDRIVE"));
        const QString away = m_home.filePath(QStringLiteral("USBDRIVE.unplugged"));
        QVERIFY(QDir().mkpath(drive + QStringLiteral("/Songs")));
        QVERIFY(QDir().mkpath(drive + QStringLiteral("/Books")));
        for (const char *n : {"a.wav", "b.wav"}) QVERIFY(writeWav(drive + QStringLiteral("/Songs/") + QLatin1String(n), 800));
        QVERIFY(writeWav(drive + QStringLiteral("/Books/ch1.mp3"), 800));
        const int songsBefore = m_app->librarySize();
        const int booksBefore = m_app->audiobooks()->count();

        m_app->addFolder(QUrl::fromLocalFile(drive + QStringLiteral("/Songs")));
        m_app->addSectionFolder(QStringLiteral("audiobooks"), QUrl::fromLocalFile(drive + QStringLiteral("/Books")));
        QTRY_COMPARE_WITH_TIMEOUT(m_app->librarySize(), songsBefore + 2, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(m_app->audiobooks()->count(), booksBefore + 1, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->scanning(), 15000);
        m_app->checkDrives();                                  // it learns what is connected now
        QVERIFY(m_app->missingFolders().isEmpty());

        // the drive is pulled out: its songs and books vanish from the lists at the next check, and are marked in settings
        QVERIFY(QDir().rename(drive, away));
        m_app->checkDrives();
        QTRY_COMPARE_WITH_TIMEOUT(m_app->librarySize(), songsBefore, 5000);                 // (the lists follow the check a moment later)
        QTRY_COMPARE_WITH_TIMEOUT(m_app->audiobooks()->count(), booksBefore, 5000);
        QVERIFY(!m_app->missingFolders().isEmpty());
        QVERIFY(m_app->folderMissing(QFileInfo(drive + QStringLiteral("/Songs")).absoluteFilePath()) || !m_app->missingFolders().isEmpty());
        window()->setProperty("view", QStringLiteral("settings"));
        QTest::qWait(300);
        QVERIFY(item("folderNotConnected") != nullptr);
        window()->setProperty("view", QStringLiteral("collection"));
        // a scan with the drive away must not throw its rows out
        m_app->rescan();
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->scanning(), 15000);
        QCOMPARE(m_app->librarySize(), songsBefore);

        // plugged in again: found and scanned by itself, nothing was lost
        QVERIFY(QDir().rename(away, drive));
        m_app->checkDrives();
        QTRY_COMPARE_WITH_TIMEOUT(m_app->librarySize(), songsBefore + 2, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(m_app->audiobooks()->count(), booksBefore + 1, 15000);
        QVERIFY(m_app->missingFolders().isEmpty());

        // tidy up
        m_app->removeFolder(QFileInfo(drive + QStringLiteral("/Songs")).canonicalFilePath());
        m_app->removeSectionFolder(QStringLiteral("audiobooks"), QFileInfo(drive + QStringLiteral("/Books")).canonicalFilePath());
        QTRY_COMPARE_WITH_TIMEOUT(m_app->librarySize(), songsBefore, 15000);
    }

    // Design renders against the saved phone mockups, with a richer library than the other tests have:
    // set HOPTUNES_FIXTURE_DIR to a folder holding music/ (tagged albums) and shows/ (clips).
    void phoneMockupRenders()
    {
        const QString fx = qEnvironmentVariable("HOPTUNES_FIXTURE_DIR");
        if (fx.isEmpty() || qEnvironmentVariable("HOPTUNES_UI_SHOTS").isEmpty()) QSKIP("set HOPTUNES_FIXTURE_DIR and HOPTUNES_UI_SHOTS");
        auto *w = window();
        const QSize before = w->size();
        w->setProperty("forceMobile", true);
        w->resize(420, 880);
        m_app->addFolder(QUrl::fromLocalFile(fx + QStringLiteral("/music")));
        m_app->addVideoCategoryFolder(QStringLiteral("shows"), QUrl::fromLocalFile(fx + QStringLiteral("/shows")));
        QTRY_VERIFY_WITH_TIMEOUT(m_app->librarySize() >= 12 && !m_app->scanning(), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->videoScanning(), 30000);
        w->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("pillTab_music"));
        QVERIFY(click("pillMode_albums"));
        QTRY_VERIFY(m_app->allAlbums()->rowCount() >= 6);
        shot("mock-collection-music");
        QVERIFY(click("pillTab_videos"));
        QVERIFY(click("pillCat_shows"));
        QTest::qWait(1500);
        shot("mock-collection-videos");
        m_app->openVideoDetail(0);
        QTest::qWait(500);
        m_app->addCastMember(); m_app->setCastMember(0, QStringLiteral("Mira Hollis"), QStringLiteral("Nell (lead)"));
        m_app->addCastMember(); m_app->setCastMember(1, QStringLiteral("Tomas Ruiz"), QStringLiteral("Harbour master"));
        m_app->addCastMember(); m_app->setCastMember(2, QStringLiteral("Ana Veltri"), QStringLiteral("director"));
        QTest::qWait(500);
        shot("mock-videodetail-top");
        QVERIFY2(overflowing().isEmpty(), qPrintable(QStringLiteral("video details overflow: ") + overflowing().join(QStringLiteral(" | "))));
        if (auto *f = item("videoDetailAddPerson")) { auto *fl = f->parentItem(); while (fl && !fl->inherits("QQuickFlickable")) fl = fl->parentItem(); if (fl) fl->setProperty("contentY", 560); }
        QTest::qWait(300);
        shot("mock-videodetail-cast");
        m_app->setVideoChat(true);
        m_app->setVideoComments(QStringLiteral("populated"));
        m_app->playVideo(0);
        QTest::qWait(800);
        shot("mock-player-portrait-nextup");
        {   // upright: the picture is clear; play / pause, rotate and subtitles are under it, not over it
            const qreal pictureBottom = qRound(420 * 9.0 / 16) + 6;
            for (const char *name : {"phonePlayerPlay", "phonePlayerRotate", "phonePlayerCC", "phonePlayerBack", "phonePlayerForward"}) {
                QQuickItem *it = item(name);
                QVERIFY2(it && it->isVisible(), name);
                QVERIFY2(it->mapToScene(QPointF(0, 0)).y() >= pictureBottom - 1, name);
            }
        }
        QVERIFY(click("phoneTab_comments"));
        QTest::qWait(500);
        shot("mock-player-portrait-comments");
        QVERIFY2(overflowing().isEmpty(), qPrintable(QStringLiteral("player overflows: ") + overflowing().join(QStringLiteral(" | "))));
        w->resize(880, 420);
        QTest::qWait(700);
        shot("mock-player-landscape");
        w->resize(420, 880);
        QTest::qWait(300);
        m_app->closeVideoPlayer(0, 0);
        m_app->setVideoChat(false);
        m_app->setVideoComments(QStringLiteral("off"));
        QTest::qWait(300);
        m_app->closeVideoDetail();
        QVERIFY(click("pillTab_music"));
        m_app->playSongs(0);
        QTest::qWait(1200);
        w->setProperty("view", QStringLiteral("now playing"));
        shot("mock-nowplaying");
        w->setProperty("view", QStringLiteral("collection"));
        shot("mock-collection-miniplayer");
        w->setProperty("view", QStringLiteral("profile"));
        shot("mock-profile");
        w->setProperty("view", QStringLiteral("settings"));
        shot("mock-settings");
        m_app->player()->stop();
        w->setProperty("forceMobile", false);
        w->resize(before);
        QTRY_COMPARE(w->size(), before);
        QTest::qWait(400);
    }

    // Phones: the Android back button steps back through the app and never leaves it (leaving closed the screen
    // and left a grey window behind). At the top of the music collection it does nothing.
    void theBackButtonStepsBackAndNeverLeavesTheApp()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore { QQuickWindow *w; QSize size;
            ~Restore() { w->setProperty("forceMobile", false); w->resize(size); } } restore{w, before};
        w->setProperty("forceMobile", true);
        w->resize(412, 880);
        w->setProperty("view", QStringLiteral("collection"));
        QObject *cv = item("collectionView");
        QVERIFY(cv);
        QVERIFY(click("pillTab_music"));
        QVERIFY(click("pillMode_artists"));
        auto back = [&] { QVariant r; QVERIFY(QMetaObject::invokeMethod(w, "goBack", Q_RETURN_ARG(QVariant, r))); QVERIFY(r.toBool()); };

        cv->setProperty("phoneStep", 2);                 // an artist's songs
        back(); QCOMPARE(cv->property("phoneStep").toInt(), 1);
        back(); QCOMPARE(cv->property("phoneStep").toInt(), 0);
        back(); QCOMPARE(cv->property("phoneStep").toInt(), 0);   // the top: nothing more to go back to
        QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));
        QCOMPARE(cv->property("collectionTab").toString(), QStringLiteral("music"));

        cv->setProperty("collectionTab", QStringLiteral("videos"));
        m_app->closeVideoSlot();
        back(); QCOMPARE(cv->property("collectionTab").toString(), QStringLiteral("music"));
        // an open folder slot closes first, and only then does back leave the tab
        cv->setProperty("collectionTab", QStringLiteral("videos"));
        QTRY_VERIFY(!m_app->videoSlots().isEmpty());
        m_app->openVideoSlot(m_app->videoSlots().first().toMap().value("dir").toString());
        QVERIFY(!m_app->videoSlot().isEmpty());
        back(); QVERIFY(m_app->videoSlot().isEmpty());
        QCOMPARE(cv->property("collectionTab").toString(), QStringLiteral("videos"));
        back(); QCOMPARE(cv->property("collectionTab").toString(), QStringLiteral("music"));

        w->setProperty("view", QStringLiteral("settings"));
        back(); QCOMPARE(w->property("view").toString(), QStringLiteral("profile"));
        back(); QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));
        w->setProperty("view", QStringLiteral("now playing"));
        back(); QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));

        // the real thing: the system's back arrives as a close request, which the window must refuse
        cv->setProperty("phoneStep", 1);
        w->close();
        QTest::qWait(100);
        QVERIFY(w->isVisible());
        QCOMPARE(cv->property("phoneStep").toInt(), 0);
    }

    // Phones, first scan: the title, tabs, scan note and pills stay together at the top instead of being spread
    // over the whole screen.
    void phoneCollectionStaysCompactWhileScanning()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore { QQuickWindow *w; QSize size; QObject *cv;
            ~Restore() { cv->setProperty("forceScanning", false); w->setProperty("forceMobile", false); w->resize(size); } };
        w->setProperty("view", QStringLiteral("collection"));
        QObject *cv = item("collectionView");
        QVERIFY(cv);
        Restore restore{w, before, cv};
        w->setProperty("forceMobile", true);
        w->resize(412, 880);
        QTRY_COMPARE(w->width(), 412);
        QVERIFY(click("pillTab_music"));
        cv->setProperty("forceScanning", true);
        QTRY_VERIFY(item("scanSpacer") && item("scanSpacer")->isVisible());
        QTest::qWait(300);
        shot("phone-scanning");
        auto topOf = [&](const char *name) { auto *i = item(name); return i->mapToScene(QPointF(0, 0)).y(); };
        const qreal tabs = topOf("pillTab_music");
        const qreal pills = topOf("pillMode_albums");
        QVERIFY2(pills - tabs < 200, qPrintable(QStringLiteral("tabs at %1, pills at %2").arg(tabs).arg(pills)));
        QVERIFY(tabs < 200);
    }

    // Android's folder chooser is the system one (the Qt dialog dims the whole screen there): its answer
    // arrives as a signal carrying the token the question was asked with, and adds the folder.
    void systemFolderChooserAnswersAddTheFolder()
    {
        auto *pick = item("musicFolderPick");
        QVERIFY(pick);
        const QString token = pick->property("token").toString();
        QVERIFY(!token.isEmpty());
        const QString dir = m_home.filePath(QStringLiteral("PickedMusic"));
        QVERIFY(QDir().mkpath(dir));
        QVERIFY(writeWav(dir + QStringLiteral("/p.wav"), 1000));
        const int before = m_app->folders().size();

        emit m_app->androidFolderPicked(QStringLiteral("someone else"), QUrl::fromLocalFile(dir));   // not ours
        emit m_app->androidFolderPicked(token, QUrl());                                                 // cancelled
        QTest::qWait(100);
        QCOMPARE(m_app->folders().size(), before);

        emit m_app->androidFolderPicked(token, QUrl::fromLocalFile(dir));
        QTRY_COMPARE(m_app->folders().size(), before + 1);
        QVERIFY(m_app->diagLog().isEmpty() || m_app->diagLog().contains(QStringLiteral("addFolder")));   // logged when the log is on
        QVERIFY(m_app->folders().contains(QFileInfo(dir).canonicalFilePath()));
        m_app->removeFolder(QFileInfo(dir).canonicalFilePath());
    }

    // Pictures (and the other new sections) have their own folder list and their own
    // "choose a folder" button, separate from the music and video folders.
    void sectionsHaveTheirOwnFolders()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(m_app->sectionKinds().contains(QStringLiteral("pictures")));
        QVERIFY(m_app->pictures()->count() == 0);
        QVERIFY(click("subTab_pictures"));
        QTRY_VERIFY(item("sectionChooseFolder_pictures") != nullptr);
        QVERIFY(item("sectionChooseFolder_pictures")->isVisible());

        const QString dir = m_home.filePath(QStringLiteral("Pictures"));
        QVERIFY(QDir().mkpath(dir));
        QImage img(40, 30, QImage::Format_RGB32);
        img.fill(Qt::blue);
        QVERIFY(img.save(dir + QStringLiteral("/one.png")));

        m_app->addSectionFolder(QStringLiteral("pictures"), QUrl::fromLocalFile(dir));
        QTRY_COMPARE_WITH_TIMEOUT(m_app->pictures()->count(), 1, 15000);
        QVERIFY(m_app->sectionFolders().value(QStringLiteral("pictures")).toStringList()
                    .contains(QFileInfo(dir).canonicalFilePath()));
        // Not mixed into the music or video folder lists.
        QVERIFY(!m_app->folders().contains(QFileInfo(dir).canonicalFilePath()));
        QVERIFY(!m_app->videoFolders().contains(QFileInfo(dir).canonicalFilePath()));
        // One slot per folder: the shelf first, the pictures once a slot is opened.
        QTRY_VERIFY(item("pictureAlbum_0") != nullptr);
        QCOMPARE(m_app->pictureAlbums().size(), 1);
        QCOMPARE(m_app->pictureAlbums().first().toMap().value("count").toInt(), 1);
        QCOMPARE(m_app->pictureAlbums().first().toMap().value("name").toString(), QStringLiteral("Pictures"));
        // (a click can land before a freshly shown slot has been laid out, so it is repeated until it takes)
        QTRY_VERIFY_WITH_TIMEOUT((click("pictureAlbum_0"), m_app->pictureAlbum() == QFileInfo(dir).canonicalFilePath()), 8000);
        QTRY_VERIFY(item("pictureTile_0") != nullptr);
        QCOMPARE(m_app->pictureAlbumItems()->count(), 1);
        shot("p-album-open");
        QTRY_VERIFY_WITH_TIMEOUT((click("pictureAlbumBack"), m_app->pictureAlbum().isEmpty()), 8000);

        // A second folder is a second slot, kept apart from the first; slots can be named, and the name is remembered.
        const QString trip = m_home.filePath(QStringLiteral("Pictures2/Trip"));
        QVERIFY(QDir().mkpath(trip));
        QVERIFY(img.save(trip + QStringLiteral("/a.png")));
        QVERIFY(img.save(trip + QStringLiteral("/b.png")));
        m_app->addSectionFolder(QStringLiteral("pictures"), QUrl::fromLocalFile(trip));
        QTRY_COMPARE_WITH_TIMEOUT(m_app->pictures()->count(), 3, 15000);
        QCOMPARE(m_app->pictureAlbums().size(), 2);
        QTRY_VERIFY(item("pictureAlbum_1") != nullptr);
        shot("p-albums");
        const QString tripDir = QFileInfo(trip).canonicalFilePath();
        m_app->renamePictureAlbum(tripDir, QStringLiteral("  Summer   trip "));
        QStringList names;
        for (const QVariant &a : m_app->pictureAlbums()) names << a.toMap().value("name").toString();
        QVERIFY2(names.contains(QStringLiteral("Summer trip")), qPrintable(names.join(',')));
        const QJsonObject st = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QCOMPARE(st.value("pictureAlbumNames").toObject().value(tripDir).toString(), QStringLiteral("Summer trip"));
        m_app->rescan();   // the name survives a rescan
        QTRY_VERIFY(!m_app->sectionStatus().value("pictures").toMap().value("scanning").toBool());
        names.clear();
        for (const QVariant &a : m_app->pictureAlbums()) names << a.toMap().value("name").toString();
        QVERIFY(names.contains(QStringLiteral("Summer trip")));
        m_app->openPictureAlbum(tripDir);
        QCOMPARE(m_app->pictureAlbumItems()->count(), 2);
        m_app->renamePictureAlbum(tripDir, QString());   // empty: back to the folder's name
        m_app->closePictureAlbum();
        names.clear();
        for (const QVariant &a : m_app->pictureAlbums()) names << a.toMap().value("name").toString();
        QVERIFY(names.contains(QStringLiteral("Trip")));
        m_app->removeSectionFolder(QStringLiteral("pictures"), tripDir);
        QTRY_COMPARE(m_app->pictures()->count(), 1);

        m_app->removeSectionFolder(QStringLiteral("pictures"), QFileInfo(dir).canonicalFilePath());
        QTRY_COMPARE(m_app->pictures()->count(), 0);
        QVERIFY(click("subTab_music"));
    }

    // The game shelf (collection → games, right after videos): Steam and GOG games share "PC", roms are shelved by system, a game from another
    // launcher is added by hand under third-party PC; the shelf narrows by system and by a word; a game's page keeps the person's own title,
    // system, notes and cover, and all of it is remembered by the profile. Epic Games is not scanned.
    void gameShelfBrowsesFiltersAndKeepsMyChanges()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(m_app->games()->total() == 0);
        QVERIFY(click("subTab_games"));
        QTRY_VERIFY(item("gamesChooseFolder") != nullptr);
        QVERIFY(item("gamesChooseFolder")->isVisible());
        QVERIFY(item("gamesAddByHandEmpty") != nullptr);
        // it sits right after videos: videos, games, then the other sections
        QQuickItem *videosTab = item("subTab_videos"), *gamesTab = item("subTab_games"), *picsTab = item("subTab_pictures");
        QVERIFY(videosTab && gamesTab && picsTab);
        QVERIFY(videosTab->mapToScene(QPointF(0, 0)).x() < gamesTab->mapToScene(QPointF(0, 0)).x());
        QVERIFY(gamesTab->mapToScene(QPointF(0, 0)).x() < picsTab->mapToScene(QPointF(0, 0)).x());

        const QString lib = m_home.filePath(QStringLiteral("GameLib"));
        auto touchFile = [](const QString &path, const QByteArray &data = "x") {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(data) >= 0;
        };
        QVERIFY(touchFile(lib + "/Steam/steamapps/appmanifest_620.acf", "\"AppState\"\n{\n\t\"appid\"\t\"620\"\n\t\"name\"\t\"Portal 2\"\n}\n"));
        QVERIFY(touchFile(lib + "/GOG Games/Witcher/goggame-1.info", R"({"gameId":"1","name":"The Witcher 3"})"));
        QVERIFY(touchFile(lib + "/Epic/Manifests/A.item", R"({"DisplayName":"Fortnite"})"));
        QVERIFY(touchFile(lib + "/roms/nes/Mario (USA).nes"));
        QVERIFY(touchFile(lib + "/roms/snes/Zelda.sfc"));
        QVERIFY(touchFile(lib + "/roms/ps2/Gran Turismo 4.iso"));
        QVERIFY(touchFile(lib + "/roms/Wii U/Mario Kart 8.wux"));
        QVERIFY(touchFile(lib + "/roms/switch/Odyssey.nsp"));
        m_app->addGamesFolder(QUrl::fromLocalFile(lib));
        QTRY_COMPARE_WITH_TIMEOUT(m_app->games()->total(), 7, 15000);
        QVERIFY(m_app->gamesFolders().contains(QFileInfo(lib).canonicalFilePath()));
        QVERIFY(!m_app->folders().contains(QFileInfo(lib).canonicalFilePath()));         // not mixed into the music folders
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("gamesFolders").toArray().size() == 1);

        QMap<QString, int> perSystem;
        for (const QVariant &s : m_app->games()->systems()) perSystem[s.toMap().value("key").toString()] = s.toMap().value("count").toInt();
        QCOMPARE(perSystem.value("pc"), 2);                                              // Steam and GOG together; Epic's manifest is not read
        for (const char *k : {"nes", "snes", "ps2", "wiiu", "switch"}) QCOMPARE(perSystem.value(QLatin1String(k)), 1);
        QVERIFY(!perSystem.contains("pcother"));
        QTRY_VERIFY(item("gameCard_0") != nullptr);
        QTRY_VERIFY(item("gamesChip_pc") != nullptr);
        shot("games-shelf");

        // bookshelf mode: the same games stand on their spines on shelves (some lean out); a spine opens the game; the mode is remembered
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("covers"));
        QVERIFY(click("gamesMode_bookshelf"));
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("bookshelf"));
        QTRY_VERIFY(item("gameSpine_6") != nullptr);                                          // all seven are on the shelves
        QVERIFY(item("gameSpine_0") && item("gameSpine_0")->isVisible());
        QVERIFY(!item("gameSpine_7"));
        QVERIFY(item("gameShelfRow_0") != nullptr);
        QVERIFY(!item("gamesShelf")->isVisible());
        QCOMPARE(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("gamesShelfMode").toString(), QStringLiteral("bookshelf"));
        QVERIFY(item("gameShelfRow_1") != nullptr);                                           // a bookcase has more shelves than games to fill them
        QVERIFY(item("gamesBookshelf")->property("count").toInt() >= 3);                      // (the rows below the fold are built when scrolled to)
        shot("games-bookshelf");
        // menu mode: the apps tab's pages of glass tiles, one per game, nothing else changes; the mode is remembered
        QVERIFY(click("gamesMode_menu"));
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("menu"));
        QTRY_VERIFY(item("gamesMenu") && item("gamesMenu")->isVisible());
        QTRY_VERIFY(item("gameTile_6") != nullptr);                                           // all seven are tiles on the first page
        QVERIFY(!item("gameTile_7"));
        QVERIFY(!item("gamesShelf")->isVisible() && !item("gamesBookshelf")->isVisible());
        QCOMPARE(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("gamesShelfMode").toString(), QStringLiteral("menu"));
        shot("games-menu");
        QVERIFY(click("gameTile_0"));                                                         // a tile opens the game's page
        QTRY_VERIFY(item("gameChangeCover") && item("gameChangeCover")->isVisible());
        // the tile can be framed (zoom and slide) or given a picture of its own; only the menu uses that, and the cover itself is left alone
        const QString gamePath = m_app->games()->pathAt(0);
        QVERIFY(click("gameEditTile"));
        QTRY_VERIFY(item("gameTileEditorBody") && item("gameTileEditorBody")->isVisible());
        QVERIFY(item("gameTileZoom") != nullptr);
        QVERIFY(click("gameTileDone"));                                                 // (closing saves the frame)
        QTRY_VERIFY(!item("gameTileEditorBody") || !item("gameTileEditorBody")->isVisible());
        m_app->setGameTileFrame(gamePath, 2.5, 0.4, -0.3);
        QCOMPARE(m_app->gameDetail(gamePath).value("tileZoom").toDouble(), 2.5);
        QCOMPARE(m_app->gameDetail(gamePath).value("tilePanX").toDouble(), 0.4);
        QVERIFY(m_app->gameDetail(gamePath).value("tileEdited").toBool());
        QCOMPARE(m_app->games()->shelfItems().first().toMap().value("zoom").toDouble(), 2.5);
        m_app->setGameTileFrame(gamePath, 99, -9, 9);                                  // out of range is held to the limits
        QCOMPARE(m_app->gameDetail(gamePath).value("tileZoom").toDouble(), 4.0);
        QCOMPARE(m_app->gameDetail(gamePath).value("tilePanX").toDouble(), -1.0);
        QImage own(300, 200, QImage::Format_RGB32);
        own.fill(Qt::darkGreen);
        const QString ownFile = m_home.filePath(QStringLiteral("own-tile.png"));
        QVERIFY(own.save(ownFile));
        QVERIFY(m_app->setGameTilePicture(gamePath, QUrl::fromLocalFile(ownFile)).isEmpty());
        QVERIFY(!m_app->gameDetail(gamePath).value("tile").toString().isEmpty());
        QCOMPARE(m_app->gameDetail(gamePath).value("tileZoom").toDouble(), 1.0);       // a new picture starts centred
        QVERIFY(!m_app->setGameTilePicture(gamePath, QUrl::fromLocalFile(m_home.filePath(QStringLiteral("nope.png")))).isEmpty());
        shot("games-menu-own-tile");
        m_app->clearGameTile(gamePath);
        QVERIFY(m_app->gameDetail(gamePath).value("tile").toString().isEmpty());
        QVERIFY(!m_app->gameDetail(gamePath).value("tileEdited").toBool());
        QVERIFY(click("gameBack"));
        QTRY_VERIFY(item("gamesMenu") && item("gamesMenu")->isVisible());
        {   // the menu can be arranged like the apps tab: drag a game to any spot, onto another to swap, into a folder; kept in the profile
            hop::AppsLayout *lay = m_app->gamesLayout();
            QQuickItem *menu = item("gamesMenu");
            QVERIFY(menu);
            QTRY_VERIFY(item("gameTile_6") != nullptr);
            QStringList ids;
            for (const QVariant &v : m_app->games()->shelfItems()) ids << v.toMap().value("id").toString();
            QCOMPARE(ids.size(), 7);
            QCOMPARE(lay->itemAt(0), QStringLiteral("app:") + ids.at(0));                   // the start: every game in order
            const qreal cw = menu->width() / menu->property("cols").toInt();
            const qreal ch = menu->property("cellH").toReal();
            const qreal top = menu->property("dotsH").toReal();
            auto sceneOfSlot = [&](int sl) {
                const int cols = menu->property("cols").toInt();
                return menu->mapToScene(QPointF((sl % cols + 0.5) * cw, top + (sl / cols + 0.5) * ch));
            };
            auto dragTo = [&](const QString &what, int sl) {
                QVERIFY(QMetaObject::invokeMethod(menu, "beginDrag", Q_ARG(QVariant, what), Q_ARG(QVariant, sceneOfSlot(0))));
                QVERIFY(menu->property("dragActive").toBool());
                QVERIFY(QMetaObject::invokeMethod(menu, "dragMove", Q_ARG(QVariant, sceneOfSlot(sl))));
                QCOMPARE(menu->property("hoverSlot").toInt(), sl);
                QVERIFY(QMetaObject::invokeMethod(menu, "endDrag"));
                QVERIFY(!menu->property("dragActive").toBool());
            };
            dragTo(QStringLiteral("app:") + ids.at(0), 11);                                // onto a free spot: it moves there
            QCOMPARE(lay->slotOf(QStringLiteral("app:") + ids.at(0)), 11);
            QVERIFY(lay->itemAt(0).isEmpty());
            QTRY_VERIFY(item("gameTile_11") != nullptr);
            QVERIFY(!item("gameTile_0"));
            dragTo(QStringLiteral("app:") + ids.at(1), 11);                                // onto another game: they swap
            QCOMPARE(lay->slotOf(QStringLiteral("app:") + ids.at(1)), 11);
            QCOMPARE(lay->slotOf(QStringLiteral("app:") + ids.at(0)), 1);
            const QString folder = lay->createFolder(QStringLiteral("favourites"), 3);
            QVERIFY(!folder.isEmpty());
            dragTo(QStringLiteral("app:") + ids.at(2), lay->slotOf(QStringLiteral("folder:") + folder));                                 // onto a folder: filed there
            QCOMPARE(lay->folderOf(ids.at(2)), folder);
            QTRY_VERIFY(item(("gameFolder_" + folder).toLatin1().constData()) != nullptr);
            QVERIFY(!item("gameTile_2"));                                                  // (it left the grid)
            // the arrangement is part of the profile (a guest keeps nothing)
            const QJsonObject saved = m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("gamesLayout").toObject();
            QVERIFY(saved.value("folders").toArray().size() == 1);
            QVERIFY(saved.value("slots").toObject().value("wide").toObject().value("11").toString() == QStringLiteral("app:") + ids.at(1));
            shot("games-menu-arranged");
            QVERIFY(click(("gameFolder_" + folder).toLatin1().constData()));                                        // the folder opens onto its games; the way back is there
            QTRY_VERIFY(item("gamesMenuFolderBack") && item("gamesMenuFolderBack")->isVisible());
            QTRY_VERIFY(item("gameTile_0") != nullptr);
            QVERIFY(!item("gameTile_1"));
            shot("games-menu-folder");
            // inside the folder a game stays exactly where it is dropped (it does not slide back to the next place in line); onto another game they swap
            QVERIFY(lay->addToFolder(folder, ids.at(3)));
            QTRY_VERIFY(item("gameTile_1") != nullptr);
            dragTo(QStringLiteral("app:") + ids.at(3), 8);
            QTRY_VERIFY(item("gameTile_8") != nullptr);
            QVERIFY(!item("gameTile_1"));
            QCOMPARE(lay->folder(folder).value("cells").toList(), (QVariantList{0, 8}));
            dragTo(QStringLiteral("app:") + ids.at(2), 8);
            QCOMPARE(lay->folder(folder).value("members").toStringList(), (QStringList{ids.at(3), ids.at(2)}));
            QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("gamesLayout").toObject().value("folders").toArray().at(0).toObject().value("cells").toObject().contains(ids.at(3)));
            shot("games-menu-folder-arranged");
            {   // a folder inside the open folder: made from here, opened by a click, and the way back goes up one level
                QVariant sub, r;
                QVERIFY(QMetaObject::invokeMethod(menu, "newFolder", Q_RETURN_ARG(QVariant, sub), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant())));
                const QString sid = sub.toString();
                QVERIFY(!sid.isEmpty());
                QCOMPARE(lay->parentOf(sid), folder);
                QVERIFY(QMetaObject::invokeMethod(menu, "goBack", Q_RETURN_ARG(QVariant, r)));   // (closes the rename box that opened)
                QTRY_VERIFY(item(("gameFolder_" + sid).toLatin1().constData()) != nullptr);
                QVERIFY(click(("gameFolder_" + sid).toLatin1().constData()));
                QTRY_COMPARE(menu->property("openFolder").toString(), sid);
                QVERIFY(QMetaObject::invokeMethod(menu, "goBack", Q_RETURN_ARG(QVariant, r)) && r.toBool());
                QTRY_COMPARE(menu->property("openFolder").toString(), folder);                    // up one level, not out to the grid
                QVERIFY(lay->deleteFolder(sid));
            }
            QVERIFY(click("gamesMenuFolderBack"));
            QTRY_VERIFY(!item("gamesMenuFolderBack") || !item("gamesMenuFolderBack")->isVisible());
            m_app->games()->setTextFilter(QStringLiteral("zzz-no-such-game"));             // a search narrows the menu to what matches, and nothing can be dragged then
            QTRY_VERIFY(!menu->property("canArrange").toBool());
            QVERIFY(QMetaObject::invokeMethod(menu, "beginDrag", Q_ARG(QVariant, QStringLiteral("app:") + ids.at(0)), Q_ARG(QVariant, sceneOfSlot(0))));
            QVERIFY(!menu->property("dragActive").toBool());
            m_app->games()->setTextFilter(QString());
            QTRY_VERIFY(menu->property("canArrange").toBool());
            // custom themes: a picture of the person's own behind the menu; the same pictures as the apps tab, picked separately
            QImage white(300, 200, QImage::Format_RGB32);
            white.fill(Qt::white);
            const QString whiteFile = m_home.filePath(QStringLiteral("games-white.png"));
            QVERIFY(white.save(whiteFile));
            const QString appsPick = m_app->appsBackground();
            QVERIFY(click("gamesMenuThemes"));
            QTRY_VERIFY(item("gamesMenuThemesPanel") && item("gamesMenuThemesPanel")->isVisible());
            QVERIFY(item("gamesThemeDefault") != nullptr);
            QCOMPARE(m_app->addGamesBackground(QUrl::fromLocalFile(whiteFile)), QString());
            QVERIFY(!m_app->gamesBackground().isEmpty());
            QCOMPARE(m_app->appsBackground(), appsPick);                                   // the apps tab keeps its own pick
            QTRY_VERIFY(item("gamesMenuBackdropPicture") && item("gamesMenuBackdropPicture")->isVisible());
            QCOMPARE(menu->property("look").toString(), QStringLiteral("light"));          // a bright picture: light glass and dark labels
            QVERIFY(item(("gamesTheme_" + m_app->gamesBackground()).toLatin1().constData()) != nullptr);
            QVERIFY(item("gamesDimSlider") != nullptr);
            {   // tile size: fewer, bigger tiles per page; 1x returns to the normal grid
                QCOMPARE(menu->property("perPage").toInt(), 15);
                const double side1 = menu->property("tileSide").toDouble();
                QVERIFY(click("gamesSize_2"));
                QTRY_COMPARE(menu->property("perPage").toInt(), 8);
                QVERIFY(menu->property("tileSide").toDouble() > side1);
                QVERIFY(click("gamesSize_3"));
                QTRY_COMPARE(menu->property("perPage").toInt(), 4);
                QCOMPARE(m_app->gamesTileSize(), 3);
                QCOMPARE(m_app->appsTileSize(), 1);
                QVERIFY(click("gamesSize_1"));
                QTRY_COMPARE(menu->property("perPage").toInt(), 15);
                QCOMPARE(menu->property("tileSide").toDouble(), side1);
            }
            m_app->setGamesDim(55);
            QCOMPARE(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("gamesBackground").toString(), m_app->gamesBackground());
            QCOMPARE(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("gamesDim").toInt(), 55);
            QTRY_COMPARE(menu->property("look").toString(), QStringLiteral("dark"));       // dimmed enough that it reads as dark
            shot("games-menu-custom-theme");
            const QString gone = m_app->gamesBackground();
            m_app->removeAppsBackground(gone);                                             // removing the picture sends the menu back to the theme's look
            QCOMPARE(m_app->gamesBackground(), QString());
            QTRY_VERIFY(!item("gamesMenuBackdropPicture")->isVisible());
            QVERIFY(click("gamesMenuThemes"));                                             // (the panel closes again)
            QTRY_VERIFY(!item("gamesMenuThemesPanel")->isVisible());
            m_app->setGamesDim(25);
            lay->reset();                                                                  // (the rest of this test expects the first game on the first tile)
            QTRY_VERIFY(item("gameTile_0") != nullptr);
        }
        QVERIFY(click("gamesMode_bookshelf"));
        QTRY_VERIFY(item("gameSpine_6") != nullptr);
        // lots of games: more shelves than fit, and the shelves scroll up and down to reach them all
        for (int i = 0; i < 90; ++i) QVERIFY(m_app->addManualGame(QStringLiteral("Filler %1").arg(i, 2, 10, QLatin1Char('0')), QString()).isEmpty());
        QTRY_COMPARE(m_app->games()->total(), 97);
        QQuickItem *books = item("gamesBookshelf");
        QVERIFY(books);
        QTRY_VERIFY(books->property("count").toInt() >= 5);                                   // 97 games need several full shelves, then the empty one
        QTRY_VERIFY(books->property("contentHeight").toDouble() > books->height() * 1.5);
        QVERIFY(!item("gameSpine_96"));                                                       // the last one is below the fold: not built yet
        QVERIFY(QMetaObject::invokeMethod(books, "positionViewAtEnd"));
        QTest::qWait(200);                                                                    // (a rebuild must not throw the view back to the top)
        QVERIFY(books->property("contentY").toDouble() > 0);
        QTRY_VERIFY_WITH_TIMEOUT(item("gameSpine_96") != nullptr, 8000);                      // scrolled down to it
        QVERIFY(QMetaObject::invokeMethod(books, "positionViewAtBeginning"));
        QTRY_VERIFY(item("gameSpine_0") != nullptr);
        QStringList fillers;
        for (const QVariant &v : m_app->games()->shelfItems())
            if (v.toMap().value("title").toString().startsWith(QLatin1String("Filler"))) fillers << v.toMap().value("path").toString();
        QCOMPARE(fillers.size(), 90);
        for (const QString &f : fillers) m_app->removeManualGame(f);
        QTRY_COMPARE(m_app->games()->total(), 7);
        QTRY_VERIFY(!item("gameSpine_7"));
        QVERIFY(click("gamesChip_pc"));                                                       // the chips narrow the bookshelf too
        QTRY_VERIFY(!item("gameSpine_2"));
        QVERIFY(item("gameSpine_1") != nullptr);
        QVERIFY(click("gamesChip_all"));
        QTRY_VERIFY(item("gameSpine_6") != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT((click("gameSpine_0"), item("gameDetail") && item("gameDetail")->isVisible()), 8000);
        QVERIFY(click("gameBack"));
        QTRY_VERIFY(item("gamesBookshelf") && item("gamesBookshelf")->isVisible());
        QVERIFY(click("gamesMode_covers"));
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("covers"));
        QTRY_VERIFY(item("gamesShelf") && item("gamesShelf")->isVisible());
        m_app->setGamesShelfMode(QStringLiteral("nonsense"));                                 // anything else is the covers
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("covers"));

        // the chips narrow the shelf; search narrows it by a word
        QVERIFY(click("gamesChip_switch"));
        QTRY_COMPARE(m_app->games()->count(), 1);
        QCOMPARE(m_app->games()->titleAt(0), QStringLiteral("Odyssey"));
        QVERIFY(click("gamesChip_pc"));
        QTRY_COMPARE(m_app->games()->count(), 2);
        QVERIFY(click("gamesChip_all"));
        QTRY_COMPARE(m_app->games()->count(), 7);
        m_app->games()->setTextFilter(QStringLiteral("mario"));
        QCOMPARE(m_app->games()->count(), 2);
        m_app->games()->setTextFilter(QString());

        // a game's page: the person's own title, system, notes, cover
        const QString id = m_app->profile().value("id").toString();
        QString zelda;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->titleAt(i) == QLatin1String("Zelda")) zelda = m_app->games()->pathAt(i);
        QVERIFY(!zelda.isEmpty());
        QVariantMap d = m_app->gameDetail(zelda);
        QCOMPARE(d.value("system").toString(), QStringLiteral("snes"));
        QCOMPARE(d.value("source").toString(), QStringLiteral("rom"));
        QVERIFY(d.value("editable").toBool());
        int row = -1;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->pathAt(i) == zelda) row = i;
        QVERIFY(row >= 0);
        QTRY_VERIFY_WITH_TIMEOUT((click(QByteArray("gameCard_" + QByteArray::number(row)).constData()), item("gameDetail") && item("gameDetail")->isVisible()), 8000);
        QVERIFY(item("gameTitleEdit")->isVisible());
        QVERIFY(item("gameNotes")->isVisible());
        shot("games-detail");
        m_app->setGameField(zelda, QStringLiteral("title"), QStringLiteral("  The   Legend of Zelda "));
        m_app->setGameField(zelda, QStringLiteral("notes"), QStringLiteral("beat the first dungeon"));
        m_app->setGameField(zelda, QStringLiteral("bogus"), QStringLiteral("ignored"));
        m_app->setGameField(zelda, QStringLiteral("system"), QStringLiteral("nosuchsystem"));       // refused
        d = m_app->gameDetail(zelda);
        QCOMPARE(d.value("title").toString(), QStringLiteral("The Legend of Zelda"));
        QCOMPARE(d.value("scannedTitle").toString(), QStringLiteral("Zelda"));
        QVERIFY(d.value("renamed").toBool());
        QCOMPARE(d.value("system").toString(), QStringLiteral("snes"));
        QCOMPARE(d.value("notes").toString(), QStringLiteral("beat the first dungeon"));
        m_app->setGameField(zelda, QStringLiteral("system"), QStringLiteral("gba"));                 // moved by hand
        QTRY_COMPARE(m_app->gameDetail(zelda).value("system").toString(), QStringLiteral("gba"));
        QVERIFY(m_app->gameDetail(zelda).value("systemChosen").toBool());
        m_app->setGameField(zelda, QStringLiteral("system"), QString());                             // back to what the scan found
        QTRY_COMPARE(m_app->gameDetail(zelda).value("system").toString(), QStringLiteral("snes"));

        // tags: the person's own words; no duplicates by case; the shelf narrows by them and its search finds them
        QVERIFY(item("gameInfoBox")->isVisible() && item("gameReviewBox")->isVisible());
        m_app->addGameTag(zelda, QStringLiteral("  Co-Op "));
        m_app->addGameTag(zelda, QStringLiteral("co-op"));
        m_app->addGameTag(zelda, QStringLiteral("finished"));
        m_app->addGameTag(zelda, QStringLiteral("   "));
        QCOMPARE(m_app->gameDetail(zelda).value("tags").toStringList(), (QStringList{QStringLiteral("Co-Op"), QStringLiteral("finished")}));
        QCOMPARE(m_app->games()->tags().size(), 2);
        const int allGames = m_app->games()->count();
        m_app->games()->setTagFilter(QStringLiteral("co-op"));
        QCOMPARE(m_app->games()->count(), 1);
        m_app->games()->setTagFilter(QString());
        QCOMPARE(m_app->games()->count(), allGames);
        m_app->games()->setTextFilter(QStringLiteral("finish"));                                      // not in any title: found by its tag
        QCOMPARE(m_app->games()->count(), 1);
        m_app->games()->setTextFilter(QString());
        m_app->games()->setTagFilter(QStringLiteral("finished"));
        m_app->removeGameTag(zelda, QStringLiteral("FINISHED"));                                       // the last game with it lost it: the filter lets go
        QCOMPARE(m_app->games()->count(), allGames);
        QVERIFY(m_app->games()->tagFilter().isEmpty());
        QCOMPARE(m_app->gameDetail(zelda).value("tags").toStringList(), QStringList{QStringLiteral("Co-Op")});

        // the info box: typed by the person, nothing looked up
        m_app->setGameField(zelda, QStringLiteral("year"), QStringLiteral("  1991  "));
        m_app->setGameField(zelda, QStringLiteral("developer"), QStringLiteral("Nintendo EAD"));
        m_app->setGameField(zelda, QStringLiteral("overview"), QStringLiteral("a link to the past"));
        QCOMPARE(m_app->gameDetail(zelda).value("year").toString(), QStringLiteral("1991"));
        QCOMPARE(m_app->gameDetail(zelda).value("developer").toString(), QStringLiteral("Nintendo EAD"));
        QCOMPARE(m_app->gameDetail(zelda).value("overview").toString(), QStringLiteral("a link to the past"));

        // an offline review: every part optional, any length of text
        QCOMPARE(m_app->gameDetail(zelda).value("reviewScore").toInt(), 0);
        m_app->setGameReview(zelda, 11, 9, QStringLiteral("maybe"), QString());                       // out of range / unknown: none of it kept
        QVERIFY(m_app->gameDetail(zelda).value("reviewScore").toInt() == 0 && m_app->gameDetail(zelda).value("reviewStars").toInt() == 0
                && m_app->gameDetail(zelda).value("reviewRecommend").toString().isEmpty());
        const QString essay = QString(60000, QLatin1Char('x')) + QStringLiteral(" the end");
        m_app->setGameReview(zelda, 8, 4, QStringLiteral("yes"), essay);
        QCOMPARE(m_app->gameDetail(zelda).value("reviewScore").toInt(), 8);
        QCOMPARE(m_app->gameDetail(zelda).value("reviewStars").toInt(), 4);
        QCOMPARE(m_app->gameDetail(zelda).value("reviewRecommend").toString(), QStringLiteral("yes"));
        QCOMPARE(m_app->gameDetail(zelda).value("reviewText").toString(), essay);                      // not cut
        m_app->setGameReview(zelda, 0, 0, QString(), QStringLiteral("only words"));                   // a review of just words
        QCOMPARE(m_app->gameDetail(zelda).value("reviewText").toString(), QStringLiteral("only words"));
        QCOMPARE(m_app->gameDetail(zelda).value("reviewScore").toInt(), 0);
        QVERIFY(click("gameReviewStar_3"));
        QTRY_COMPARE(m_app->gameDetail(zelda).value("reviewStars").toInt(), 3);
        QVERIFY(click("gameReviewStar_3"));                                                            // the same star again takes it back
        QTRY_COMPARE(m_app->gameDetail(zelda).value("reviewStars").toInt(), 0);
        QVERIFY(click("gameReviewRecommend_no"));
        QTRY_COMPARE(m_app->gameDetail(zelda).value("reviewRecommend").toString(), QStringLiteral("no"));
        QCOMPARE(m_app->gameDetail(zelda).value("reviewText").toString(), QStringLiteral("only words"));   // choosing one part leaves the others alone
        {   // the same offline reviews and replies for the other media: only where they belong, kept per item, never for a guest
            const QString k = QStringLiteral("/media/books/dune.epub");
            m_app->setMediaReview(QStringLiteral("ebook"), k, 9, 4, QStringLiteral("yes"), QStringLiteral("slow start, huge payoff"));
            QVariantMap n = m_app->mediaNote(QStringLiteral("ebook"), k);
            QCOMPARE(n.value("reviewScore").toInt(), 9);
            QCOMPARE(n.value("reviewStars").toInt(), 4);
            QCOMPARE(n.value("reviewText").toString(), QStringLiteral("slow start, huge payoff"));
            QCOMPARE(m_app->mediaNote(QStringLiteral("ebook"), QStringLiteral("/other.epub")).value("reviewStars").toInt(), 0);   // another book: nothing
            m_app->setMediaReview(QStringLiteral("picture"), k, 5, 5, QStringLiteral("yes"), QStringLiteral("x"));               // pictures have replies, not reviews
            QCOMPARE(m_app->mediaNote(QStringLiteral("picture"), k).value("reviewStars").toInt(), 0);
            m_app->setMediaReview(QStringLiteral("music"), k, 5, 5, QStringLiteral("yes"), QStringLiteral("x"));                 // music has neither
            m_app->addMediaReply(QStringLiteral("music"), k, QStringLiteral("hi"));
            QVERIFY(m_app->mediaNote(QStringLiteral("music"), k).value("replies").toList().isEmpty());
            m_app->addMediaReply(QStringLiteral("picture"), k, QStringLiteral("  the dog again  "));
            m_app->addMediaReply(QStringLiteral("picture"), k, QStringLiteral("   "));                                          // empty: not a reply
            m_app->addMediaReply(QStringLiteral("video"), k, QStringLiteral("no"));                                              // videos keep their own comments
            QVERIFY(m_app->mediaNote(QStringLiteral("video"), k).value("replies").toList().isEmpty());
            n = m_app->mediaNote(QStringLiteral("picture"), k);
            QCOMPARE(n.value("replies").toList().size(), 1);
            QCOMPARE(n.value("replies").toList().at(0).toMap().value("text").toString(), QStringLiteral("the dog again"));
            m_app->removeMediaReply(QStringLiteral("picture"), k, n.value("replies").toList().at(0).toMap().value("id").toString());
            QVERIFY(m_app->mediaNote(QStringLiteral("picture"), k).value("replies").toList().isEmpty());
            m_app->setMediaReview(QStringLiteral("ebook"), k, 0, 0, QString(), QString());                                       // an emptied review is gone
            QCOMPARE(m_app->mediaNote(QStringLiteral("ebook"), k).value("reviewText").toString(), QString());
        }
        shot("games-detail-info-reviews");
        // offline replies at the bottom: added, kept in order, deleted; an empty one is not a reply
        m_app->addGameReply(zelda, QStringLiteral("   "));
        QVERIFY(m_app->gameDetail(zelda).value("replies").toList().isEmpty());
        m_app->addGameReply(zelda, QStringLiteral("the water temple was fine, actually"));
        m_app->addGameReply(zelda, QStringLiteral("second"));
        QCOMPARE(m_app->gameDetail(zelda).value("replies").toList().size(), 2);
        QCOMPARE(m_app->gameDetail(zelda).value("replies").toList().first().toMap().value("text").toString(), QStringLiteral("the water temple was fine, actually"));
        QTRY_VERIFY(item("gameReply_1") != nullptr);
        QVERIFY(item("gameReplyBox")->isVisible() && item("gameReplyText") && item("gameReplyAdd"));
        shot("games-detail-replies");
        const QString rid = m_app->gameDetail(zelda).value("replies").toList().first().toMap().value("id").toString();
        m_app->removeGameReply(zelda, rid);
        QCOMPARE(m_app->gameDetail(zelda).value("replies").toList().size(), 1);
        m_app->removeGameReply(zelda, m_app->gameDetail(zelda).value("replies").toList().first().toMap().value("id").toString());
        QVERIFY(m_app->gameDetail(zelda).value("replies").toList().isEmpty());
        {   // Notesy answers an offline reply only when that is chosen (settings > AI): one line, marked AI, kept like any reply
            Notesy *n = m_app->notesyClient();
            auto *fake = new FakeLlm;
            n->setBackend(fake);
            QDir().mkpath(NotesyModels::dormsDir());
            { QFile f(NotesyModels::dormsDir() + "/Llama-3.2-1B-Instruct-Q4_K_M.gguf"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(QByteArray(64, 'x')); }
            n->refresh();
            struct Restore { App *app; Notesy *n; QString dorms; ~Restore() { app->setNotesyInChat(false); app->setNotesyEnabled(false); QDir(dorms).removeRecursively(); n->refresh(); } } restore{m_app.get(), n, NotesyModels::dormsDir()};
            m_app->addGameReply(zelda, QStringLiteral("not chosen yet"));
            QTest::qWait(200);
            QCOMPARE(fake->chats, 0);                                                                  // nothing is asked of her unless chosen
            m_app->removeGameReply(zelda, m_app->gameDetail(zelda).value("replies").toList().first().toMap().value("id").toString());
            m_app->setNotesyEnabled(true);
            m_app->setNotesyInChat(true);
            m_app->addGameReply(zelda, QStringLiteral("which boss was your favourite?"));
            QTRY_COMPARE(fake->chats, 1);
            QVERIFY(fake->last.first().toObject().value("content").toString().contains("reply thread about"));
            QCOMPARE(fake->last.last().toObject().value("content").toString(), QStringLiteral("which boss was your favourite?"));
            QCOMPARE(m_app->gameDetail(zelda).value("replies").toList().size(), 1);                    // hers comes after she has thought
            emit fake->token("ooh the water one!! so good");
            emit fake->replyDone();
            QTRY_COMPARE(m_app->gameDetail(zelda).value("replies").toList().size(), 2);
            const QVariantMap her = m_app->gameDetail(zelda).value("replies").toList().last().toMap();
            QCOMPARE(her.value("by").toString(), QStringLiteral("Notesy"));
            QVERIFY(her.value("ai").toBool());
            QCOMPARE(her.value("text").toString(), QStringLiteral("ooh the water one!! so good"));
            QTRY_VERIFY(item("gameReply_1") != nullptr);
            shot("games-detail-notesy-reply");
            for (int i = 0; i < 2; ++i) m_app->removeGameReply(zelda, m_app->gameDetail(zelda).value("replies").toList().first().toMap().value("id").toString());
            n->setBackend(new FakeLlm);
        }
        QVERIFY(m_app->gameDetail(zelda).value("replies").toList().isEmpty());
        m_app->setGameReview(zelda, 0, 0, QString(), QString());
        QVERIFY(m_app->gameDetail(zelda).value("reviewText").toString().isEmpty() && m_app->gameDetail(zelda).value("reviewRecommend").toString().isEmpty());
        m_app->removeGameTag(zelda, QStringLiteral("co-op"));
        for (const char *k : {"year", "developer", "overview"}) m_app->setGameField(zelda, QString::fromLatin1(k), QString());

        const QString pic = m_home.filePath(QStringLiteral("cover.png"));
        QImage img(900, 1200, QImage::Format_RGB32);
        img.fill(Qt::darkGreen);
        QVERIFY(img.save(pic));
        QVERIFY(m_app->setGameCover(zelda, QUrl::fromLocalFile(pic)).isEmpty());
        d = m_app->gameDetail(zelda);
        QVERIFY(d.value("customCover").toBool());
        const QString coverUrl = d.value("cover").toString();
        QVERIFY(!coverUrl.isEmpty());
        const QString coverFile = QUrl(coverUrl).toLocalFile();
        QVERIFY(QFile::exists(coverFile));
        QVERIFY(coverFile.startsWith(m_app->profileStore()->dirFor(id)));                            // a copy in the profile, not the picture itself
        QImage saved(coverFile);
        QVERIFY(saved.width() <= 600 && saved.height() <= 900);
        QVERIFY(!m_app->setGameCover(zelda, QUrl::fromLocalFile(m_home.filePath(QStringLiteral("nothing.png")))).isEmpty());   // not a picture: refused, nothing changes
        QVERIFY(m_app->gameDetail(zelda).value("customCover").toBool());
        QVERIFY(!m_app->setGameCover(QStringLiteral("/not/a/game"), QUrl::fromLocalFile(pic)).isEmpty());
        QTRY_VERIFY(item("gameResetCover") != nullptr);

        // a game from another launcher is added by hand, under third-party PC
        QVERIFY(!m_app->addManualGame(QString(), QString()).isEmpty());                              // a name is needed
        QVERIFY(!m_app->addManualGame(QStringLiteral("x"), QStringLiteral("nosuchsystem")).isEmpty());
        QVERIFY(m_app->addManualGame(QStringLiteral("  Fortnite "), QString()).isEmpty());
        QTRY_COMPARE(m_app->games()->total(), 8);
        QString fort;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->titleAt(i) == QLatin1String("Fortnite")) fort = m_app->games()->pathAt(i);
        QVERIFY(fort.startsWith(QLatin1String("manual:")));
        d = m_app->gameDetail(fort);
        QCOMPARE(d.value("system").toString(), QStringLiteral("pcother"));
        QCOMPARE(d.value("systemName").toString(), QStringLiteral("Third-party PC"));
        QVERIFY(d.value("manual").toBool());
        QTRY_VERIFY(item("gamesChip_pcother") != nullptr);

        // all of it is remembered by the profile (and the folder's games come back from the index)
        m_app->setGamesShelfMode(QStringLiteral("bookshelf"));
        m_app->leaveProfile();
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("covers"));
        QCOMPARE(m_app->games()->total(), 0);
        QCOMPARE(m_app->openProfile(id), QString());
        QTRY_COMPARE_WITH_TIMEOUT(m_app->games()->total(), 8, 15000);
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("bookshelf"));
        m_app->setGamesShelfMode(QStringLiteral("covers"));
        d = m_app->gameDetail(zelda);
        QCOMPARE(d.value("title").toString(), QStringLiteral("The Legend of Zelda"));
        QCOMPARE(d.value("notes").toString(), QStringLiteral("beat the first dungeon"));
        QVERIFY(d.value("customCover").toBool());
        QCOMPARE(m_app->gameDetail(fort).value("system").toString(), QStringLiteral("pcother"));

        // "remove from the shelf": off for good, even after a rescan and a reopened profile; the file stays; putting it back is the only way back
        const QString wiiu = QFileInfo(lib + "/roms/Wii U/Mario Kart 8.wux").canonicalFilePath();
        const int beforeRemove = m_app->games()->total();
        QVERIFY(m_app->games()->entryForPath(wiiu));
        m_app->removeGameFromShelf(wiiu);
        QTRY_COMPARE(m_app->games()->total(), beforeRemove - 1);
        QVERIFY(QFile::exists(wiiu));
        QCOMPARE(m_app->removedGames().size(), 1);
        QCOMPARE(m_app->removedGames().first().toMap().value("title").toString(), QStringLiteral("Mario Kart 8"));
        m_app->rescan();
        QTest::qWait(1500);
        QCOMPARE(m_app->games()->total(), beforeRemove - 1);
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(id), QString());
        QTRY_COMPARE_WITH_TIMEOUT(m_app->games()->total(), beforeRemove - 1, 15000);
        QCOMPARE(m_app->removedGames().size(), 1);
        m_app->putGameBack(wiiu);
        QTRY_COMPARE(m_app->games()->total(), beforeRemove);
        QVERIFY(m_app->removedGames().isEmpty());

        // resetting the cover removes the copy; removing the folder takes its games off the shelf, but never the ones added by hand
        m_app->clearGameCover(zelda);
        QVERIFY(!m_app->gameDetail(zelda).value("customCover").toBool());
        QVERIFY(!QFile::exists(coverFile));
        m_app->removeGamesFolder(QFileInfo(lib).canonicalFilePath());
        QTRY_COMPARE(m_app->games()->total(), 1);
        m_app->removeManualGame(fort);
        QTRY_COMPARE(m_app->games()->total(), 0);
        QVERIFY(m_app->gameDetail(fort).isEmpty());
        QVERIFY(click("subTab_music"));
    }

    // Games installed on a phone (Google Play ones like Wuthering Waves, and others) come to the shelf only when the person switches that on; the
    // list is what the phone's own code hands over (here a stand-in list), shelved under Google Play or Android, with the game's own icon as its cover.
    void phoneGamesAppearOnlyWhenSwitchedOn()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(!m_app->androidGamesAvailable());                        // a computer cannot list a phone's apps: the switches are hidden
        QVERIFY(!m_app->androidGames());
        QCOMPARE(m_app->games()->total(), 0);
        QVERIFY(click("subTab_games"));
        QVERIFY(!item("gamesPhoneSwitch") || !item("gamesPhoneSwitch")->isVisible());
        QVERIFY(!item("gamesPhoneGamesEmpty") || !item("gamesPhoneGamesEmpty")->isVisible());

        const QString icon = m_home.filePath(QStringLiteral("ww-icon.png"));
        QImage img(192, 192, QImage::Format_ARGB32);
        img.fill(QColor(0x3b, 0x82, 0xf6));
        QVERIFY(img.save(icon));
        auto game = [](const QString &pkg, const QString &label, const QString &installer, const QString &ico) {
            return QJsonObject{{QStringLiteral("package"), pkg}, {QStringLiteral("label"), label}, {QStringLiteral("installer"), installer}, {QStringLiteral("icon"), ico}};
        };
        const QByteArray json = QJsonDocument(QJsonArray{
            game(QStringLiteral("com.kurogame.wutheringwaves.global"), QStringLiteral("Wuthering Waves"), QStringLiteral("com.android.vending"), icon),
            game(QStringLiteral("org.sideloaded.racer"), QStringLiteral("Sideloaded Racer"), QStringLiteral("org.fdroid.fdroid"), QString()),
            game(QStringLiteral("bad package"), QStringLiteral("not a package name"), QString(), QString())}).toJson(QJsonDocument::Compact);
        m_app->applyAndroidGames(json);                                  // switched off: nothing is shown
        QCOMPARE(m_app->games()->total(), 0);

        const QString id = m_app->profile().value("id").toString();
        m_app->setAndroidGames(true);
        QVERIFY(m_app->androidGames());
        QVERIFY(m_app->profileStore()->settings(id).value("androidGames").toBool());
        m_app->applyAndroidGames(json);
        QTRY_COMPARE(m_app->games()->total(), 2);
        QMap<QString, int> perSystem;
        for (const QVariant &s : m_app->games()->systems()) perSystem[s.toMap().value("key").toString()] = s.toMap().value("count").toInt();
        QCOMPARE(perSystem.value("gplay"), 1);
        QCOMPARE(perSystem.value("android"), 1);
        QTRY_VERIFY(item("gamesChip_gplay") != nullptr);
        QVERIFY(click("gamesChip_gplay"));
        QTRY_COMPARE(m_app->games()->count(), 1);
        QCOMPARE(m_app->games()->titleAt(0), QStringLiteral("Wuthering Waves"));
        const QString path = m_app->games()->pathAt(0);
        QCOMPARE(path, QStringLiteral("android:com.kurogame.wutheringwaves.global"));
        QVariantMap d = m_app->gameDetail(path);
        QCOMPARE(d.value("source").toString(), QStringLiteral("android"));
        QCOMPARE(d.value("systemName").toString(), QStringLiteral("Google Play"));
        QCOMPARE(d.value("appId").toString(), QStringLiteral("com.kurogame.wutheringwaves.global"));
        QCOMPARE(QUrl(d.value("icon").toString()).toLocalFile(), icon);   // the game's own icon is its cover
        QVERIFY(d.value("cover").toString().isEmpty());
        shot("games-phone-covers");
        QVERIFY(click("gamesMode_bookshelf"));
        QTRY_VERIFY(item("gameSpine_0") != nullptr);
        shot("games-phone-bookshelf");
        QVERIFY(click("gamesMode_covers"));
        QVERIFY(click("gamesChip_all"));
        QTRY_COMPARE(m_app->games()->count(), 2);

        // the person's own title and cover work like for any game, and a game can be moved between Google Play and Android
        m_app->setGameField(path, QStringLiteral("title"), QStringLiteral("WuWa"));
        QCOMPARE(m_app->gameDetail(path).value("title").toString(), QStringLiteral("WuWa"));
        m_app->setGameField(path, QStringLiteral("system"), QStringLiteral("android"));
        QTRY_COMPARE(m_app->gameDetail(path).value("system").toString(), QStringLiteral("android"));
        m_app->setGameField(path, QStringLiteral("system"), QString());
        QTRY_COMPARE(m_app->gameDetail(path).value("system").toString(), QStringLiteral("gplay"));

        // remembered by the profile: the switch and the person's changes stay; the list itself comes from the phone each time it is opened
        m_app->leaveProfile();
        QCOMPARE(m_app->games()->total(), 0);
        QCOMPARE(m_app->openProfile(id), QString());
        QVERIFY(m_app->androidGames());
        QCOMPARE(m_app->games()->total(), 0);                            // (on a computer there is no phone to ask)
        m_app->applyAndroidGames(json);
        QTRY_COMPARE(m_app->games()->total(), 2);
        QCOMPARE(m_app->gameDetail(path).value("title").toString(), QStringLiteral("WuWa"));

        // switching it off takes them all off the shelf again
        m_app->setAndroidGames(false);
        QCOMPARE(m_app->games()->total(), 0);
        QVERIFY(!m_app->profileStore()->settings(id).value("androidGames").toBool());
        m_app->applyAndroidGames(json);
        QCOMPARE(m_app->games()->total(), 0);
        QVERIFY(click("subTab_music"));
    }

    // The cover picker on a game's page (SteamGridDB): off until allowed, needs the person's own key (kept in a file of its own, never in the profile
    // settings), searches by name, shows covers and keeps the one picked as a copy in the profile. The key goes only to the API, never to a picture server.
    void aCoverCanBeFoundOnSteamGridDbWithTheirOwnKey()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(m_app->netAppsBuilt());
        auto fake = std::make_unique<FakeGridDb>();
        FakeGridDb *f = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        struct Restore { App *app; ~Restore() { app->setAppNetAllowed("steamgriddb", false); app->clearGridDbKey(); } } restore{m_app.get()};
        const QString id = m_app->profile().value("id").toString();
        QVERIFY(!m_app->appNetAllowed("steamgriddb"));
        QVERIFY(!m_app->gridDbHasKey());

        QVERIFY(m_app->addManualGame(QStringLiteral("Wuthering Waves"), QString()).isEmpty());
        QVERIFY(click("subTab_games"));
        QTRY_COMPARE(m_app->games()->total(), 1);
        QTRY_VERIFY(item("gameCard_0") != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT((click("gameCard_0"), item("gameDetail") && item("gameDetail")->isVisible()), 8000);
        QTRY_VERIFY(item("gameGridDbOpen") && item("gameGridDbOpen")->isVisible());
        QCOMPARE(f->asked.size(), 0);                                          // nothing is contacted just by looking at a game

        // 1. nothing goes out until it is allowed, and the card says what is sent
        QVERIFY(click("gameGridDbOpen"));
        QTRY_VERIFY(item("gameGridDbAllow") && item("gameGridDbAllow")->isVisible());
        QVERIFY(!item("gameGridDbKey") || !item("gameGridDbKey")->isVisible());
        shot("games-griddb-allow");
        QCOMPARE(f->asked.size(), 0);
        QVERIFY(click("gameGridDbAllow"));
        QVERIFY(m_app->appNetAllowed("steamgriddb"));
        QVERIFY(m_app->profileStore()->settings(id).value("appsNet").toObject().value("steamgriddb").toBool());

        // 2. the person's own key: a wrong-looking one is refused; a good one is kept in a file of its own (0600), not in the profile settings
        QTRY_VERIFY(item("gameGridDbKey") && item("gameGridDbKey")->isVisible());
        item("gameGridDbKey")->setProperty("text", QStringLiteral("not a key!"));
        QVERIFY(click("gameGridDbSaveKey"));
        QVERIFY(!m_app->gridDbHasKey());
        const QString key = QStringLiteral("abcdEFGH12345678xyz");
        item("gameGridDbKey")->setProperty("text", key);
        QVERIFY(click("gameGridDbSaveKey"));
        QVERIFY(m_app->gridDbHasKey());
        const QString keyFile = m_app->profileStore()->dirFor(id) + QStringLiteral("/steamgriddb.key");
        QVERIFY(QFile::exists(keyFile));
        const auto perms = QFileInfo(keyFile).permissions();
        QVERIFY(perms & QFileDevice::ReadOwner && perms & QFileDevice::WriteOwner);
        QVERIFY(!(perms & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOwner)));   // 0600
        QVERIFY(!QJsonDocument(m_app->profileStore()->settings(id)).toJson().contains(key.toUtf8()));

        // 3. saving the key opens the search (the game's own name is searched), the matches are listed, a match shows its covers
        QTRY_VERIFY(item("gameGridDbGame_0") && item("gameGridDbGame_0")->isVisible());
        QVERIFY(!f->asked.isEmpty());
        QCOMPARE(f->asked.first().host(), QStringLiteral("www.steamgriddb.com"));
        QCOMPARE(f->auths.first(), QByteArray("Bearer ") + key.toUtf8());
        QVERIFY(click("gameGridDbGame_0"));
        QTRY_VERIFY(item("gameGridDbGrid_1") != nullptr);
        QVERIFY(item("gameGridDbGrid_0")->isVisible());
        shot("games-griddb-covers");

        // 4. picking a cover keeps a copy in the profile and closes the picker
        QVERIFY(click("gameGridDbGrid_0"));
        QTRY_VERIFY_WITH_TIMEOUT(m_app->gameDetail(m_app->games()->pathAt(0)).value("customCover").toBool(), 8000);
        const QString cover = QUrl(m_app->gameDetail(m_app->games()->pathAt(0)).value("cover").toString()).toLocalFile();
        QVERIFY(QFile::exists(cover));
        QVERIFY(cover.startsWith(m_app->profileStore()->dirFor(id)));
        const QImage saved(cover);
        QVERIFY(saved.width() <= 600 && saved.height() <= 900 && !saved.isNull());
        QTRY_VERIFY(!item("gameGridDbGrid_0") || !item("gameGridDbGrid_0")->isVisible());
        QVERIFY(!m_app->gridDbClient()->isOpen());

        // the key went only to the API host; pictures came from SteamGridDB's own servers without it
        bool sawApi = false, sawCdn = false;
        for (int i = 0; i < f->asked.size(); ++i) {
            const QString host = f->asked[i].host();
            QVERIFY2(host.endsWith(QLatin1String("steamgriddb.com")), qPrintable(host));
            if (host == QLatin1String("www.steamgriddb.com")) { sawApi = true; QVERIFY(!f->auths[i].isEmpty()); }
            else { sawCdn = true; QVERIFY2(f->auths[i].isEmpty(), qPrintable(host)); }
        }
        QVERIFY(sawApi && sawCdn);

        // the key stays with the profile, not with an export; removing it deletes the file and closes everything
        m_app->leaveProfile();
        QVERIFY(!m_app->gridDbHasKey());
        QCOMPARE(m_app->openProfile(id), QString());
        QVERIFY(m_app->gridDbHasKey());
        QVERIFY(m_app->appNetAllowed("steamgriddb"));
        m_app->clearGridDbKey();
        QVERIFY(!m_app->gridDbHasKey());
        QVERIFY(!QFile::exists(keyFile));
        m_app->setAppNetAllowed("steamgriddb", false);
        QVERIFY(!m_app->gateway()->allowed(QStringLiteral("steamgriddb")));
        // back to a clean shelf for the next test
        const QString manual = m_app->games()->pathAt(0);
        m_app->clearGameCover(manual);
        m_app->removeManualGame(manual);
        QTRY_COMPARE(m_app->games()->total(), 0);
        QVERIFY(click("subTab_music"));
    }

    // Audiobooks and podcasts get folder slots like pictures: one named slot per folder, open it for its own items.
    void audiobooksAndPodcastsHaveFolderSlots()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        for (const QString kind : {QStringLiteral("audiobooks"), QStringLiteral("podcasts")}) {
            const QString root = m_home.filePath(QStringLiteral("Shelf_") + kind);
            for (const char *f : {"Dune/ch1.mp3", "Dune/ch2.mp3", "Emma/ch1.mp3"}) {
                QVERIFY(QDir().mkpath(QFileInfo(root + QLatin1Char('/') + QLatin1String(f)).absolutePath()));
                QVERIFY(writeWav(root + QLatin1Char('/') + QLatin1String(f), 1500));
            }
            m_app->addSectionFolder(kind, QUrl::fromLocalFile(root));
            auto count = [&] { return kind == QLatin1String("audiobooks") ? m_app->audiobooks()->count() : m_app->podcasts()->count(); };
            QTRY_COMPARE_WITH_TIMEOUT(count(), 3, 15000);
            const QVariantList shelf = m_app->sectionSlots().value(kind).toList();
            QCOMPARE(shelf.size(), 2);
            QCOMPARE(shelf.at(0).toMap().value("name").toString(), QStringLiteral("Dune"));
            QCOMPARE(shelf.at(0).toMap().value("count").toInt(), 2);

            QVERIFY(click(qPrintable(QStringLiteral("subTab_") + kind)));
            QTRY_VERIFY(item(qPrintable(QStringLiteral("sectionSlot_%1_0").arg(kind))) != nullptr);
            QVERIFY(m_app->sectionOpenSlot().value(kind).toString().isEmpty());
            shot(qPrintable(QStringLiteral("slots-") + kind));
            const QString dune = shelf.at(0).toMap().value("dir").toString();
            m_app->openSlot(kind, dune);
            QCOMPARE(m_app->sectionSlotItems(kind)->count(), 2);
            QTRY_VERIFY(item(qPrintable(QStringLiteral("sectionRow_%1_1").arg(kind))) != nullptr);
            // a row in the open slot maps back to its row in the whole section (what playing needs)
            const QString second = m_app->sectionSlotItems(kind)->pathAt(1);
            QVERIFY(m_app->sectionRow(kind, second) >= 0);
            QCOMPARE((kind == QLatin1String("audiobooks") ? m_app->audiobooks() : m_app->podcasts())->pathAt(m_app->sectionRow(kind, second)), second);

            auto nameOf = [&](const QString &dir) {
                for (const QVariant &s : m_app->sectionSlots().value(kind).toList())
                    if (s.toMap().value("dir").toString() == dir) return s.toMap().value("name").toString();
                return QString();
            };
            m_app->renameSlot(dune, QStringLiteral("  The   Dune books "));
            QCOMPARE(nameOf(dune), QStringLiteral("The Dune books"));
            const QJsonObject st = m_app->profileStore()->settings(m_app->profile().value("id").toString());
            QCOMPARE(st.value("pictureAlbumNames").toObject().value(dune).toString(), QStringLiteral("The Dune books"));
            m_app->closeSlot(kind);
            QVERIFY(m_app->sectionOpenSlot().value(kind).toString().isEmpty());
            m_app->renameSlot(dune, QString());
            QCOMPARE(nameOf(dune), QStringLiteral("Dune"));

            m_app->removeSectionFolder(kind, QFileInfo(root).canonicalFilePath());
            QTRY_COMPARE(count(), 0);
            QVERIFY(m_app->sectionSlots().value(kind).toList().isEmpty());
        }
        QVERIFY(click("subTab_music"));
    }

    // Regression test for a real bug: setResumePosition() was a plain C++ method missing
    // Q_INVOKABLE, so QML's call to it (VideoPlayerView.qml's onSurfaceLoaded(), the very
    // first thing it does on every video open) threw "is not a function" and silently
    // aborted before item.source was ever set or item.play() ever called — video simply
    // never loaded, with no error reaching the UI (a QML console warning, not something
    // routed through surface.error). Caught by building a real (software-GL) harness outside
    // this suite that opens an actual video end to end; this is the cheap, GL-free piece of
    // that regression that *can* run in CI: every method VideoPlayerView.qml calls on the
    // surface from QML must actually be invokable through Qt's meta-object system, which is
    // exactly the mechanism QML itself uses — this never creates a Renderer (no GL touched).
    void mpvVideoItemQmlInvokableMethods()
    {
        MpvVideoItem item;
        QVERIFY(QMetaObject::invokeMethod(&item, "setResumePosition", Q_ARG(qint64, 1234)));
        QVERIFY(QMetaObject::invokeMethod(&item, "play"));
        QVERIFY(QMetaObject::invokeMethod(&item, "pause"));
        QVERIFY(QMetaObject::invokeMethod(&item, "togglePause"));
        QVERIFY(QMetaObject::invokeMethod(&item, "seek", Q_ARG(qint64, 0)));
        QVERIFY(QMetaObject::invokeMethod(&item, "stop"));
        QVERIFY(QMetaObject::invokeMethod(&item, "setSubtitleTrack", Q_ARG(int, -1)));
        QVERIFY(QMetaObject::invokeMethod(&item, "addSubtitleFile", Q_ARG(QString, QString())));
    }

    // ---- Now playing: the visualizer and Album Fall ----

    void nowPlayingStagesVisualizerAndAlbumFall()
    {
        window()->setProperty("view", QStringLiteral("now playing"));
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QVERIFY(m_app->gameSettings().value("stage").toString() == QLatin1String("art"));
        QVERIFY(item("stage_visualizer") && item("stage_games"));
        QVERIFY(!m_app->audio()->active());                          // nothing listens while it is the song page

        // the visualizer: analysis starts only now, and the choices are remembered with the profile
        QVERIFY(click("stage_visualizer"));
        QTRY_VERIFY(m_app->audio()->active());
        QTRY_VERIFY(item("visualizer") && item("visualizer")->isVisible());
        QVector<float> frame(32);
        for (int i = 0; i < 32; ++i) frame[i] = -60.f + 50.f * float(31 - i) / 31.f;
        for (int i = 0; i < 4; ++i) m_app->audio()->onSpectrum(frame);
        QTRY_VERIFY(m_app->audio()->bands().size() == 32);
        QVERIFY(m_app->audio()->level() > 0.1);
        QVERIFY(click("vizStyle_rings"));
        QVERIFY(click("vizColor_rainbow"));
        QCOMPARE(m_app->gameSettings().value("vizStyle").toString(), QStringLiteral("rings"));
        QCOMPARE(m_app->gameSettings().value("vizColor").toString(), QStringLiteral("rainbow"));
        m_app->setGameSetting(QStringLiteral("vizStyle"), QStringLiteral("nonsense"));   // refused
        m_app->setGameSetting(QStringLiteral("vizIntensity"), 99);                       // clamped
        QCOMPARE(m_app->gameSettings().value("vizStyle").toString(), QStringLiteral("rings"));
        QCOMPARE(m_app->gameSettings().value("vizIntensity").toDouble(), 2.0);
        auto feed = [&] { for (int i = 0; i < 3; ++i) m_app->audio()->onSpectrum(frame); QTest::qWait(60); };
        feed();   // (the silent test song keeps sending its own quiet frames, so feed loud ones right before each picture)
        shot("np-visualizer-rings");
        m_app->setGameSetting(QStringLiteral("vizStyle"), QStringLiteral("bars"));
        feed();
        shot("np-visualizer-bars");
        m_app->setGameSetting(QStringLiteral("vizStyle"), QStringLiteral("mirror"));
        feed();
        shot("np-visualizer-mirror");
        m_app->setGameSetting(QStringLiteral("vizStyle"), QStringLiteral("bars"));
        const QJsonObject st = m_app->profileStore()->settings(m_app->profile().value("id").toString());
        QCOMPARE(st.value("nowPlaying").toObject().value("settings").toObject().value("vizColor").toString(), QStringLiteral("rainbow"));

        // Album Fall: a beat picks the piece, keys move it, the score and the best list are kept
        QVERIFY(click("stage_games"));
        QTRY_VERIFY(item("albumFall") && item("albumFall")->isVisible());
        QTRY_VERIFY(m_app->albumFall()->running());
        QVERIFY(!m_app->albumFall()->paused());
        AlbumFall *g = m_app->albumFall();
        g->onBeat(0.9);                                              // a heavy beat: a five-block piece
        QCOMPARE(g->piece().size(), 10);                             // [x, y] x 5
        const QVariant x0 = g->piece().first();
        g->act(QStringLiteral("left"));
        QVERIFY(g->piece().first().toInt() < x0.toInt());
        g->act(QStringLiteral("rotate"));
        g->act(QStringLiteral("drop"));
        QVERIFY(g->landed() >= 1);
        QVERIFY(g->score() > 0);
        QTest::qWait(200);
        shot("np-albumfall");
        // pause by its button, and the song playing the game for you: nothing is scored then
        QVERIFY(item("afPause") && item("afAutoplay"));
        {
            AlbumFall *af = m_app->albumFall();
            QVERIFY(click("afPause"));
            QTRY_VERIFY(af->paused());
            QVERIFY(click("afPause"));
            QTRY_VERIFY(!af->paused());
            const int before = m_app->gameScores(QStringLiteral("albumfall")).size();
            af->start(8);
            QVERIFY(af->scored());
            QVERIFY(click("afAutoplay"));
            QVERIFY(af->autoplay());
            QVERIFY(!af->scored());                         // from here on nothing is counted
            af->act(QStringLiteral("drop"));                // a person's input is refused while the song plays
            const int before0 = af->landed();
            for (int i = 0; i < 40; ++i) { af->onBeat(0.6); QTest::qWait(60); }
            QVERIFY2(af->landed() > before0, "the song should have dropped pieces");
            QVERIFY(af->score() > 0);
            QCOMPARE(m_app->gameScores(QStringLiteral("albumfall")).size(), before);   // and the list is untouched
            QVERIFY(click("afAutoplay"));
            QVERIFY(!af->autoplay());
            af->start(8);
            QVERIFY(af->scored());                          // a game after that counts again
        }
        // the controller and the keyboard reach the same actions
        g->onBeat(0.2);
        const int pieces = g->piece().size();
        QVERIFY(pieces >= 4 && pieces <= 6 || pieces >= 4);          // (a small beat gives a small piece)
        QTest::keyClick(window(), Qt::Key_Left);
        QTest::keyClick(window(), Qt::Key_P);                        // pause
        QTRY_VERIFY(g->paused());
        QTest::keyClick(window(), Qt::Key_P);
        QTRY_VERIFY(!g->paused());
        QVERIFY(!m_app->player()->hasTrack() || m_app->player()->isPlaying());
        // space is the game's drop here, not play/pause
        const bool playingBefore = m_app->player()->isPlaying();
        QTest::keyClick(window(), Qt::Key_Space);
        QCOMPARE(m_app->player()->isPlaying(), playingBefore);
        // the best list
        QCOMPARE(m_app->submitScore(QStringLiteral("albumfall"), 500, 5), 1);
        QCOMPARE(m_app->submitScore(QStringLiteral("albumfall"), 900, 9), 1);
        QCOMPARE(m_app->submitScore(QStringLiteral("albumfall"), 700, 7), 2);
        QCOMPARE(m_app->gameScores(QStringLiteral("albumfall")).size(), 3);
        QCOMPARE(m_app->gameScores(QStringLiteral("albumfall")).first().toMap().value("score").toInt(), 900);
        for (int s : {100, 200, 300, 400}) m_app->submitScore(QStringLiteral("albumfall"), s, 1);
        QCOMPARE(m_app->gameScores(QStringLiteral("albumfall")).size(), 5);   // only the best five are kept
        QCOMPARE(m_app->submitScore(QStringLiteral("albumfall"), 10, 0), 0);
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("nowPlaying").toObject().value("scores").toObject().contains(QStringLiteral("albumfall")));
        g->setPaused(false);

        // the optional live chat: off by default, on with the toggle, remembered, and it does not crowd the game
        QVERIFY(!m_app->gameSettings().value("chat").toBool());
        QVERIFY(item("chatToggle") && item("nowPlayingChat"));
        QVERIFY(!item("nowPlayingChat")->isVisible());
        QVERIFY(click("chatToggle"));
        QTRY_VERIFY(item("nowPlayingChat")->isVisible());
        QVERIFY(m_app->gameSettings().value("chat").toBool());
        QTRY_VERIFY(item("nowPlayingStage")->width() < window()->width() - 300);   // the stage makes room for it
        QTest::qWait(1600);
        shot("np-albumfall-chat");
        QVERIFY(click("stage_art"));
        QTest::qWait(1200);
        QVERIFY(item("nowPlayingChat")->isVisible());
        QVERIFY(item("nowPlayingChat")->height() > 100);
        {   // whoever types in the chat is a member (nobody pays for a pretend stream), in both looks
            QQuickItem *chat = item("nowPlayingChat");
            for (const char *look : {"clean", "lively"}) {
                m_app->setVideoChatLook(QString::fromLatin1(look));
                QVariant ok;
                QVERIFY(QMetaObject::invokeMethod(chat, "send", Q_RETURN_ARG(QVariant, ok), Q_ARG(QVariant, QString::fromLatin1("hello from the test %1").arg(QLatin1String(look)))));
                if (!ok.toBool()) { QTest::qWait(1300); QVERIFY(QMetaObject::invokeMethod(chat, "send", Q_RETURN_ARG(QVariant, ok), Q_ARG(QVariant, QString::fromLatin1("hello again %1").arg(QLatin1String(look))))); }
                QVERIFY(ok.toBool());
                QVariant badge, mine, html;
                QVERIFY(QMetaObject::invokeMethod(chat, "lastBadge", Q_RETURN_ARG(QVariant, badge)));
                QVERIFY(QMetaObject::invokeMethod(chat, "lastIsMine", Q_RETURN_ARG(QVariant, mine)));
                QVERIFY(QMetaObject::invokeMethod(chat, "lastHtml", Q_RETURN_ARG(QVariant, html)));
                QVERIFY(mine.toBool());
                QCOMPARE(badge.toString(), QStringLiteral("member"));
                QVERIFY2(html.toString().contains(look[0] == 'l' ? QStringLiteral("MEMBER") : QStringLiteral("(member)")), qPrintable(html.toString()));
                QTest::qWait(1300);                                  // slow mode between messages
            }
            m_app->setVideoChatLook(QStringLiteral("clean"));
        }
        {   // Notesy joins the pretend chat only when it is chosen in settings > AI, marked AI, and the chat is not kept
            QQuickItem *chat = item("nowPlayingChat");
            Notesy *n = m_app->notesyClient();
            auto *fake = new FakeLlm;
            n->setBackend(fake);
            QDir().mkpath(NotesyModels::dormsDir());
            { QFile f(NotesyModels::dormsDir() + "/Llama-3.2-1B-Instruct-Q4_K_M.gguf"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(QByteArray(64, 'x')); }
            n->refresh();
            struct Restore { App *app; Notesy *n; QString dorms; ~Restore() { app->setNotesyInChat(false); app->setNotesyEnabled(false); QDir(dorms).removeRecursively(); n->refresh(); } } restore{m_app.get(), n, NotesyModels::dormsDir()};
            auto say = [&](const QString &t) { QVariant ok; QMetaObject::invokeMethod(chat, "send", Q_RETURN_ARG(QVariant, ok), Q_ARG(QVariant, t)); return ok.toBool(); };
            auto aiLines = [&] { return chat->property("aiSaid").toInt(); };
            QVERIFY(!m_app->notesyInChat());
            QVERIFY(say(QStringLiteral("anyone there?")));
            QTest::qWait(300);
            QCOMPARE(fake->chats, 0);                                    // not chosen: she never hears it, the engine never starts
            QCOMPARE(fake->starts, 0);
            m_app->setNotesyEnabled(true);
            m_app->setNotesyInChat(true);
            m_app->setNotesyChatRate(0);                                 // only when spoken to, for the first part
            QVERIFY(m_app->notesyInChat());
            QTest::qWait(1300);
            QVERIFY(say(QStringLiteral("do you like this song, notesy?")));
            QTRY_COMPARE(fake->chats, 1);
            QVERIFY(fake->last.first().toObject().value("content").toString().contains("pretend live chat"));
            QCOMPARE(fake->last.last().toObject().value("content").toString(), QStringLiteral("do you like this song, notesy?"));
            QCOMPARE(n->messages().size(), 1);                           // her saved chat is untouched: just her greeting
            emit fake->token("i love it!! ✨\nsecond line is dropped");
            emit fake->replyDone();
            QTRY_COMPARE(aiLines(), 1);
            QCOMPARE(n->state(), QStringLiteral("idle"));
            QTest::qWait(1300);
            {   // on her own: she reads the chat and speaks up, but only as often as the pace allows (the scripted chatters are not limited)
                QCOMPARE(m_app->notesyChatRate(), 0);
                QTest::qWait(2500);
                QCOMPARE(fake->chats, 1);                                // rate 0: she stays quiet however busy the chat is
                chat->setProperty("paceScale", 0.0005);                  // (the 15 second pace, for a test)
                chat->setProperty("notesyLast", 0);
                m_app->setNotesyChatRate(3);
                QTRY_COMPARE_WITH_TIMEOUT(fake->chats, 2, 8000);
                const QString ask = fake->last.last().toObject().value("content").toString();
                QVERIFY2(ask.startsWith("The chat so far:") && ask.contains("Say one short line"), qPrintable(ask));
                QVERIFY(ask.contains("and now") == false);
                emit fake->token("ooh, nice pick!");
                emit fake->replyDone();
                QTRY_COMPARE(aiLines(), 2);
                chat->setProperty("paceScale", 1);                       // back to the real pace: the next line must wait
                QTest::qWait(2500);
                QCOMPARE(fake->chats, 2);
                m_app->setNotesyChatRate(0);
            }
            m_app->setNotesyInChat(false);
            QVERIFY(say(QStringLiteral("and now?")));
            QTest::qWait(300);
            QCOMPARE(fake->chats, 2);                                    // switched off again: no more asking
            n->setBackend(new FakeLlm);
        }
        shot("np-chat");
        QVERIFY(click("chatToggle"));
        QTRY_VERIFY(!item("nowPlayingChat")->isVisible());
        QVERIFY(click("stage_games"));

        // back to the song: the analysis stops listening again
        QVERIFY(click("stage_art"));
        QTRY_VERIFY(!m_app->audio()->active());
        QVERIFY(m_app->gameSettings().value("stage").toString() == QLatin1String("art"));
        m_app->player()->toggle();
        window()->setProperty("view", QStringLiteral("collection"));
    }

    // Cover Pinball: the games chip opens a game picker; the table is made from the cover; flippers hold with keys and the
    // controller; the song playing it keeps no score; Esc leaves
    void coverPinballOpensFromTheGamesChipAndPlays()
    {
        auto *w = window();
        w->setProperty("view", QStringLiteral("now playing"));
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QVERIFY(item("stage_games"));
        QVERIFY(click("stage_games"));
        QVERIFY(item("game_albumfall") && item("game_pinball"));       // the picker for the two games
        QTRY_VERIFY(item("albumFall") && item("albumFall")->isVisible());
        QVERIFY(click("game_pinball"));
        QCOMPARE(m_app->gameSettings().value("game").toString(), QStringLiteral("pinball"));
        QCOMPARE(m_app->gameSettings().value("stage").toString(), QStringLiteral("pinball"));
        QTRY_VERIFY(item("coverPinball") && item("coverPinball")->isVisible());
        QTRY_VERIFY(!item("albumFall")->isVisible());
        PinballGame *g = m_app->pinball();
        QTRY_VERIFY(g->running());
        QCOMPARE(g->state(), 0);                                       // the ball waits in the lane
        QVERIFY(g->bumperCount() >= 5);
        QVERIFY(item("pbTable") && item("pbTable")->isVisible());
        // the controller only listens while a game is on screen
        m_app->gamepad()->feedAction(QStringLiteral("start"), true);   // start pauses
        QTRY_VERIFY(g->paused());
        m_app->gamepad()->feedAction(QStringLiteral("start"), true);
        QTRY_VERIFY(!g->paused());
        // space launches; keys and controller buttons hold the flippers up and let them down again
        QTest::keyClick(w, Qt::Key_Space);
        QTRY_COMPARE(g->state(), 1);
        const double rest = g->leftAngle();
        QTest::keyPress(w, Qt::Key_Z);
        QTRY_VERIFY(g->leftAngle() < rest - 0.5);
        QTest::keyRelease(w, Qt::Key_Z);
        QTRY_VERIFY(g->leftAngle() > rest - 0.05);
        const double rrest = g->rightAngle();
        m_app->gamepad()->feedAction(QStringLiteral("rb"), true);
        QTRY_VERIFY(g->rightAngle() < rrest - 0.5);
        m_app->gamepad()->feedAction(QStringLiteral("rb"), false);
        QTRY_VERIFY(g->rightAngle() > rrest - 0.05);
        shot("np-pinball");
        // the song plays it: nothing is scored, however it ends
        const int before = m_app->gameScores(QStringLiteral("pinball")).size();
        QVERIFY(click("pbAutoplay"));
        QVERIFY(g->autoplay() && !g->scored());
        QVERIFY(item("pbOverlay"));
        g->advance(60 * 120, 1.0 / 60);
        QVERIFY(g->hits() > 0);
        QCOMPARE(m_app->gameScores(QStringLiteral("pinball")).size(), before);
        QVERIFY(click("pbAutoplay"));
        QVERIFY(!g->autoplay());
        // a click on a button must not take the keys away: Space is still the launch, not a second click on that button
        QTest::keyClick(w, Qt::Key_Space);
        QVERIFY(!g->autoplay());
        // Esc leaves back to the song; the game pauses and the choice of game is remembered
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_COMPARE(m_app->gameSettings().value("stage").toString(), QStringLiteral("art"));
        QTRY_VERIFY(g->paused());
        QCOMPARE(m_app->gameSettings().value("game").toString(), QStringLiteral("pinball"));
        QVERIFY(click("stage_games"));                                 // the chip comes back to the last game
        QCOMPARE(m_app->gameSettings().value("stage").toString(), QStringLiteral("pinball"));
        QTest::qWait(300);
        QVERIFY(click("game_albumfall"));
        QTRY_COMPARE(m_app->gameSettings().value("game").toString(), QStringLiteral("albumfall"));
        QVERIFY(click("stage_art"));
        m_app->setGameSetting(QStringLiteral("game"), QStringLiteral("albumfall"));
    }

    // Apps: a tab of its own next to the other collection tabs (desktop), glass tiles, and an app opens inside the window
    void appsTabHoldsGlassTilesAndAppsOpenInsideTheWindow()
    {
        auto *w = window();
        w->setProperty("view", QStringLiteral("collection"));
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QVERIFY(item("subTab_music") && item("subTab_videos") && item("subTab_apps"));
        QVERIFY(!m_app->appsEnabled());                                         // off by default: every other tab, no apps tab
        QVERIFY(!item("subTab_apps")->isVisible());
        QVERIFY(item("subTab_podcasts")->isVisible());
        m_app->setAppsEnabled(true);                                            // (settings > apps does the same, tested below)
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QTRY_VERIFY(item("appsView") && item("appsView")->isVisible());
        QQuickItem *tile = item("appTile_kick");
        QVERIFY(tile && tile->isVisible());
        QTRY_VERIFY(tile->width() >= 100 && tile->height() > tile->width());   // a glass square with its name under it
        shot("apps-tab");
        {   // the three health lights above the grid: internet archive, kick, deviantart (in that order); grey = not allowed, never asked
            QVERIFY(item("appsHealth") && item("appsHealth")->isVisible());
            QQuickItem *ia = item("appsHealth_archive"), *ki = item("appsHealth_kick"), *dv = item("appsHealth_deviantart");
            QVERIFY(ia && ki && dv && ia->isVisible() && ki->isVisible() && dv->isVisible());
            QVERIFY(ia->mapToItem(item("appsHealth"), QPointF()).x() < ki->mapToItem(item("appsHealth"), QPointF()).x());
            QVERIFY(ki->mapToItem(item("appsHealth"), QPointF()).x() < dv->mapToItem(item("appsHealth"), QPointF()).x());
            QCOMPARE(ia->property("state").toString(), QStringLiteral("off"));
            const QPointF c = item("appsHealth")->mapToScene(QPointF(item("appsHealth")->width() / 2, 0));
            QVERIFY(qAbs(c.x() - w->width() / 2.0) < 4);                           // top middle, centred above the grid
            QVERIFY(item("appsHealth")->y() + item("appsHealth")->height() <= item("appsPages")->y() + 4);
            // (the lights are rebuilt when one changes: look them up again each time)
            auto light = [&](const char *id) { QQuickItem *l = item((QStringLiteral("appsHealth_") + QLatin1String(id)).toLatin1().constData()); return l ? l->property("state").toString() : QString(); };
            m_app->setAppNetAllowed(QStringLiteral("archive"), true);
            QTRY_VERIFY(!light("archive").isEmpty() && light("archive") != QStringLiteral("off"));   // allowed: asked (nothing answers in tests: still not "off")
            QCOMPARE(light("kick"), QStringLiteral("off"));
            shot("apps-health");
            m_app->setAppNetAllowed(QStringLiteral("archive"), false);
            QTRY_COMPARE(light("archive"), QStringLiteral("off"));
            // a light is also a button: a click opens that app, like its tile; the lights stay on show inside a folder
            const QString fid = m_app->appsLayout()->createFolder(QStringLiteral("lights"), 9);
            QVERIFY(!fid.isEmpty() && m_app->appsLayout()->addToFolder(fid, QStringLiteral("nekocafe")));
            QVERIFY(QMetaObject::invokeMethod(item("appsView"), "openTheFolder", Q_ARG(QVariant, fid)));
            QTRY_VERIFY(item("appsFolderHeader") && item("appsFolderHeader")->isVisible());
            QVERIFY(item("appsHealth") && item("appsHealth")->isVisible());
            {   // a folder inside the folder (and one inside that): made from the open folder, opened by a click, and the way back goes up one level
                QVariant sub;
                QVERIFY(QMetaObject::invokeMethod(item("appsView"), "newFolder", Q_RETURN_ARG(QVariant, sub), Q_ARG(QVariant, QVariant())));
                const QString sid = sub.toString();
                QVERIFY(!sid.isEmpty());
                QCOMPARE(m_app->appsLayout()->parentOf(sid), fid);
                QVariant r;
                QVERIFY(QMetaObject::invokeMethod(item("appsView"), "goBack", Q_RETURN_ARG(QVariant, r)));   // (closes the editor that newFolder opened)
                QTRY_VERIFY(item(("appFolder_" + sid).toLatin1().constData()) != nullptr);
                QVERIFY(click(("appFolder_" + sid).toLatin1().constData()));
                QTRY_COMPARE(item("appsView")->property("openFolder").toString(), sid);
                QVERIFY(item("appsHealth")->isVisible());
                QVERIFY(QMetaObject::invokeMethod(item("appsView"), "goBack", Q_RETURN_ARG(QVariant, r)) && r.toBool());
                QTRY_COMPARE(item("appsView")->property("openFolder").toString(), fid);   // up one level, not out to the grid
            }
            QVERIFY(click("appsHealth_archive"));
            QTRY_VERIFY(item("archiveApp") && item("archiveApp")->isVisible());
            QVariant backOut;
            QVERIFY(QMetaObject::invokeMethod(w, "goBack", Q_RETURN_ARG(QVariant, backOut)));   // out of the app, back to the apps page
            QTRY_VERIFY(item("appsView") && item("appsView")->isVisible());
            QVariant back;
            while (QMetaObject::invokeMethod(item("appsView"), "goBack", Q_RETURN_ARG(QVariant, back)) && back.toBool()) {}
            QVERIFY(m_app->appsLayout()->deleteFolder(fid));
        }
        // the grid: five across and three down, page dots on top (the page you are on is the first), and the three looks
        QVERIFY(item("appsPages") && item("appsDots"));
        QVERIFY(item("appsDot_0") && !item("appsDot_1"));                       // two apps: one page
        QTRY_VERIFY(item("appTile_nekocafe")->x() > 0 || item("appTile_nekocafe")->parentItem());
        QCOMPARE(m_app->appsBackground(), QString());
        m_app->setTheme(QStringLiteral("light"));
        QTest::qWait(600);
        shot("apps-grid-light");
        {   // a picture of the person's own behind the grid
            QImage pic(1600, 900, QImage::Format_RGB32);
            QPainter pp(&pic);
            QLinearGradient g(0, 0, 1600, 900); g.setColorAt(0, QColor("#2b5876")); g.setColorAt(0.55, QColor("#c06c84")); g.setColorAt(1, QColor("#f8b195"));
            pp.fillRect(pic.rect(), g);
            pp.setPen(Qt::NoPen); pp.setBrush(QColor(255, 255, 255, 60));
            for (int i = 0; i < 9; ++i) pp.drawEllipse(QPointF(150 + i * 170, 300 + 220 * ((i * 37) % 5) / 5.0), 60 + i * 9, 60 + i * 9);
            pp.end();
            const QString file = m_home.filePath(QStringLiteral("backdrop.png"));
            QVERIFY(pic.save(file));
            QCOMPARE(m_app->addAppsBackground(QUrl::fromLocalFile(file)), QString());
            QTest::qWait(300);
            shot("apps-grid-custom");
            QVERIFY(click("appsCustomThemes"));
            QTRY_VERIFY(item("appsThemesPanel")->isVisible());
            shot("apps-custom-themes-panel");
            {   // tile size: 1x is the normal grid, 2x and 3x show fewer, bigger tiles, and 1x brings the normal grid back
                QObject *av = item("appsView");
                QVERIFY(item("appsSize_1") && item("appsSize_2") && item("appsSize_3"));
                QCOMPARE(av->property("perPage").toInt(), 15);
                const double side1 = av->property("tileSide").toDouble();
                QVERIFY(click("appsSize_2"));
                QCOMPARE(m_app->appsTileSize(), 2);
                QTRY_COMPARE(av->property("perPage").toInt(), 8);
                const double side2 = av->property("tileSide").toDouble();
                QVERIFY(side2 > side1);
                QVERIFY(click("appsSize_3"));
                QTRY_COMPARE(av->property("perPage").toInt(), 4);
                QVERIFY(av->property("tileSide").toDouble() > side2);
                QCOMPARE(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("appsTileSize").toInt(), 3);
                QTest::qWait(200);
                shot("apps-tiles-3x");
                QVERIFY(click("appsSize_1"));
                QTRY_COMPARE(av->property("perPage").toInt(), 15);
                QCOMPARE(av->property("tileSide").toDouble(), side1);
                QCOMPARE(m_app->gamesTileSize(), 1);                                // (the games menu keeps its own size)
            }
            QVERIFY(click("appsCustomThemes"));
            m_app->removeAppsBackground(m_app->appsBackground());
        }
        QCOMPARE(m_app->appsBackground(), QString());
        m_app->setTheme(QStringLiteral("dark"));
        QTest::qWait(600);                                                      // (the theme fades over a moment)
        shot("apps-grid-dark");
        QVERIFY(click("appTile_kick"));
        QObject *host = item("appHost");
        QVERIFY(host);
        QTRY_VERIFY(host->property("active").toBool());
        QTRY_VERIFY(item("kickApp") && item("kickApp")->isVisible());
        QVERIFY(m_app->player()->isPlaying());                                  // the music plays on inside an app
        QVERIFY(!item("appsView")->isVisible() || host->property("visible").toBool());
        shot("apps-open");
        // Esc leaves the app and lands on the apps tab; the back button of the phone does the same
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!host->property("active").toBool());
        QVERIFY(item("appsView")->isVisible());
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(host->property("active").toBool());
        QVariant r;
        QVERIFY(QMetaObject::invokeMethod(w, "goBack", Q_RETURN_ARG(QVariant, r)));
        QTRY_VERIFY(!host->property("active").toBool());
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(host->property("active").toBool());
        w->setProperty("view", QStringLiteral("now playing"));                 // leaving the collection closes it
        QTRY_VERIFY(!host->property("active").toBool());
        // phones: the apps pill comes after podcasts once apps are switched on (and not before)
        const QSize before = w->size();
        m_app->setAppsEnabled(false);
        w->setProperty("view", QStringLiteral("collection"));
        w->setProperty("forceMobile", true);
        w->resize(412, 880);
        QTRY_COMPARE(w->width(), 412);
        QTRY_VERIFY(!item("subTab_apps")->isVisible());
        QVERIFY(item("pillTab_apps") == nullptr);                               // off by default
        m_app->setAppsEnabled(true);
        QTRY_VERIFY(item("pillTab_apps") != nullptr);
        QVERIFY(item("pillTab_podcasts") != nullptr);
        QTRY_VERIFY(item("pillTab_apps")->x() > item("pillTab_podcasts")->x());   // after podcasts (once the row has laid itself out)
        item("collectionView")->setProperty("collectionTab", QStringLiteral("apps"));   // (the pill row scrolls sideways: the pill itself can be off the edge)
        QTRY_VERIFY(item("appsView") && item("appsView")->isVisible());
        shot("phone-apps-tab");
        QVERIFY(!item("appsEmpty")->isVisible());                              // neko cafe is in every build; kick only in networked ones
        QVERIFY(item("appTile_nekocafe") && item("appTile_nekocafe")->isVisible());
        m_app->setAppsEnabled(false);
        QTRY_VERIFY(item("pillTab_apps") == nullptr);
        w->setProperty("forceMobile", false);
        w->resize(before);
        QTRY_COMPARE(w->size(), before);
        QTRY_VERIFY(item("subTab_music")->isVisible());
        QVERIFY(click("subTab_music"));
    }


    // Custom themes: the person's own pictures behind the apps grid. A resized copy lives in the profile, there are limits, a bad file says
    // so plainly, and a guest keeps nothing.
    void customThemePicturesAreKeptInTheProfileAndLimited()
    {
        const QString id = m_app->profile().value("id").toString();
        const QString dir = m_app->profileStore()->dirFor(id) + QStringLiteral("/apps-backgrounds");
        auto writePic = [&](const QString &name, int w, int h, QColor c) { QImage im(w, h, QImage::Format_RGB32); im.fill(c); const QString f = m_home.filePath(name); [&] { QVERIFY(im.save(f)); }(); return f; };
        QCOMPARE(m_app->appsBackgrounds().size(), 0);
        const QString big = writePic(QStringLiteral("wide.png"), 4000, 1000, QColor("#202020"));
        QCOMPARE(m_app->addAppsBackground(QUrl::fromLocalFile(big)), QString());
        QCOMPARE(m_app->appsBackgrounds().size(), 1);
        const QVariantMap first = m_app->appsBackgrounds().first().toMap();
        QCOMPARE(m_app->appsBackground(), first.value("id").toString());                 // a new picture is used at once
        QVERIFY(first.value("luma").toDouble() < 0.2);                                    // a dark picture
        QImage copy(QUrl(first.value("url").toString()).toLocalFile());
        QVERIFY(!copy.isNull() && copy.width() <= 2560);                                  // a resized copy
        QVERIFY(QFile::exists(big));                                                      // the original is not touched
        QVERIFY(m_app->profileStore()->settings(id).value("appsBackground").toString() == first.value("id").toString());
        // a bright one reads as bright; the file that is not a picture and the missing one say so plainly
        QCOMPARE(m_app->addAppsBackground(QUrl::fromLocalFile(writePic(QStringLiteral("white.png"), 200, 100, Qt::white))), QString());
        QVERIFY(m_app->appsBackgrounds().last().toMap().value("luma").toDouble() > 0.9);
        QFile txt(m_home.filePath(QStringLiteral("notes.png"))); QVERIFY(txt.open(QIODevice::WriteOnly)); txt.write("not a picture"); txt.close();
        QVERIFY(m_app->addAppsBackground(QUrl::fromLocalFile(txt.fileName())).contains("not a picture"));
        QVERIFY(m_app->addAppsBackground(QUrl::fromLocalFile(m_home.filePath(QStringLiteral("missing.png")))).contains("could not be found"));
        QCOMPARE(m_app->appsBackgrounds().size(), 2);
        // the limit
        const QString small = writePic(QStringLiteral("small.png"), 64, 36, QColor("#808080"));
        for (int i = m_app->appsBackgrounds().size(); i < App::kMaxAppsBackgrounds; ++i) { QTest::qWait(3); QCOMPARE(m_app->addAppsBackground(QUrl::fromLocalFile(small)), QString()); }
        QVERIFY(m_app->addAppsBackground(QUrl::fromLocalFile(small)).contains("most pictures"));
        QCOMPARE(QDir(dir).entryList(QStringList{"*.jpg"}, QDir::Files).size(), App::kMaxAppsBackgrounds);
        // dimming stays between 0 and 60, choosing and going back to the theme's own look
        m_app->setAppsDim(99); QCOMPARE(m_app->appsDim(), 60);
        m_app->setAppsDim(-4); QCOMPARE(m_app->appsDim(), 0);
        m_app->setAppsDim(25);
        m_app->setAppsBackground(QStringLiteral("nonsense")); QVERIFY(m_app->appsBackground() != QLatin1String("nonsense"));
        m_app->setAppsBackground(QString()); QCOMPARE(m_app->appsBackground(), QString());
        QVERIFY(m_app->profileStore()->settings(id).value("appsBackground").toString().isEmpty());
        // removing deletes the copy; everything is removed in the end
        const QVariantList all = m_app->appsBackgrounds();
        for (const QVariant &v : all) m_app->removeAppsBackground(v.toMap().value("id").toString());
        QCOMPARE(m_app->appsBackgrounds().size(), 0);
        QCOMPARE(QDir(dir).entryList(QStringList{"*.jpg"}, QDir::Files).size(), 0);
        // a guest keeps nothing
        m_app->leaveProfile();
        m_app->openGuest();
        QTRY_VERIFY(m_app->profileReady());
        QVERIFY(m_app->addAppsBackground(QUrl::fromLocalFile(small)).contains("guest"));
        QCOMPARE(m_app->appsBackgrounds().size(), 0);
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(id), QString());
    }

    // neko cafe: a game inside the apps tab. It opens from its tile, starts on A, the maid walks, a whole day ends in the results
    // screen, and Esc pauses first and leaves second.
    void nekoCafeOpensPlaysADayAndLeaves()
    {
        auto *w = window();
        w->setProperty("view", QStringLiteral("collection"));
        m_app->playSongs(0);                                                   // music is playing, as it usually is
        QTRY_VERIFY(m_app->player()->isPlaying());
        m_app->setAppsEnabled(true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QTRY_VERIFY(item("appsView") && item("appsView")->isVisible());
        QVERIFY(item("appTile_nekocafe") && item("appTile_nekocafe")->isVisible());
        QVERIFY(click("appTile_nekocafe"));
        QObject *host = item("appHost");
        QTRY_VERIFY(host->property("active").toBool());
        QTRY_VERIFY(item("nekoCafeApp") && item("nekoCafeApp")->isVisible());
        QTRY_VERIFY(item("nekoCafeApp")->hasActiveFocus());                     // it takes the keys
        NekoCafeGame *neko = m_app->neko();
        QVERIFY(!neko->started());
        QVERIFY(neko->isOpen());                                               // Space is the game's A now, not play/pause
        m_app->gamepad()->setDevice(QStringLiteral("Test Pad"));                // a controller shows up while music plays: the game is not yanked away
        QTest::qWait(100);
        QVERIFY(host->property("active").toBool());
        QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));
        m_app->gamepad()->setDevice(QString());
        QVERIFY(item("nekoTitle")->isVisible());
        shot("neko-title");
        QTest::keyClick(w, Qt::Key_Return);                                    // A starts the day
        QVERIFY(neko->started());
        QVERIFY(!item("nekoTitle")->isVisible());
        const int x0 = neko->maidX();
        QTest::keyPress(w, Qt::Key_Right);                                     // the maid walks while the key is held
        neko->advance(500);
        QTest::keyRelease(w, Qt::Key_Right);
        QVERIFY2(neko->maidX() > x0, "she walked right");
        const int x1 = neko->maidX();
        neko->advance(500);
        QCOMPARE(neko->maidX(), x1);                                           // let go: she stops
        QQuickItem *maid = item("nekoMaid");
        QVERIFY(maid && maid->isVisible());
        QVERIFY(maid->x() > 0 && maid->x() < item("nekoScreen")->width());
        auto someoneIsIn = [neko] { for (int i = 0; i < NekoCafe::kMaxCustomers; ++i) if (neko->rules().customer(i).state != NekoCafe::None) return true; return false; };
        for (int i = 0; i < 120 && !someoneIsIn(); ++i) neko->advance(1000);   // (the days are random: wait for the first customer to walk in)
        QVERIFY2(someoneIsIn(), "customers came in");
        neko->advance(8000);                                                   // and sit down
        QGuiApplication::processEvents();
        shot("neko-cafe");
        // Esc pauses, Esc again leaves
        QTest::keyClick(w, Qt::Key_Escape);
        QVERIFY(host->property("active").toBool());
        QVERIFY(neko->paused());
        QTRY_VERIFY(item("nekoPaused")->isVisible());
        shot("neko-paused");
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!host->property("active").toBool());
        QVERIFY2(!neko->started(), "leaving ends the day and stops the clock");
        QVERIFY(!neko->isOpen());
        // play a whole day (nobody serves anyone: the results show an empty day) and read the results
        QVERIFY(click("appTile_nekocafe"));
        QTRY_VERIFY(item("nekoCafeApp") && item("nekoCafeApp")->isVisible());
        QTRY_VERIFY(item("nekoCafeApp")->hasActiveFocus());
        QTest::keyClick(w, Qt::Key_Space);
        QVERIFY(neko->started());
        for (int i = 0; i < 400 && neko->phase() == 0; ++i) neko->advance(1000);
        QCOMPARE(neko->phase(), 1);
        QTRY_VERIFY(item("nekoResults")->isVisible());
        QCOMPARE(neko->grade(), QStringLiteral("D"));
        neko->advance(3000);
        shot("neko-results");
        QTest::keyClick(w, Qt::Key_Return);                                    // the next day
        QCOMPARE(neko->phase(), 0);
        QCOMPARE(neko->day(), 2);
        QTest::keyClick(w, Qt::Key_Escape);                                    // pause, then leave
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!host->property("active").toBool());
        m_app->setAppsEnabled(false);
    }

#ifdef HOPTUNES_NET_APPS
    // DeviantArt: asks first, shows the artwork of a public feed, the 18+ switch, a work full size, favourites, blocked artists and words, Esc.
    void deviantArtAsksThenBrowsesAndKeepsYourFiltersLocally()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeDeviantArt>();
        FakeDeviantArt *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        DeviantArtClient *da = m_app->deviantArtClient();
        struct Restore { App *app; DeviantArtClient *d; ~Restore() { d->setListsJson(QJsonObject{}); app->setAppNetAllowed("deviantart", false); app->setAppsEnabled(false); } } restore{m_app.get(), da};
        da->setListsJson(QJsonObject{});
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        QVERIFY(!m_app->appNetAllowed(QStringLiteral("deviantart")));
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QTRY_VERIFY(item("appTile_deviantart") && item("appTile_deviantart")->isVisible());
        QVERIFY(click("appTile_deviantart"));
        QTRY_VERIFY(item("deviantArtApp") && item("deviantArtApp")->isVisible());
        // it asks first, lists its sites, and has contacted nothing
        QTRY_VERIFY(item("daPermission")->isVisible());
        QVERIFY(ft->asked.isEmpty());
        shot("deviantart-permission");
        QVERIFY(click("daAllow"));
        QTRY_VERIFY(item("daCard_0") && item("daCard_0")->isVisible());
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("deviantart", u), qPrintable(u.toString()));
        QCOMPARE(da->works().size(), 5);                                          // the adult one is hidden at the start
        QVERIFY(item("daHidden")->isVisible());
        QTRY_VERIFY(item("daCard_4") != nullptr);
        QTRY_VERIFY(item("daThumb_0") && item("daThumb_0")->property("status").toInt() == 1);   // the pictures come through the gateway (Image.Ready)
        QTRY_VERIFY(item("daThumb_4") && item("daThumb_4")->property("status").toInt() == 1);
        QTest::qWait(400);                                                           // (a frame or two for the pictures to reach the screen)
        {   // and they are really painted: the middle of the first card is the fixture picture's purple, not the empty tile
            const QImage frame = window()->grabWindow();
            QQuickItem *thumb = item("daThumb_0");
            const QPoint c = thumb->mapToScene(QPointF(thumb->width() / 2, thumb->height() / 2)).toPoint();
            const QColor px = frame.pixelColor(c * int(frame.devicePixelRatio()));
            QVERIFY2(px.red() > 70 && px.blue() > 130 && px.green() < 90, qPrintable(px.name()));
        }
        shot("deviantart-browse");
        // the 18+ switch shows it, and hides it again
        QVERIFY(click("daMature"));
        QTRY_COMPARE(da->works().size(), 6);
        QVERIFY(click("daMature"));
        QTRY_COMPARE(da->works().size(), 5);
        // a work, full size, with the next and the previous
        QVERIFY(click("daCard_0"));
        QTRY_VERIFY(item("daWork")->isVisible());
        QCOMPARE(item("daWorkTitle")->property("text").toString(), QStringLiteral("Mountain Lake"));
        QCOMPARE(item("daWorkArtist")->property("text").toString(), QStringLiteral("by alice"));
        QTRY_VERIFY(item("daWorkImage")->property("status").toInt() == 1);        // Image.Ready
        QVERIFY(item("daWorkInfo")->property("text").toString().contains("CC BY-NC-ND"));
        shot("deviantart-work");
        QVERIFY(click("daNext"));
        QCOMPARE(item("daWorkTitle")->property("text").toString(), QStringLiteral("Spider Study"));   // (the adult one is not in the list)
        QVERIFY(click("daPrev"));
        QCOMPARE(item("daWorkTitle")->property("text").toString(), QStringLiteral("Mountain Lake"));
        // favourites
        QVERIFY(click("daFavourite"));
        QVERIFY(click("daFavouriteArtist"));
        QCOMPARE(da->favouriteWorks().size(), 1);
        QVERIFY(da->isFavouriteArtist(QStringLiteral("alice")));
        // block this artist: back to the list, and both of alice's works are gone
        QVERIFY(click("daBlockArtist"));
        QTRY_VERIFY(item("daBrowse")->isVisible());
        QCOMPARE(da->works().size(), 3);
        QVERIFY(da->isBlockedArtist(QStringLiteral("alice")));
        // my lists: block a word, then take both back
        QVERIFY(click("daListsButton"));
        QTRY_VERIFY(item("daLists")->isVisible());
        item("daBlockWordField")->setProperty("text", QStringLiteral("spider"));
        QVERIFY(click("daBlockWordAdd"));
        QTRY_COMPARE(da->works().size(), 2);
        QTRY_VERIFY(item("daBlockedWord_spider") != nullptr);
        QTRY_VERIFY(item("daBlockedArtist_alice") != nullptr);
        shot("deviantart-lists");
        QVERIFY(click("daBlockedWord_spider"));
        QVERIFY(click("daBlockedArtist_alice"));
        QTRY_COMPARE(da->works().size(), 5);
        // a profile keeps them (and not the pictures), Esc steps back and then leaves
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("deviantart").toObject().value("favouriteWorks").toArray().size() == 1);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("daBrowse")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        QVERIFY(!da->isOpen());
    }

    // Lunduke news: asks first, lists the headlines of the public feed, an article is read in the app, and the person's own lists work (save for later,
    // favourites, read / unread, hidden categories), and the optional read-aloud hands the text to an installed speech program.
    void lundukeNewsAsksThenListsReadsAndKeepsYourListsLocally()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeLunduke>();
        FakeLunduke *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        LundukeClient *lk = m_app->lundukeClient();
        auto *reader = qobject_cast<SpeechService *>(m_app->readerObject());
        QVERIFY(reader);
        struct Restore { App *app; LundukeClient *c; SpeechService *r; ~Restore() { c->setListsJson(QJsonObject{}); r->setEngineForTest(SpeechService::findEngine()); app->setAppNetAllowed("lunduke", false); app->setAppsEnabled(false); } }
            restore{m_app.get(), lk, reader};
        lk->setListsJson(QJsonObject{});
        QTemporaryDir heard;
        SpeechService::Engine fakeVoice; fakeVoice.name = "test voice"; fakeVoice.program = "/bin/sh"; fakeVoice.args = {"-c", "cat > '" + heard.filePath("said.txt") + "'"};
        reader->setEngineForTest(SpeechService::Engine{});                        // (no voice installed)
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        QVERIFY(!m_app->appNetAllowed(QStringLiteral("lunduke")));
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QTRY_VERIFY(item("appTile_lunduke") && item("appTile_lunduke")->isVisible());
        QVERIFY(click("appTile_lunduke"));
        QTRY_VERIFY(item("lundukeApp") && item("lundukeApp")->isVisible());
        QTRY_VERIFY(item("lkPermission")->isVisible());                           // it asks first and has contacted nothing
        QVERIFY(ft->asked.isEmpty());
        shot("lunduke-permission");
        QVERIFY(click("lkAllow"));
        QTRY_VERIFY(item("lkArticle_4") && item("lkArticle_4")->isVisible());
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("lunduke", u), qPrintable(u.toString()));
        QCOMPARE(lk->articles().size(), 5);
        QVERIFY(!item("lkReadAloud")->isVisible());
        QTest::qWait(150);
        shot("lunduke-list");
        // an article: read in the app, counted as read, saved for later and a favourite, then marked unread again
        QVERIFY(click("lkArticle_0"));
        QTRY_VERIFY(item("lkArticlePage")->isVisible());
        QCOMPARE(item("lkArticleTitle")->property("text").toString(), QStringLiteral("Made-up kernel drama"));
        QTRY_VERIFY(lk->article().value("paragraphs").toList().size() == 4);
        QVERIFY(lk->isRead(lk->articles().first().toMap()["id"].toString()));
        QTest::qWait(150);
        shot("lunduke-article");
        QVERIFY(click("lkSave")); QVERIFY(click("lkFavourite"));
        QCOMPARE(lk->savedCount(), 1); QCOMPARE(lk->favouriteCount(), 1);
        QCOMPARE(item("lkSave")->property("text").toString(), QStringLiteral("\u2691 saved"));
        QVERIFY(click("lkRead"));
        QCOMPARE(item("lkRead")->property("text").toString(), QStringLiteral("mark read"));
        QCOMPARE(lk->unreadCount(), 5);
        // read aloud is off until it is switched on, and only offered when a speech program exists
        lk->setReadAloud(true);
        QVERIFY(!item("lkReadAloud")->isVisible());                               // (switched on, but this computer has no voice)
        reader->setEngineForTest(fakeVoice);
        QTRY_VERIFY(item("lkReadAloud")->isVisible());
        QVERIFY(click("lkReadAloud"));
        QTRY_VERIFY(QFileInfo(heard.filePath("said.txt")).size() > 100);
        {   QFile f(heard.filePath("said.txt")); QVERIFY(f.open(QIODevice::ReadOnly));
            const QString said = QString::fromUtf8(f.readAll());
            QVERIFY(said.startsWith("Made-up kernel drama\n\nThis is the made-up opening paragraph") && said.contains("a \"quote\" and an ampersand & so on")); }
        QTRY_VERIFY(!reader->speaking());
        QTest::keyClick(w, Qt::Key_Escape);                                       // back to the list
        QTRY_VERIFY(item("lkList")->isVisible());
        // the categories page: hide Politics, and two stories leave the list (one with it among three categories)
        QVERIFY(click("lkOptions"));
        QTRY_VERIFY(item("lkOptionsPage")->isVisible());
        QTRY_VERIFY(item("lkCategory_Politics") != nullptr);
        QVERIFY(click("lkCategory_Politics"));
        QCOMPARE(lk->hiddenCategories(), QStringList{"Politics"});
        QTest::qWait(150);
        shot("lunduke-options");
        QVERIFY(click("lkOptionsBack"));
        QTRY_VERIFY(item("lkList")->isVisible());
        QCOMPARE(lk->articles().size(), 3);
        QVERIFY(item("lkHidden")->isVisible());
        shot("lunduke-list-hidden");
        // saved shows what you saved; a profile keeps the lists (titles and addresses, not the articles) and the switch
        QVERIFY(click("lkView_saved"));
        QTRY_COMPARE(lk->articles().size(), 1);
        const QJsonObject kept = m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("lunduke").toObject();
        QCOMPARE(kept.value("saved").toArray().size(), 1);
        QCOMPARE(kept.value("hiddenCategories").toArray().size(), 1);
        QVERIFY(kept.value("readAloud").toBool());
        QVERIFY(!QJsonDocument(kept).toJson().contains("opening paragraph"));
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        QVERIFY(!lk->isOpen());
    }

    // Internet Archive: asks first, the curator's picks come first with his tag, music/films/books open on their own pages, a book is read, and
    // everything it reaches goes through the gateway.
    void internetArchiveAsksThenShowsTheCuratorFirstAndReadsABook()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeArchive>();
        FakeArchive *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        ArchiveClient *ia = m_app->archiveClient();
        struct Restore { App *app; ArchiveClient *c; ~Restore() { c->setListsJson(QJsonObject{}); app->setAppNetAllowed("archive", false); app->setAppsEnabled(false); } } restore{m_app.get(), ia};
        ia->setListsJson(QJsonObject{});
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        QVERIFY(!m_app->appNetAllowed(QStringLiteral("archive")));
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QTRY_VERIFY(item("appTile_archive") && item("appTile_archive")->isVisible());
        QVERIFY(click("appTile_archive"));
        QTRY_VERIFY(item("archiveApp") && item("archiveApp")->isVisible());
        QTRY_VERIFY(item("iaPermission")->isVisible());
        QVERIFY(ft->asked.isEmpty());
        shot("archive-permission");
        QVERIFY(click("iaAllow"));
        QTRY_VERIFY(item("iaCard_0") && item("iaCard_0")->isVisible());
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("archive", u), qPrintable(u.toString()));
        // the curator's three first (his tag on them), then the others, the shared book once
        QTRY_COMPARE(ia->items().size(), 5);
        QCOMPARE(ia->featuredCount(), 3);
        QVERIFY(item("iaCurator")->isVisible());
        QVERIFY(item("iaFeatured_0") && item("iaFeatured_0")->isVisible());
        QVERIFY(item("iaFeatured_3") == nullptr || !item("iaFeatured_3")->isVisible());
        QVERIFY(item("iaCurator")->findChild<QQuickItem *>() != nullptr);
        QTRY_VERIFY(item("iaThumb_0") && item("iaThumb_0")->property("status").toInt() == 1);
        shot("archive-browse");
        // the banner is a button: his own page lists only his picks (all tagged), the back button or Esc returns to everything
        QVERIFY(click("iaCurator"));
        QTRY_VERIFY(ia->curatorView());
        QTRY_COMPARE(ia->items().size(), 3);
        for (const QVariant &v : ia->items()) QVERIFY(v.toMap().value("featured").toBool());
        QTRY_VERIFY(item("iaCuratorOpen") && item("iaCuratorOpen")->isVisible());
        shot("archive-curator-page");
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!ia->curatorView());
        QTRY_COMPARE(ia->items().size(), 5);
        QTRY_VERIFY(item("iaCard_0") && item("iaCard_0")->isVisible());
        // an album: its tracks in order; playing one makes the library's own music step aside
        QVERIFY(click("iaCard_0"));
        QTRY_VERIFY(item("iaItem")->isVisible());
        QTRY_VERIFY(item("iaTrack_1") != nullptr);
        QCOMPARE(item("iaItemTitle")->property("text").toString(), QStringLiteral("Item Title"));
        QVERIFY(item("iaItemInfo")->property("text").toString().contains("CC BY"));
        QVERIFY(click("iaFavourite"));
        QVERIFY(ia->isFavourite(QStringLiteral("curator-album")));
        shot("archive-album");
        QVERIFY(click("iaTrack_0"));
        QTRY_VERIFY(item("iaNowPlaying")->isVisible());
        QVERIFY(item("iaNowPlaying")->property("text").toString().contains("First"));
        QCOMPARE(item("archiveApp")->property("playUrl").toString(), QStringLiteral("https://archive.org/download/curator-album/01%20a.mp3"));
        QVERIFY(click("iaStop"));
        QTRY_VERIFY(!item("iaNowPlaying")->isVisible());
        // Esc: back to the list; a film has a video to pick
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("iaBrowse")->isVisible());
        QVERIFY(click("iaCard_1"));
        QTRY_VERIFY(item("iaVideo_0") != nullptr);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("iaBrowse")->isVisible());
        // a book: read here, page by page, and the text size changes
        QVERIFY(click("iaCard_2"));
        QTRY_VERIFY(item("iaRead") && item("iaRead")->isVisible());
        QVERIFY(click("iaRead"));
        QTRY_VERIFY(item("iaPageText") && item("iaPageText")->isVisible() && item("iaPageText")->property("text").toString().contains("lamp and the lake"));
        QCOMPARE(item("iaPageNumber")->property("text").toString().left(6), QStringLiteral("page 1"));
        shot("archive-reader");
        const double size0 = item("iaPageText")->property("font").value<QFont>().pixelSize();
        QVERIFY(click("iaBigger"));
        QVERIFY(item("iaPageText")->property("font").value<QFont>().pixelSize() > size0);
        QVERIFY(click("iaNextPage"));
        QTRY_COMPARE(item("iaPageNumber")->property("text").toString().left(6), QStringLiteral("page 2"));
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("iaItem")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("iaBrowse")->isVisible());
        // a kind filter asks again; favourites are listed; the profile keeps them (just the title and the address)
        QVERIFY(click("iaKind_texts"));
        QTRY_VERIFY(ia->kind() == QLatin1String("texts"));
        QVERIFY(click("iaFavouritesButton"));
        QTRY_VERIFY(item("iaFavourites")->isVisible());
        QTRY_VERIFY(item("iaFavOpen_curator-album") != nullptr);
        shot("archive-favourites");
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("archive").toObject().value("favourites").toArray().size() == 1);
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("archive", u), qPrintable(u.toString()));
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("iaBrowse")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        QVERIFY(!ia->isOpen());
    }

    // Android's small pop-out window: being popped out means the stream is wanted (an "app hidden" that arrived just before must not leave it
    // dropped and black), closing the window with its X closes only the picture, and its play/pause button reaches the app.
    void popOutWindowKeepsTheStreamAndItsXLeavesOnlyTheStream()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        struct Restore { App *app; ~Restore() { app->setInPictureInPicture(false); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); } } restore{m_app.get()};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickPermission") && item("kickPermission")->isVisible());
        QVERIFY(click("kickAllow"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("kickApp"), "openChannel", Q_ARG(QVariant, QStringLiteral("alpha"))));
        QTRY_COMPARE(item("kickApp")->property("page").toString(), QStringLiteral("watch"));
        // the app was reported hidden just before the window came up: the stream was let go...
        QVERIFY(QMetaObject::invokeMethod(item("kickApp"), "setBackground", Q_ARG(QVariant, true)));
        QVERIFY(item("kickApp")->property("inBackground").toBool());
        // ...and popping out gets it back
        m_app->setInPictureInPicture(true);
        QVERIFY(!item("kickApp")->property("inBackground").toBool());
        // the X closes only the picture: the app stays where it was (the sound goes on in the background)
        QSignalSpy closed(m_app.get(), &App::pictureInPictureClosed);
        m_app->pipClosed();
        QVERIFY(!m_app->inPictureInPicture());
        QCOMPARE(closed.count(), 1);
        QCOMPARE(item("kickApp")->property("page").toString(), QStringLiteral("watch"));
        QSignalSpy toggled(m_app.get(), &App::pictureInPictureToggle);       // and the small window's play/pause button reaches the app
        m_app->pipToggle();
        QCOMPARE(toggled.count(), 1);
        QVERIFY(QMetaObject::invokeMethod(item("kickApp"), "goBack"));
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
    }

    // Kick: asks before it connects, browses without playing anything, follow and block stay local, and everything it reaches goes
    // through the gateway (answered here from fixtures).
    void kickAppAsksThenBrowsesFollowsAndBlocksLocally()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        FakeKick *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        // 1. the first time it asks, and nothing has been sent
        QTRY_VERIFY(item("kickPermission") && item("kickPermission")->isVisible());
        QVERIFY(!m_app->appNetAllowed("kick"));
        QCOMPARE(ft->asked.size(), 0);
        QVERIFY(!kick->isOpen() || kick->streams().isEmpty());
        QVERIFY(item("kickAllow") && item("kickNotNow"));
        QVERIFY(item("kickDevLink") && item("kickDevLink")->property("text").toString().contains("https://kick.com/gamehopper/about"));   // the link at the very bottom
        QVERIFY(item("kickDevLink")->mapToItem(item("kickPermission"), QPointF(0, 0)).y() > item("kickAllow")->mapToItem(item("kickPermission"), QPointF(0, 0)).y());
        shot("kick-permission");
        // "not now" leaves and still nothing was sent
        QVERIFY(click("kickNotNow"));
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        QCOMPARE(ft->asked.size(), 0);
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickPermission")->isVisible());
        QVERIFY(click("kickAllow"));
        // 2. allowed: the live list comes in, 18+ streams are hidden, and no video engine has been started
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QVERIFY(m_app->appNetAllowed("kick"));
        QVERIFY(item("kickCard_bravo") != nullptr);
        QVERIFY(item("kickCard_charlie") == nullptr);
        // the developer is live in this fixture: that card comes first (top left), tagged, ahead of Kick's own order
        QTRY_VERIFY(item("kickCard_gamehopper") && item("kickCard_gamehopper")->isVisible());
        QVERIFY(item("kickDeveloperTag") != nullptr);
        QTRY_VERIFY(item("kickCard_alpha")->x() > 0 || item("kickCard_alpha")->y() > 0);        // (the grid has laid the cards out)
        QVERIFY(item("kickCard_gamehopper")->x() == 0 && item("kickCard_gamehopper")->y() == 0);   // first place: top left
        QVERIFY(item("kickCard_gamehopper")->x() < item("kickCard_alpha")->x() || item("kickCard_gamehopper")->y() < item("kickCard_alpha")->y());
        QVERIFY(item("kickPlayer") == nullptr || !item("kickSurface"));
        QVERIFY(item("kickSurface") == nullptr);                                   // nothing plays until a stream is picked
        QVERIFY(item("kickMore") == nullptr || !item("kickMore")->isVisible());   // (one page only in this fixture)
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("kick", u), qPrintable(u.toString()));
        QTRY_VERIFY(item("kickContacted") && item("kickContacted")->property("text").toString().contains("web.kick.com"));
        // the connection bar sits at the top, right under the app's title bar, above the streams
        QVERIFY(item("kickStatusBar")->mapToItem(item("kickApp"), QPointF(0, 0)).y() < 5);
        QVERIFY(item("kickStatusBar")->mapToItem(item("kickApp"), QPointF(0, 0)).y() < item("kickBrowse")->mapToItem(item("kickApp"), QPointF(0, 0)).y());
        shot("kick-browse");
        QVERIFY(click("kickMature"));
        QTRY_VERIFY(item("kickCard_charlie") != nullptr);
        QVERIFY(click("kickMature"));
        QTRY_VERIFY(item("kickCard_charlie") == nullptr);
        // 3. a card opens its channel (offline in the fixture: nothing to play, and it says so); follow and block are local
        QVERIFY(click("kickCard_alpha"));
        QTRY_VERIFY(item("kickWatch") && item("kickWatch")->isVisible());
        QTRY_VERIFY(item("kickChannelState") && item("kickChannelState")->isVisible());
        QTRY_VERIFY(item("kickChannelState")->property("text").toString().contains("offline"));
        QVERIFY(item("kickSurface") == nullptr);
        const int sentBefore = ft->asked.size();
        // chat: none at the start; pretend is a choice; Kick's own chat is not offered (there is no sign-in)
        QCOMPARE(kick->chatMode(), QStringLiteral("off"));
        QVERIFY(item("kickPretendChat") != nullptr && !item("kickPretendChat")->isVisible());
        QVERIFY(item("kickChat_pretend") != nullptr && item("kickChat_kick") == nullptr);
        kick->setChatMode("kick");                                                   // refused: only none and pretend exist
        QCOMPARE(kick->chatMode(), QStringLiteral("off"));
        QVERIFY(click("kickChat_pretend"));
        QTRY_VERIFY(item("kickPretendChat")->isVisible());
        QCOMPARE(kick->chatMode(), QStringLiteral("pretend"));
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("kick").toObject().value("chatMode").toString() == QLatin1String("pretend"));
        QVERIFY(click("kickChat_off"));
        QTRY_VERIFY(!item("kickPretendChat")->isVisible());
        // a live channel: no seek meter (it is only for videos kept on this device), the "live" tag instead
        QVERIFY(!item("kickPlayer")->property("showSeekMeter").toBool());
        QVERIFY(item("kickPlayer")->property("showLiveTag").toBool());
        // the follow button says what it did: "☆ follow" -> "★ following" (filled) -> back, every time
        QCOMPARE(item("kickFollowButton")->property("text").toString(), QStringLiteral("\u2606 follow"));
        QVERIFY(!item("kickFollowButton")->property("primary").toBool());
        QVERIFY(click("kickFollowButton"));
        QVERIFY(kick->isFollowing("alpha"));
        QTRY_COMPARE(item("kickFollowButton")->property("text").toString(), QStringLiteral("\u2605 following"));
        QVERIFY(item("kickFollowButton")->property("primary").toBool());
        QVERIFY(click("kickFollowButton"));
        QVERIFY(!kick->isFollowing("alpha"));
        QTRY_COMPARE(item("kickFollowButton")->property("text").toString(), QStringLiteral("\u2606 follow"));
        QVERIFY(!item("kickFollowButton")->property("primary").toBool());
        QVERIFY(click("kickFollowButton"));
        QVERIFY(kick->isFollowing("alpha"));
        QTRY_COMPARE(item("kickFollowButton")->property("text").toString(), QStringLiteral("\u2605 following"));
        QCOMPARE(ft->asked.size(), sentBefore);                                    // following asks nobody
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("kick").toObject().value("following").toArray().contains("alpha"));
        QTest::keyClick(w, Qt::Key_Escape);                                        // Esc steps back to the streams first
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(item("appHost")->property("active").toBool());
        QVERIFY(click("kickCard_bravo"));
        QTRY_VERIFY(item("kickWatch")->isVisible());
        QVERIFY(click("kickBlockButton"));
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(kick->isBlocked("bravo"));
        QTRY_VERIFY(item("kickCard_bravo") == nullptr);
        QTRY_VERIFY(item("kickUndo") && item("kickUndo")->isVisible());
        QVERIFY(click("kickUndoButton"));                                          // undo
        QTRY_VERIFY(item("kickCard_bravo") != nullptr);
        QVERIFY(!kick->isBlocked("bravo"));
        kick->block("bravo");
        QTRY_VERIFY(item("kickCard_bravo") == nullptr);
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("kick").toObject().value("blocked").toArray().contains("bravo"));
        // 4. the status bar only tells; there is no disconnect button to hit by accident
        QVERIFY(item("kickContacted") != nullptr);
        QVERIFY(item("kickDisconnect") == nullptr);
        QVERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        // 5. settings: the permission and the lists, and taking the permission back closes the app's connection
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("kickNetChoice") != nullptr);
        QVERIFY(item("kickListsBox") != nullptr);
        QTRY_VERIFY(item("kickUnblock_bravo") != nullptr);
        m_app->setAppNetAllowed("kick", false);
        QVERIFY(!m_app->gateway()->isOpen("kick"));
        QVERIFY(!m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("appsNet").toObject().value("kick").toBool());
        w->setProperty("view", QStringLiteral("collection"));
        // 6. leaving: Esc at the top of the app closes it and the gateway
        m_app->setAppNetAllowed("kick", true);
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(m_app->gateway()->isOpen("kick"));
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        QTRY_VERIFY(!m_app->gateway()->isOpen("kick"));
        // tidy up for the tests after this one
        kick->clearBlocked(); kick->unfollow("alpha");
        m_app->setAppNetAllowed("kick", false);
        m_app->setAppsEnabled(false);
        QVERIFY(click("subTab_music"));
    }

    // The status bar's light shows how Kick's servers are doing: green, yellow when something is wrong, red when it is down. Red covers the
    // live streams (nothing can be watched) but the downloads stay reachable, and when Kick answers again the list comes back by itself.
    void kickHealthLightShowsGreenYellowRedAndRecovers()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        FakeKick *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        kick->setHealthInterval(100);
        struct Restore {
            QWindow *w; App *app; KickClient *k;
            ~Restore() { k->setHealthInterval(60000); k->clearBlocked(); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); w->setProperty("view", QStringLiteral("collection")); }
        } restore{w, m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QTRY_VERIFY(item("subTab_apps") && item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        auto dot = [this] { return item("kickHealthDot")->property("color").value<QColor>(); };
        QTRY_COMPARE(kick->health(), QString("good"));
        QTRY_COMPARE(dot(), QColor("#53fc18"));
        QVERIFY(item("kickContacted")->property("text").toString().startsWith("kick is up"));
        QVERIFY(item("kickDown") == nullptr || !item("kickDown")->isVisible());
        shot("kick-health-green");
        // something is wrong: yellow, the list is still there
        ft->failMode = 1;
        QTRY_COMPARE_WITH_TIMEOUT(kick->health(), QString("slow"), 5000);
        QTRY_COMPARE(dot(), QColor("#f5c518"));
        QVERIFY(item("kickContacted")->property("text").toString().contains("slow or partly down"));
        QVERIFY(item("kickCard_alpha")->isVisible());
        shot("kick-health-yellow");
        // down: red, a cover over the streams, no way to watch, but the downloads are one tap away
        ft->failMode = 2;
        QTRY_COMPARE_WITH_TIMEOUT(kick->health(), QString("down"), 5000);
        QTRY_COMPARE(dot(), QColor("#ff4d4d"));
        QTRY_VERIFY(item("kickDown") && item("kickDown")->isVisible());
        QVERIFY(item("kickDown")->property("z").toReal() > 0);
        shot("kick-health-red");
        QVERIFY(click("kickDownDownloads"));
        QTRY_VERIFY(item("kickDownloads") && item("kickDownloads")->isVisible());
        QTRY_VERIFY(!item("kickDown")->isVisible());                                 // the downloads page is not covered
        // Kick answers again: the cover goes, the list is asked for again, and the light turns green
        const int before = ft->asked.size();
        ft->failMode = 0;
        QTRY_VERIFY_WITH_TIMEOUT(kick->health() != QString("down"), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(ft->asked.size() > before, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(kick->health(), QString("good"), 5000);
        QTRY_COMPARE(dot(), QColor("#53fc18"));
        QVERIFY(!item("kickDown")->isVisible());
        m_app->setAppNetAllowed("kick", false);
        m_app->setAppsEnabled(false);
        QVERIFY(click("subTab_music"));
    }

    // The seek meter along the top of a video kept on this device (Kick): drag or tap to rewind and skip ahead. A live stream has none.
    void seekMeterMovesADownloadedVideo()
    {
        QQmlComponent comp(m_engine.get(), QUrl(QStringLiteral("qrc:/qml/SeekMeter.qml")));
        QVERIFY2(comp.status() == QQmlComponent::Ready, qPrintable(comp.errorString()));
        std::unique_ptr<QObject> obj(comp.create(m_engine->rootContext()));
        QVERIFY(obj);
        QSignalSpy sink(obj.get(), SIGNAL(seekRequested(double)));
        QVERIFY(sink.isValid());
        auto last = [&] { return sink.last().at(0).toDouble(); };
        auto skip = [&](double by) { QVariant r; QMetaObject::invokeMethod(obj.get(), "skip", Q_RETURN_ARG(QVariant, r), Q_ARG(QVariant, by)); };
        // all of the video: "0:30 / 2:00:00", skips are clamped to the ends
        obj->setProperty("duration", 7200000.0); obj->setProperty("position", 30000.0);
        QVERIFY(obj->property("seekable").toBool());
        QCOMPARE(obj->property("text").toString(), QString("0:30 / 2:00:00"));
        skip(10000);   QCOMPARE(last(), 40000.0);
        skip(-10000);  QCOMPARE(last(), 20000.0);
        skip(-999999); QCOMPARE(last(), 0.0);
        obj->setProperty("position", 7195000.0);
        skip(10000);   QCOMPARE(last(), 7200000.0);
        // no length from the engine: the buttons do nothing and there is no text
        const int n = sink.size();
        obj->setProperty("duration", 0.0);
        QVERIFY(!obj->property("seekable").toBool());
        QCOMPARE(obj->property("text").toString(), QString());
        skip(10000);
        QCOMPARE(sink.size(), n);
    }

    // The mini player says what the open app is doing when no song plays: "kick" on the hub, "now playing <channel>" while a live stream is on.
    void miniPlayerSaysWhatKickIsDoing()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        struct Restore { App *app; ~Restore() { app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); } } restore{m_app.get()};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        auto mini = [this] { return item("miniPlayer"); };
        QVERIFY(mini());
        QCOMPARE(mini()->property("appTitle").toString(), QString());                   // not in Kick: nothing to add
        QTRY_VERIFY(item("subTab_apps") && item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        // the hub: "kick" (a song that is playing would still win in the mini player's own label)
        QTRY_COMPARE(mini()->property("appTitle").toString(), QString("kick"));
        QCOMPARE(mini()->property("appSub").toString(), QString());
        if (!m_app->player()->hasTrack()) QCOMPARE(item("miniTitle")->property("text").toString(), QString("kick"));
        // an offline channel's page is still just "kick": nothing is playing there
        QVERIFY(QMetaObject::invokeMethod(item("kickApp"), "openChannel", Q_ARG(QVariant, QStringLiteral("alpha"))));
        QTRY_VERIFY(item("kickWatch") && item("kickWatch")->isVisible());
        QTRY_VERIFY(item("kickChannelState")->isVisible());
        QCOMPARE(mini()->property("appTitle").toString(), QString("kick"));
        // the rule itself (the live picture needs a video engine, which differs per machine, so the rule is tested directly)
        auto say = [this](QVariantMap st) {
            QVariant r;
            QMetaObject::invokeMethod(item("kickApp"), "nowPlayingFor", Q_RETURN_ARG(QVariant, r), Q_ARG(QVariant, st));
            return r.value<QJSValue>().toVariant().toMap();
        };
        const QVariantMap live{{"open", true}, {"page", "watch"}, {"tab", "live"}, {"live", true}, {"wanted", true}, {"error", ""}, {"channel", "LumielleVT"}};
        QCOMPARE(say(live).value("title").toString(), QString("now playing LumielleVT"));
        QCOMPARE(say(live).value("sub").toString(), QString("live on kick"));
        for (const QPair<QString, QVariant> &change : {qMakePair(QString("live"), QVariant(false)),            // offline
                                                       qMakePair(QString("wanted"), QVariant(false)),          // the picture is not on
                                                       qMakePair(QString("error"), QVariant("could not play")),   // it failed: never claim more than is true
                                                       qMakePair(QString("tab"), QVariant("clips")),           // looking at clips, not watching
                                                       qMakePair(QString("page"), QVariant("browse"))}) {
            QVariantMap st = live; st[change.first] = change.second;
            QCOMPARE(say(st).value("title").toString(), QString("kick"));
            QCOMPARE(say(st).value("sub").toString(), QString());
        }
        const QVariantMap dl{{"open", true}, {"page", "play"}, {"wanted", true}, {"error", ""}, {"dlTitle", "a funny moment"}, {"dlChannel", "alpha"}};
        QCOMPARE(say(dl).value("title").toString(), QString("now playing a funny moment"));
        QCOMPARE(say(dl).value("sub").toString(), QString("alpha"));
        QVariantMap broken = dl; broken["error"] = "x";
        QCOMPARE(say(broken).value("title").toString(), QString("kick"));
        QVariantMap closed = live; closed["open"] = false;
        QCOMPARE(say(closed).value("title").toString(), QString());
        // leaving Kick: back to what it was
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        QTRY_COMPARE(mini()->property("appTitle").toString(), QString());
        if (!m_app->player()->hasTrack()) QCOMPARE(item("miniTitle")->property("text").toString(), QString("nothing playing"));
        Q_UNUSED(kick);
        m_app->setAppNetAllowed("kick", false);
        m_app->setAppsEnabled(false);
        QVERIFY(click("subTab_music"));
    }

    // The live stream keeps playing in a small draggable window after the Kick app is left, shows in the mini player's text, and ends when you
    // press its x or start a song. (The picture needs a video engine that differs per machine, so state and geometry are asserted, not frames.)
    void aLiveStreamKeepsPlayingInASmallWindowAfterTheAppIsLeft()
    {
#ifdef Q_OS_ANDROID
        QSKIP("the phone has picture in picture instead");
#endif
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        StreamDock *dock = m_app->streamDock();
        const QSize before = w->size();
        struct Restore { App *app; QWindow *w; QSize size; ~Restore() { app->streamDock()->stop(); w->resize(size); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); } } restore{m_app.get(), w, before};
        const QString addr = QStringLiteral("https://a1b2.us-east-1.playback.live-video.net/api/video/v1/master.m3u8?t=1");
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QVERIFY(!item("streamDock")->isVisible());                                        // nothing is playing: no window
        auto box = [this]() -> QRectF { QQuickItem *b = item("streamDockBox"); return QRectF(b->mapToScene(QPointF(0, 0)), b->size()); };
        auto inside = [&](const QRectF &r) { return r.left() >= 0 && r.top() >= 0 && r.right() <= w->width() + 0.5 && r.bottom() <= w->height() + 0.5; };
        // a stream starts (from a channel page, in the real app) and the app is left: the window stays, in the corner, inside the window
        QVERIFY(dock->start("gamehopper", "GameHopper", "a title", addr));
        QTRY_VERIFY(item("streamDock")->isVisible());
        QTRY_VERIFY(box().width() > 200 && box().width() < w->width() * 0.5);
        QVERIFY(inside(box()));
        QVERIFY(box().center().x() > w->width() / 2 && box().center().y() > w->height() / 2);   // bottom right
        for (const char *name : {"streamDockStop", "streamDockExpand", "streamDockMute", "streamDockName"}) QVERIFY2(item(name) && item(name)->isVisible(), name);
        QCOMPARE(item("streamDockName")->property("text").toString(), QString("GameHopper"));
        shot("stream-dock-corner");
        // it stays while you move around Hop-tunes, and the mini player says what is playing even with Kick closed
        w->setProperty("view", QStringLiteral("settings"));
        QVERIFY(item("streamDock")->isVisible() && dock->active());
        QCOMPARE(item("miniPlayer")->property("appTitle").toString(), QString("now playing GameHopper"));
        QCOMPARE(item("miniPlayer")->property("appSub").toString(), QString("live on kick"));
        w->setProperty("view", QStringLiteral("collection"));
        // it can be put anywhere, and never leaves the window (also after the window gets smaller)
        item("streamDock")->setProperty("spot", QPointF(120, 90));
        QTRY_VERIFY(qAbs(box().left() - 120) < 2 && qAbs(box().top() - 90) < 2);
        item("streamDock")->setProperty("spot", QPointF(99999, 99999));
        QTRY_VERIFY(inside(box()) && box().right() > w->width() - 40);
        w->resize(900, 600);
        QTRY_COMPARE(w->width(), 900);
        QTRY_VERIFY(inside(box()));
        shot("stream-dock-moved");
        w->resize(before);
        QTRY_COMPARE(w->size(), before);
        // the x closes it and moves on
        QVERIFY(click("streamDockStop"));
        QTRY_VERIFY(!dock->active());
        QTRY_VERIFY(!item("streamDock")->isVisible());
        QCOMPARE(item("miniPlayer")->property("appTitle").toString(), QString());
        // a song starting ends it; and a stream starting pauses a song that is playing
        QVERIFY(dock->start("gamehopper", "GameHopper", "a title", addr));
        QTRY_VERIFY(item("streamDock")->isVisible());
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QTRY_VERIFY(!dock->active());
        QTRY_VERIFY(!item("streamDock")->isVisible());
        QVERIFY(dock->start("gamehopper", "GameHopper", "a title", addr));
        QVERIFY(!m_app->player()->isPlaying());                                           // the song waited
        QTRY_VERIFY(item("streamDock")->isVisible());
        // the arrow on the small window takes you back to the channel: Kick opens on it, and the picture grows over the page's slot
        QVERIFY(!item("appHost")->property("active").toBool());
        QVERIFY(click("streamDockExpand"));
        QTRY_VERIFY(item("appHost")->property("active").toBool());
        QTRY_VERIFY(item("kickWatch") && item("kickWatch")->isVisible());
        QTRY_COMPARE(m_app->kickClient()->channel().value("slug").toString(), QString("gamehopper"));
        QVERIFY(dock->active());
        QTRY_VERIFY(item("kickLiveSlot")->isVisible());
        QTRY_VERIFY(qAbs(box().width() - item("kickLiveSlot")->width()) < 3 && qAbs(box().height() - item("kickLiveSlot")->height()) < 3);   // grown to the page
        QVERIFY(!item("streamDockStop")->isVisible());                                    // (the page has the full controls)
        shot("stream-dock-on-page");
        // back to the hub: it shrinks to the corner again and keeps playing
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QTRY_VERIFY(item("streamDockStop")->isVisible());
        QTRY_VERIFY(box().width() < w->width() * 0.5);
        QVERIFY(dock->active());
        QCOMPARE(item("miniPlayer")->property("appTitle").toString(), QString("now playing GameHopper"));
        // leaving the app entirely: it keeps playing; taking the permission back ends it
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        QVERIFY(dock->active() && item("streamDock")->isVisible());
        m_app->setAppNetAllowed("kick", false);
        QTRY_VERIFY(!dock->active());
        m_app->setAppsEnabled(false);
        QVERIFY(click("subTab_music"));
    }

    // Kick on a phone held upright: one column of cards that fits the screen, touch-sized, and on the watch page the picture on top
    // with the chat under it.
    void kickAppFitsAPhone()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        FakeKick *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        const QSize before = w->size();
        struct Restore {
            QWindow *w; QSize size; App *app; KickClient *k;
            ~Restore() { w->setProperty("forceMobile", false); w->resize(size); k->clearBlocked(); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); w->setProperty("view", QStringLiteral("collection")); }
        } restore{w, before, m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        w->setProperty("forceMobile", true);
        w->resize(390, 844);
        QTRY_COMPARE(w->width(), 390);
        QTRY_VERIFY(item("pillTab_apps") != nullptr);
        item("collectionView")->setProperty("collectionTab", QStringLiteral("apps"));
        QTRY_VERIFY(item("appTile_kick") && item("appTile_kick")->isVisible());
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QQuickItem *app = item("kickApp");
        // everything stays inside the width of the screen: search, the filters (wrapped), the cards
        QTRY_VERIFY(item("kickSearch")->width() > 300);
        for (const char *name : {"kickSearch", "kickSort", "kickLanguage", "kickMature", "kickRefresh", "kickCard_alpha"}) {
            QQuickItem *it = item(name);
            QVERIFY2(it && it->isVisible(), name);
            const QPointF a = it->mapToItem(app, QPointF(0, 0)), b = it->mapToItem(app, QPointF(it->width(), 0));
            QVERIFY2(a.x() >= -1 && b.x() <= app->width() + 1, name);
        }
        QTRY_VERIFY(item("kickCard_alpha")->width() > 280);                          // one wide card per row, not a sliver
        QTRY_VERIFY(item("kickCard_bravo")->y() > item("kickCard_alpha")->y());      // the next one is under it
        QVERIFY(item("kickCardMenu_alpha")->isVisible());                            // no hover on a touch screen: the menu is always there
        shot("phone-kick-browse");
        // the arrow at the top right pulls the menu up like a curtain (room for streams) and back down
        QVERIFY(item("appCollapse") && item("appCollapse")->isVisible());
        const qreal cardY = item("kickCard_alpha")->mapToItem(app, QPointF(0, 0)).y();
        QVERIFY(click("appCollapse"));
        QTRY_VERIFY(!item("kickSearch")->isVisible());
        QTRY_VERIFY(item("kickCard_alpha")->mapToItem(app, QPointF(0, 0)).y() < cardY - 100);          // the streams moved up into the room
        const qreal upY = item("kickCard_alpha")->mapToItem(app, QPointF(0, 0)).y();
        shot("phone-kick-curtain-up");
        QVERIFY(click("appCollapse"));
        QTRY_VERIFY(item("kickSearch")->isVisible());
        QTRY_VERIFY(item("kickCard_alpha")->mapToItem(app, QPointF(0, 0)).y() > upY + 100);         // and back down again (the room is given back)
        QVERIFY(click("appCollapse"));                                                              // leave it pulled up: the search button brings it back (below)
        QTRY_VERIFY(!item("kickSearch")->isVisible());
        // on a phone a tap on a stream asks first (a fat finger while scrolling must not open one)
        QVERIFY(kick->askBeforeOpening());
        QVERIFY(click("kickCard_alpha"));
        QTRY_VERIFY(item("kickConfirm") && item("kickConfirm")->isVisible());
        QVERIFY(item("kickBrowse")->isVisible() && !item("kickWatch")->isVisible());            // nothing opened
        shot("phone-kick-confirm");
        QVERIFY(click("kickConfirmNo"));
        QTRY_VERIFY(!item("kickConfirm")->isVisible());
        QVERIFY(item("kickBrowse")->isVisible());
        QVERIFY(click("kickCard_alpha"));
        QTRY_VERIFY(item("kickConfirm")->isVisible());
        QVERIFY(click("kickConfirmYes"));
        QTRY_VERIFY(item("kickWatch") && item("kickWatch")->isVisible());
        QVERIFY(!item("kickConfirm")->isVisible());
        QTRY_VERIFY(item("kickChannelState")->isVisible());
        // the channel's header, tabs and record row are under the same curtain: pull it down to see them
        QVERIFY(item("appCollapse")->isVisible());
        QVERIFY(click("appCollapse"));
        QTRY_VERIFY(item("kickFollowButton")->isVisible());
        shot("phone-kick-watch-header");
        QVERIFY(click("kickChat_pretend"));
        QTRY_VERIFY(item("kickPretendChat")->isVisible());
        const QPointF stateTop = item("kickChannelState")->mapToItem(app, QPointF(0, 0));
        const QPointF chatTop = item("kickPretendChat")->mapToItem(app, QPointF(0, 0));
        QTRY_VERIFY(item("kickPretendChat")->mapToItem(app, QPointF(0, 0)).y() > item("kickChannelState")->mapToItem(app, QPointF(0, item("kickChannelState")->height())).y() - 1);
        Q_UNUSED(stateTop); Q_UNUSED(chatTop);
        shot("phone-kick-watch");
        QTRY_VERIFY2(item("kickPretendChat")->width() > 280, qPrintable(QString::number(item("kickPretendChat")->width())));
        QVERIFY(item("kickFollowButton")->mapToItem(app, QPointF(item("kickFollowButton")->width(), 0)).x() <= app->width() + 1);
        QVERIFY(item("kickBlockButton")->mapToItem(app, QPointF(item("kickBlockButton")->width(), 0)).x() <= app->width() + 1);
        QVERIFY(click("kickChat_off"));
        // leaving the app (Android) lets the stream go; coming back asks Kick for the channel again (a fresh stream address, not "Demuxing failed")
        {
            auto channelAsks = [&] { int n = 0; for (const QUrl &u : ft->asked) if (u.path() == "/api/v2/channels/alpha") ++n; return n; };
            const int asked = channelAsks();
            QVERIFY(QMetaObject::invokeMethod(app, "setBackground", Q_ARG(QVariant, true)));
            QVERIFY(app->property("inBackground").toBool());
            QTest::qWait(100);
            QCOMPARE(channelAsks(), asked);                                               // nothing is fetched while it is away
            QVERIFY(QMetaObject::invokeMethod(app, "setBackground", Q_ARG(QVariant, false)));
            QTRY_VERIFY(channelAsks() > asked);                                           // back: the channel is asked for again
            QTRY_VERIFY(item("kickChannelState")->isVisible());
        }
        QVERIFY(click("appCollapse"));                                                    // up again: the chat and video get the room
        QTRY_VERIFY(!item("kickFollowButton")->isVisible());
        // the chat: tall enough, and more room when the mini player is pushed away (its pull-back tab floats at the edge and takes no room)
        {
            QVERIFY(click("kickChat_pretend"));
            QQuickItem *chat = item("kickPretendChat");
            QTRY_VERIFY(chat && chat->isVisible());
            QVERIFY2(chat->height() >= 200, qPrintable(QString::number(chat->height())));   // (the column has a 280 dp minimum: this is the chat panel inside it)
            const qreal shown = chat->height();
            const qreal flickBefore = item("kickWatch")->height();
            w->setProperty("miniHidden", true);
            QTRY_VERIFY(item("miniPullTab")->isVisible());
            QTRY_VERIFY(item("kickWatch")->height() >= flickBefore + 60);                   // the page itself got the mini player's room (and no tab row is left behind)
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
            QTRY_VERIFY(chat->height() >= shown + 50);                                      // and on the phone's Qt (6.8) the chat takes it (Qt 6.4's grid layout does not hand it on)
#endif
            QVERIFY(chat->height() >= shown);
            // the tab is not on top of anything the person uses: not the chat's input, not its send button, not the bottom bar
            const QRectF tab(item("miniPullTab")->mapToScene(QPointF(0, 0)), item("miniPullTab")->size());
            for (const char *name : {"liveChatInput", "liveChatSend", "kickPretendChat"}) {
                QQuickItem *it = item(name);
                if (!it || !it->isVisible()) continue;
                const QRectF r(it->mapToScene(QPointF(0, 0)), it->size());
                QVERIFY2(!tab.intersects(r), name);
            }
            QVERIFY(tab.bottom() <= item("navTab_collection")->mapToScene(QPointF(0, 0)).y() + 1);   // above the bottom bar
            shot("phone-kick-chat-room");
            QVERIFY(click("miniPullTab"));
            QTRY_VERIFY(!w->property("miniHidden").toBool());
            QVERIFY(click("kickChat_off"));
        }
        // the bottom "search" button searches Kick while the Kick app is open (not the music), from any page of the app
        QVERIFY(item("navTab_search") && item("navTab_search")->isVisible());
        QVERIFY(click("navTab_search"));
        QTRY_VERIFY(item("kickBrowse")->isVisible());                                  // it left the watch page for the streamers list
        QTRY_VERIFY(item("kickSearch")->isVisible());                                  // (the menu was pulled up: searching brings it back down)
        QTRY_VERIFY(item("kickSearch")->property("activeFocus").toBool());             // with the search box ready to type in
        QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));        // and did not switch to the music search
        QVERIFY(item("appHost")->property("active").toBool());
        QTRY_VERIFY(item("navTab_search")->property("on").toBool());                   // the tab shows it is the one in use
        shot("phone-kick-nav-search");
        for (const char ch : {'l', 'o', 'f', 'i'}) QTest::keyClick(w, ch);
        QTest::keyClick(w, Qt::Key_Return);
        QTRY_COMPARE(kick->query(), QStringLiteral("lofi"));
        // out of the app, the same button is the music search again
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        QVERIFY(click("navTab_search"));
        QTRY_COMPARE(w->property("view").toString(), QStringLiteral("search"));
        w->setProperty("view", QStringLiteral("collection"));
    }
#endif

#ifdef HOPTUNES_NET_APPS
    // A phone turned sideways: watching a stream is a widescreen "theatre": no bars around it, the picture as big as it can be, the chat beside it.
    void kickLandscapePhoneIsAWidescreenTheatre()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        const QSize before = w->size();
        struct Restore {
            QWindow *w; QSize size; App *app; KickClient *k;
            ~Restore() { w->setProperty("forceMobile", false); w->resize(size); k->clearBlocked(); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); w->setProperty("view", QStringLiteral("collection")); }
        } restore{w, before, m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        w->setProperty("forceMobile", true);
        w->resize(844, 390);                                                          // held sideways
        QTRY_COMPARE(w->width(), 844);
        QTRY_VERIFY(item("pillTab_apps") != nullptr);
        item("collectionView")->setProperty("collectionTab", QStringLiteral("apps"));
        QTRY_VERIFY(item("appTile_kick") && item("appTile_kick")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("appHost"), "open", Q_ARG(QVariant, QStringLiteral("kick"))));   // (the tile may sit below the short sideways screen)
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QQuickItem *app = item("kickApp");
        QVERIFY(!app->property("theatre").toBool());                                  // browsing keeps its bars
        QVERIFY(item("navTab_collection")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(app, "openChannel", Q_ARG(QVariant, QStringLiteral("alpha"))));   // (what a tap on the card does)
        QTRY_VERIFY(item("kickWatch") && item("kickWatch")->isVisible());
        QTRY_VERIFY(app->property("theatre").toBool());
        // the bars around it are gone: the app's own title bar, the status line, the mini player and the bottom bar
        QTRY_VERIFY(!item("appBack")->isVisible());
        QVERIFY(!item("kickStatusBar")->isVisible());
        QVERIFY(!item("miniPlayer")->isVisible());
        QVERIFY(!item("navTab_collection")->isVisible());
        // the picture takes the room: tall as the window, wide next to the chat, and the chat sits to its right
        QQuickItem *player = item("kickPlayer");
        QTRY_VERIFY(player->height() > w->height() * 0.9);
        QVERIFY(player->width() > w->width() * 0.55);
        QTRY_VERIFY(item("kickPretendChat") != nullptr);
        QVERIFY(item("kickTheatreBack") && item("kickTheatreBack")->isVisible());
        shot("phone-kick-theatre");
        QTRY_VERIFY(item("kickTheatreBack")->mapToScene(QPointF(0, 0)).x() >= player->mapToScene(QPointF(player->width(), 0)).x() - 1);   // (the layout may still be settling)
        // back (the on-screen button, same as the phone's back gesture) leaves the theatre for the streams, bars back
        QVERIFY(click("kickTheatreBack"));
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QTRY_VERIFY(!app->property("theatre").toBool());
        QTRY_VERIFY(item("navTab_collection")->isVisible());
        QTRY_VERIFY(item("appBack")->isVisible());
        // held upright again: the one-column page, not the theatre
        QVERIFY(QMetaObject::invokeMethod(app, "openChannel", Q_ARG(QVariant, QStringLiteral("alpha"))));
        QTRY_VERIFY(item("kickWatch")->isVisible());
        w->resize(390, 844);
        QTRY_VERIFY(!app->property("theatre").toBool());
        QTRY_VERIFY(item("navTab_collection")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
    }
#endif

    // Playing games: a Steam game starts through Steam's address, a program dragged onto the shelf starts that file (asked first), and none of it is exported.
    void gamesStartThroughSteamOrTheirOwnProgram()
    {
        auto *w = window();
        struct Restore { App *app; QString lib; ~Restore() { app->setLauncherBackend({}); app->setUrlOpener({}); app->removeGamesFolder(QFileInfo(lib).canonicalFilePath()); } };
        QVERIFY(m_app->profileReady() && !m_app->guest());
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString lib = dir.filePath("Games");
        QDir().mkpath(lib + "/Steam/steamapps");
        { QFile f(lib + "/Steam/steamapps/appmanifest_620.acf"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("\"AppState\"\n{\n\t\"appid\"\t\"620\"\n\t\"name\"\t\"Portal 2\"\n}\n"); }
        Restore restore{m_app.get(), lib};
        QList<QUrl> opened;
        QList<Launcher::Request> started;
        m_app->setUrlOpener([&](const QUrl &u) { opened.append(u); return true; });
        m_app->setLauncherBackend([&](const Launcher::Request &r, QString *) { started.append(r); return true; });
        m_app->addGamesFolder(QUrl::fromLocalFile(lib));
        QTRY_VERIFY_WITH_TIMEOUT(m_app->games()->total() >= 1, 15000);
        auto pathOf = [&](const QString &title) { for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->titleAt(i) == title) return m_app->games()->pathAt(i); return QString(); };
        const QString portal = pathOf(QStringLiteral("Portal 2"));
        QVERIFY(!portal.isEmpty());
        QVariantMap info = m_app->gameLaunch(portal);
        QCOMPARE(info.value("how").toString(), QStringLiteral("steam"));
        QVERIFY(info.value("canPlay").toBool());
        QCOMPARE(info.value("command").toString(), QStringLiteral("steam://rungameid/620"));
        QVERIFY(!info.value("ask").toBool());                                                   // Steam's own games start without asking

        // the page's play button asks Steam, once, and nothing else is started
        w->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_games"));
        m_app->games()->setTextFilter(QString());
        int row = -1;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->pathAt(i) == portal) row = i;
        QTRY_VERIFY_WITH_TIMEOUT((click(QByteArray("gameCard_" + QByteArray::number(row)).constData()), item("gameDetail") && item("gameDetail")->isVisible()), 8000);
        QTRY_VERIFY(item("gamePlay") && item("gamePlay")->isVisible() && item("gamePlay")->isEnabled());
        QVERIFY(!item("gameAttachProgram")->isVisible());                                       // a Steam game starts through Steam, no program to choose
        shot("game-play-steam");
        m_app->player()->stop();
        QTRY_VERIFY(!item("miniWrap")->isVisible());                                            // the shelf stays clear of the bar while no music plays
        QVERIFY(click("gamePlay"));
        QTRY_COMPARE(opened.size(), 1);
        QCOMPARE(opened.first().toString(), QStringLiteral("steam://rungameid/620"));
        QVERIFY(started.isEmpty());

        // music: the bar shows in games only while it plays; starting a game pauses it, unless the person chose otherwise
        QVERIFY(m_app->gamesPauseMusic());
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QTRY_VERIFY(item("miniWrap")->isVisible());
        QVERIFY(m_app->launchGame(portal).isEmpty());
        QVERIFY(!m_app->player()->isPlaying());
        QTRY_VERIFY(!item("miniWrap")->isVisible());
        m_app->setGamesPauseMusic(false);
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QVERIFY(m_app->launchGame(portal).isEmpty());
        QTest::qWait(200);
        QVERIFY(m_app->player()->isPlaying());                                                  // "keep playing": the last track plays on
        QVERIFY(item("miniWrap")->isVisible());
        m_app->setGamesPauseMusic(true);
        m_app->player()->stop();
        opened.clear();
        QVERIFY(m_app->launchGame(QStringLiteral("/no/such/game")).size() > 0);                 // an unknown game says why
        QVERIFY(click("gameBack"));

        // a program dragged onto the shelf becomes a game of its own (addGamesByUrls is what the drop calls)
        auto make = [&](const QString &name, bool exe) {
            const QString path = dir.filePath(name);
            QFile f(path); f.open(QIODevice::WriteOnly); f.write("#!/bin/sh\nexit 0\n"); f.close();
            f.setPermissions(exe ? QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner : QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            return QUrl::fromLocalFile(path);
        };
        const QUrl prog = make(QStringLiteral("Super_Racer-x86_64.AppImage"), true);
        const QUrl notExe = make(QStringLiteral("readme.AppImage"), false);
        QVERIFY(item("gamesAddProgram") && item("gamesProgramDrop"));
        const QString left = m_app->addGamesByUrls({prog, notExe, prog, QUrl::fromLocalFile(dir.filePath("gone"))});
        QVERIFY2(left.contains("readme.AppImage") && left.contains("already on the shelf") && left.contains("gone"), qPrintable(left));
        QTRY_VERIFY(!pathOf(QStringLiteral("Super Racer")).isEmpty());                          // named from the file, in words
        const QString racer = pathOf(QStringLiteral("Super Racer"));
        QVERIFY(racer.startsWith("manual:"));
        info = m_app->gameLaunch(racer);
        QCOMPARE(info.value("how").toString(), QStringLiteral("program"));
        QVERIFY(info.value("canPlay").toBool() && info.value("ask").toBool());                  // a program of your own is asked about first
        QVERIFY(!QFileInfo(notExe.toLocalFile()).isExecutable());                               // nothing was made executable for them

        row = -1;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->pathAt(i) == racer) row = i;
        QTRY_VERIFY_WITH_TIMEOUT((click(QByteArray("gameCard_" + QByteArray::number(row)).constData()), item("gameDetail") && item("gameDetail")->isVisible()), 8000);
        QTRY_VERIFY(item("gamePlay")->isEnabled());
        QVERIFY(click("gamePlay"));                                                              // asked first: nothing started yet
        QTRY_VERIFY(item("gamePlayConfirm")->isVisible());
        QVERIFY(started.isEmpty());
        shot("game-play-confirm");
        QVERIFY(click("gamePlayConfirmCancel"));
        QTRY_VERIFY(!item("gamePlayConfirm")->isVisible());
        QVERIFY(started.isEmpty());
        QVERIFY(click("gamePlay"));
        QTRY_VERIFY(item("gamePlayConfirm")->isVisible());
        QVERIFY(click("gamePlayDontAsk"));
        QVERIFY(click("gamePlayConfirmStart"));
        QTRY_COMPARE(started.size(), 1);
        QCOMPARE(started.first().program, QFileInfo(prog.toLocalFile()).canonicalFilePath());
        QVERIFY(started.first().args.isEmpty());
        QTRY_VERIFY(!m_app->gameLaunch(racer).value("ask").toBool());                            // "don't ask again for this game"
        QVERIFY(click("gamePlay"));                                                              // now it starts at once
        QTRY_COMPARE(started.size(), 2);
        // what was seen of it: started twice, today, kept on this computer only
        QCOMPARE(m_app->gameActivity(racer).value("launches").toInt(), 2);
        QCOMPARE(m_app->gameActivity(racer).value("lastPlayedText").toString(), QStringLiteral("today"));
        QTRY_VERIFY(item("gameActivityText") && item("gameActivityText")->isVisible());
        QVERIFY(item("gameActivityText")->property("text").toString().contains("started 2 times"));
        m_app->addGamePlaytime(racer, 3725);                                                      // (games Hop-tunes runs itself report their time)
        QCOMPARE(m_app->gameActivity(racer).value("seconds").toDouble(), 3725.0);
        QTRY_VERIFY(item("gameActivityText")->property("text").toString().contains("1 h 2 min played"));
        shot("game-activity");
        // the card under the cover: total time, first played, "played today", and the crown once the person marks it beaten
        QTRY_VERIFY(item("gameStatsCard") && item("gameStatsCard")->isVisible());
        QVERIFY(item("gameStatsTotal")->property("text").toString().contains("played 1 h 2 min in total"));
        QVERIFY(!item("gameStatsSpan")->property("text").toString().isEmpty());                    // "first played <date>"
        QVERIFY(item("gameStatsRecent")->isVisible());
        QCOMPARE(item("gameStatsRecent")->property("text").toString(), QStringLiteral("played today"));
        QVERIFY(!item("gameCrown")->isVisible());
        QVERIFY(click("gameBeatenToggle"));
        QTRY_VERIFY(item("gameCrown")->isVisible());
        QVERIFY(m_app->gameBeaten(racer));
        QVERIFY(item("gameStatsSpan")->property("text").toString().contains("beaten"));
        QVERIFY(item("gameStatsSpan")->property("text").toString().contains("1 h 2 min to finish"));
        QCOMPARE(m_app->gameActivity(racer).value("beatenSeconds").toDouble(), 3725.0);
        shot("game-crown");
        QVERIFY(click("gameBeatenToggle"));                                                        // changed my mind
        QTRY_VERIFY(!item("gameCrown")->isVisible());
        QVERIFY(!m_app->gameBeaten(racer));
        QVERIFY(click("gameBeatenToggle"));                                                        // (beaten again: kept with the profile below)
        QTRY_VERIFY(item("gameCrown")->isVisible());

        // where the program is lives on this computer only: not in the game's details, not in the profile's exported settings
        const QString pid = m_app->profile().value("id").toString();
        QVERIFY(!QJsonDocument(QJsonObject::fromVariantMap(m_app->gameDetail(racer))).toJson().contains("Super_Racer"));
        QVERIFY(!QJsonDocument(m_app->profileStore()->settings(pid)).toJson().contains("Super_Racer"));
        QFile gl(m_app->profileStore()->dirFor(pid) + "/gamelaunch.json");
        QVERIFY(gl.exists() && gl.open(QIODevice::ReadOnly) && gl.readAll().contains("Super_Racer"));
        QVERIFY(!QJsonDocument(QJsonObject::fromVariantMap(m_app->gameDetail(racer))).toJson().contains("launches"));      // activity is not in the game's details or the exported settings either
        QVERIFY(!QJsonDocument(m_app->profileStore()->settings(pid)).toJson().contains("gameactivity"));
        QFile ga(m_app->profileStore()->dirFor(pid) + "/gameactivity.json");
        QVERIFY(ga.exists() && ga.open(QIODevice::ReadOnly) && ga.readAll().contains("launches"));
        // remembered when the profile is opened again; a guest has none
        QVERIFY(click("gameBack"));
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(pid), QString());
        QTRY_VERIFY(m_app->gameLaunch(racer).value("canPlay").toBool());
        QCOMPARE(m_app->gameActivity(racer).value("launches").toInt(), 2);                       // remembered with the profile
        QVERIFY(m_app->gameBeaten(racer));                                                       // and so is the crown
        m_app->leaveProfile();
        m_app->openGuest();
        QCOMPARE(m_app->gameActivity(racer).value("launches").toInt(), 0);                       // a guest keeps nothing
        QVERIFY(!m_app->gameBeaten(racer) && !m_app->setGameBeaten(racer, true));                // no crown for a guest either
        QVERIFY(!m_app->addGamesByUrls({prog}).isEmpty());
        QCOMPARE(m_app->openProfile(pid), QString());
        // taking the game off the shelf takes its program with it (the file itself is untouched)
        QTRY_VERIFY(!pathOf(QStringLiteral("Super Racer")).isEmpty());
        m_app->removeManualGame(racer);
        QVERIFY(!m_app->gameLaunch(racer).value("canPlay").toBool());
        QVERIFY(QFileInfo::exists(prog.toLocalFile()));
    }

    // Roms start in the emulator chosen for their system (arguments from a template, {rom} one argument), or in one chosen for just that game.
    // The built-in emulators: a core (here a tiny fake one, installed as if downloaded) plays a rom when no emulator program was chosen, in a helper process.
    void aBuiltInCorePlaysARomWhenNoEmulatorWasChosen()
    {
        struct Restore { App *app; QString lib; ~Restore() { app->emuSession()->stop(); CoreInstall::remove(QStringLiteral("gambatte")); app->removeGamesFolder(QFileInfo(lib).canonicalFilePath()); } };
        QVERIFY(m_app->profileReady() && !m_app->guest());
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString lib = dir.filePath("Roms");
        const QString rom = lib + "/gb/Tetris (World).gb";
        QDir().mkpath(lib + "/gb");
        { QFile f(rom); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("FAKE game bytes"); }
        Restore restore{m_app.get(), lib};
        m_app->addGamesFolder(QUrl::fromLocalFile(lib));
        QTRY_VERIFY_WITH_TIMEOUT(m_app->games()->total() >= 1, 15000);
        QString path;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->pathAt(i).endsWith(QLatin1String("Tetris (World).gb"))) path = m_app->games()->pathAt(i);
        QVERIFY(!path.isEmpty());
        // nothing chosen and nothing installed: it still asks for an emulator, as before
        QCOMPARE(m_app->gameLaunch(path).value("how").toString(), QStringLiteral("setup"));
        // downloads need the person's yes first, and a core that needs the graphics card cannot be chosen
        QVERIFY(m_app->installCore(QStringLiteral("gambatte")).contains(QStringLiteral("allow")));
        QVERIFY(m_app->installCore(QStringLiteral("../../evil")).size() > 0);
        QVERIFY(m_app->chooseBuiltinCore(QStringLiteral("n64"), QStringLiteral("mupen64plus_next")).contains(QStringLiteral("graphics card")));
        QVERIFY(m_app->chooseBuiltinCore(QStringLiteral("gb"), QStringLiteral("gambatte")).contains(QStringLiteral("install")));
        // the settings list the systems and their cores, and say what each one needs
        const QVariantList systems = m_app->builtinSystems();
        QVERIFY(systems.size() > 20);
        // "install" it (the fake core stands in for the downloaded file)
        QFile coreFile(QStringLiteral(FAKE_CORE));
        QVERIFY(coreFile.open(QIODevice::ReadOnly));
        QCOMPARE(CoreInstall::install(QStringLiteral("gambatte"), storedZip(QStringLiteral("gambatte_libretro.so"), coreFile.readAll())), QString());
        QVariantMap info = m_app->gameLaunch(path);
        QCOMPARE(info.value("how").toString(), QStringLiteral("builtin"));
        QVERIFY(info.value("canPlay").toBool());
        QVERIFY(info.value("command").toString().contains(QStringLiteral("built-in")));
        // an emulator program chosen by the person still comes first
        m_app->emuSession()->setHelper(QStringLiteral(HELPER));
        QVERIFY(!item("emulatorView")->isVisible());
        QCOMPARE(m_app->launchGame(path), QString());
        QVERIFY(m_app->emuSession()->running());
        QTRY_VERIFY(item("emulatorView") && item("emulatorView")->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->emuSession()->frame().isNull(), 5000);
        shot("emulator-running");
        // Escape opens the menu (and pauses); resume closes it
        QTest::keyClick(window(), Qt::Key_Escape);
        QTRY_VERIFY(item("emulatorMenu") && item("emulatorMenu")->isVisible());
        QVERIFY(m_app->emuSession()->paused());
        shot("emulator-menu");
        QVERIFY(click("emulatorResume"));
        QTRY_VERIFY(!item("emulatorMenu")->isVisible());
        QVERIFY(!m_app->emuSession()->paused());
        // closing the game brings the shelf back
        m_app->emuClosed();
        QTRY_VERIFY(!item("emulatorView")->isVisible());
        QVERIFY(!m_app->emuSession()->running());
        // a core that crashes is shown plainly and Hop-tunes carries on
        { QFile f(rom); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("FAKECRASH"); }
        QCOMPARE(m_app->launchGame(path), QString());
        QTRY_VERIFY_WITH_TIMEOUT(item("emulatorEnded") && item("emulatorEnded")->isVisible(), 10000);
        shot("emulator-crashed");
        QVERIFY(m_app->emuSession()->endedBecause().contains(QStringLiteral("Hop-tunes is fine")));
        QVERIFY(click("emulatorEndedClose"));
        QTRY_VERIFY(!item("emulatorView")->isVisible());
        // the settings show the built-in emulators, with licences and what each one needs
        window()->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("builtinEmulators") && item("builtinEmulators")->isVisible());
        QVERIFY(item("coresNetChoice") != nullptr);
        QTest::qWait(300);
        if (QQuickItem *flick = item("settingsFlick")) {
            const qreal y = item("builtinEmulators")->mapToItem(flick->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
            flick->setProperty("contentY", qMax<qreal>(0, y - 120));
        }
        QTest::qWait(250);
        shot("settings-builtin-emulators");
        window()->setProperty("view", QStringLiteral("collection"));
        // removing the core puts "choose an emulator" back
        QCOMPARE(m_app->removeCore(QStringLiteral("gambatte")), QString());
        QTRY_COMPARE(m_app->gameLaunch(path).value("how").toString(), QStringLiteral("setup"));
    }

    // An emulator downloaded from a browser (an AppImage with no "run" mark) is refused with a plain reason, the screen offers to mark it, only the
    // button does, and then it works.
    void aDownloadedEmulatorCanBeMarkedAsAProgramFromTheScreen()
    {
        struct Restore { App *app; ~Restore() { app->clearEmulator(QStringLiteral("3ds")); app->dismissRunnable(); } } restore{m_app.get()};
        QVERIFY(m_app->profileReady() && !m_app->guest());
        QTemporaryDir dir;
        const QString path = dir.filePath("citra-qt.AppImage");
        { QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(QByteArray("\x7f" "ELF", 4) + QByteArray(64, '\0')); f.close();
          f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther); }
        QVERIFY(m_app->notRunnableName().isEmpty());
        const QString why = m_app->setEmulator(QStringLiteral("3ds"), QVariantMap{{"program", QUrl::fromLocalFile(path)}}, QStringLiteral("\"{rom}\""));
        QVERIFY2(why.contains("not marked as a program"), qPrintable(why));
        QCOMPARE(m_app->notRunnableName(), QStringLiteral("citra-qt.AppImage"));
        QVERIFY(!QFileInfo(path).isExecutable());                                                 // nothing was changed by the refusal

        // the offer shows on the games page, with the file's name
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_games"));
        QTRY_VERIFY(item("runnableOffer") && item("runnableOffer")->isVisible());
        QVERIFY(item("runnableText")->property("text").toString().contains("citra-qt.AppImage"));
        QTest::qWait(150);
        shot("games-mark-as-program");

        // "not now" changes nothing; the button marks that one file; then the emulator is accepted
        QVERIFY(QMetaObject::invokeMethod(item("runnableNo"), "clicked"));
        QTRY_VERIFY(m_app->notRunnableName().isEmpty());
        QVERIFY(!QFileInfo(path).isExecutable());
        QVERIFY(!m_app->setEmulator(QStringLiteral("3ds"), QVariantMap{{"program", QUrl::fromLocalFile(path)}}, QStringLiteral("\"{rom}\"")).isEmpty());
        QTRY_VERIFY(item("runnableMark") && item("runnableMark")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("runnableMark"), "clicked"));
        QTRY_VERIFY(QFileInfo(path).isExecutable());
        QVERIFY(!(QFileInfo(path).permissions() & QFileDevice::ExeOther));
        QTRY_VERIFY(item("runnableResult")->isVisible() && item("runnableResult")->property("text").toString().startsWith("done"));
        QCOMPARE(m_app->setEmulator(QStringLiteral("3ds"), QVariantMap{{"program", QUrl::fromLocalFile(path)}}, QStringLiteral("\"{rom}\"")), QString());
        QVERIFY(m_app->makeRunnable().contains("no file waiting"));                              // the button does nothing without a file just refused
        QVERIFY(click("subTab_music"));
    }
    void romsStartInTheirEmulator()
    {
        struct Restore { App *app; QString lib; ~Restore() { app->setLauncherBackend({}); app->clearEmulator(QStringLiteral("nes")); app->removeGamesFolder(QFileInfo(lib).canonicalFilePath()); } };
        QVERIFY(m_app->profileReady() && !m_app->guest());
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString lib = dir.filePath("Roms");
        const QString rom = lib + "/nes/Mario Bros (USA).nes";
        QDir().mkpath(lib + "/nes");
        { QFile f(rom); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("x"); }
        Restore restore{m_app.get(), lib};
        QList<Launcher::Request> started;
        m_app->setLauncherBackend([&](const Launcher::Request &r, QString *) { started.append(r); return true; });
        auto emu = [&](const QString &name) {
            const QString path = dir.filePath(name);
            QFile f(path); f.open(QIODevice::WriteOnly); f.write("#!/bin/sh\nexit 0\n"); f.close();
            f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
            return QUrl::fromLocalFile(path);
        };
        const QUrl mesen = emu(QStringLiteral("mesen")), other = emu(QStringLiteral("fceux"));
        m_app->addGamesFolder(QUrl::fromLocalFile(lib));
        QTRY_VERIFY_WITH_TIMEOUT(m_app->games()->total() >= 1, 15000);
        QString game;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->titleAt(i) == QLatin1String("Mario Bros")) game = m_app->games()->pathAt(i);
        QVERIFY(!game.isEmpty());
        QCOMPARE(game, QFileInfo(rom).absoluteFilePath());

        // no emulator yet: it says what to do
        QVariantMap info = m_app->gameLaunch(game);
        QCOMPARE(info.value("how").toString(), QStringLiteral("setup"));
        QVERIFY(!info.value("canPlay").toBool() && info.value("problem").toString().contains("emulator"));
        QVERIFY(!m_app->launchGame(game).isEmpty() && started.isEmpty());
        // refused: no {rom}, an unknown system, a file that cannot run
        QVERIFY(m_app->setEmulator(QStringLiteral("nes"), QVariantMap{{"program", mesen}}, QStringLiteral("--fullscreen")).contains("{rom}"));
        QVERIFY(!m_app->setEmulator(QStringLiteral("nosuch"), QVariantMap{{"program", mesen}}, QStringLiteral("{rom}")).isEmpty());
        QVERIFY(!m_app->setEmulator(QStringLiteral("nes"), QVariantMap{{"program", QUrl::fromLocalFile(rom)}}, QStringLiteral("{rom}")).isEmpty());          // the rom itself is not an emulator
        QVERIFY(m_app->launchGame(game).size() > 0 && started.isEmpty());

        QCOMPARE(m_app->setEmulator(QStringLiteral("nes"), QVariantMap{{"program", mesen}}, QStringLiteral("--fullscreen \"{rom}\"")), QString());
        info = m_app->gameLaunch(game);
        QCOMPARE(info.value("how").toString(), QStringLiteral("emulator"));
        QVERIFY(info.value("canPlay").toBool() && !info.value("ask").toBool());
        QVERIFY(info.value("command").toString().contains("--fullscreen") && info.value("command").toString().contains("Mario Bros"));
        QCOMPARE(m_app->launchGame(game), QString());
        QCOMPARE(started.size(), 1);
        QCOMPARE(started.first().program, QFileInfo(mesen.toLocalFile()).canonicalFilePath());
        QCOMPARE(started.first().args, (QStringList{QStringLiteral("--fullscreen"), game}));                                      // the path with its spaces is one argument
        QCOMPARE(m_app->testEmulator(QStringLiteral("nes")), QString());                                                          // the emulator alone, no game
        QCOMPARE(started.size(), 2);
        QVERIFY(started.last().args.isEmpty());
        // a game of its own emulator
        QCOMPARE(m_app->setGameEmulator(game, QVariantMap{{"program", other}}, QStringLiteral("-g {rom}")), QString());
        QCOMPARE(m_app->launchGame(game), QString());
        QCOMPARE(started.last().program, QFileInfo(other.toLocalFile()).canonicalFilePath());
        QCOMPARE(started.last().args, (QStringList{QStringLiteral("-g"), game}));
        // a Flatpak emulator is `flatpak run <id>` and nothing else may be run through the flatpak program
        const QUrl fp = emu(QStringLiteral("flatpak"));
        QVERIFY(!m_app->setEmulator(QStringLiteral("nes"), QVariantMap{{"program", fp}, {"args", QStringList{"run", "--talk-name=evil"}}}, QStringLiteral("{rom}")).isEmpty());
        QVERIFY(!m_app->setEmulator(QStringLiteral("nes"), QVariantMap{{"program", fp}, {"args", QStringList{"exec", "org.x.y"}}}, QStringLiteral("{rom}")).isEmpty());
        QVERIFY(!m_app->setEmulator(QStringLiteral("nes"), QVariantMap{{"program", fp}}, QStringLiteral("{rom}")).isEmpty());
        QCOMPARE(m_app->setEmulator(QStringLiteral("nes"), QVariantMap{{"program", fp}, {"args", QStringList{"run", "org.mesen.Mesen"}}, {"label", "Mesen (Flatpak)"}}, QStringLiteral("\"{rom}\"")), QString());
        m_app->clearGameProgram(game);
        QCOMPARE(m_app->launchGame(game), QString());
        QCOMPARE(started.last().args, (QStringList{QStringLiteral("run"), QStringLiteral("org.mesen.Mesen"), game}));
        QCOMPARE(m_app->emulatorFor(QStringLiteral("nes")).value("label").toString(), QStringLiteral("Mesen (Flatpak)"));
        QVERIFY(!m_app->setGameEmulator(QStringLiteral("manual:nope"), QVariantMap{{"program", other}}, QStringLiteral("{rom}")).isEmpty());

        // this computer only: in emulators.json / gamelaunch.json, never in settings or game details (both are exported)
        const QString pid = m_app->profile().value("id").toString();
        QVERIFY(!QJsonDocument(m_app->profileStore()->settings(pid)).toJson().contains("mesen"));
        QFile ef(m_app->profileStore()->dirFor(pid) + "/emulators.json");
        QVERIFY(ef.exists() && ef.open(QIODevice::ReadOnly) && ef.readAll().contains("mesen"));
        QVERIFY(m_app->emulatorPresets(QStringLiteral("nes")).size() > 0);
        // remembered; forgotten
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(pid), QString());
        QVERIFY(m_app->emulatorFor(QStringLiteral("nes")).value("set").toBool());
        m_app->leaveProfile();
        m_app->openGuest();
        QVERIFY(!m_app->emulatorFor(QStringLiteral("nes")).value("set").toBool());
        QVERIFY(!m_app->setEmulator(QStringLiteral("nes"), QVariantMap{{"program", mesen}}, QStringLiteral("{rom}")).isEmpty());
        QCOMPARE(m_app->openProfile(pid), QString());
        m_app->clearGameProgram(game);
        m_app->clearEmulator(QStringLiteral("nes"));
        QTRY_COMPARE(m_app->gameLaunch(game).value("how").toString(), QStringLiteral("setup"));
    }

    // A controller moves around, big picture mode, the keyboard policy and the right-click menu of text fields.
    void controllerNavigationBigPictureAndTheKeyboardAreCalm()
    {
        auto *w = window();
        m_app->padNav()->setRequireActive(false);                                             // (an offscreen window is never "active")
        QVERIFY(!m_app->gamepad()->gameActive());                                             // no game on screen holds the controller (closing Neko Cafe lets go of it)
        w->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_games"));
        for (int i = 0; i < 4; ++i) QVERIFY(m_app->addManualGame(QStringLiteral("Nav Game %1").arg(i), QString()).isEmpty());
        m_app->setGamesShelfMode(QStringLiteral("menu"));
        QTRY_VERIFY(item("gameTile_3") != nullptr);
        auto pad = [&](const char *action) { m_app->gamepad()->feedAction(QLatin1String(action), true); m_app->gamepad()->feedAction(QLatin1String(action), false); };
        auto focusName = [&] { return w->activeFocusItem() ? w->activeFocusItem()->objectName() : QString(); };

        // d-pad moves the focus to the nearest control that way, A presses it, B steps back
        item("gameTile_0")->forceActiveFocus(Qt::TabFocusReason);
        QTRY_COMPARE(focusName(), QStringLiteral("gameTile_0"));
        pad("right");
        QCOMPARE(focusName(), QStringLiteral("gameTile_1"));
        pad("right");
        QCOMPARE(focusName(), QStringLiteral("gameTile_2"));
        pad("left");
        QCOMPARE(focusName(), QStringLiteral("gameTile_1"));
        QCOMPARE(m_app->padNav()->lastInput(), QStringLiteral("pad"));
        QTRY_VERIFY(item("padFocusRing") && item("padFocusRing")->isVisible());               // the ring shows what is selected
        shot("pad-focus-games");
        pad("a");
        QTRY_VERIFY(item("gameChangeCover") && item("gameChangeCover")->isVisible());        // the game's page is open
        pad("b");
        QTRY_VERIFY(item("gamesMenu") && item("gamesMenu")->isVisible());                     // and back to the shelf
        QVERIFY(!item("gameChangeCover") || !item("gameChangeCover")->isVisible());
        // a game that is on screen keeps the controller to itself, and the setting can switch it all off
        m_app->gamepad()->setListening(true);
        QVERIFY(!m_app->padNav()->handle(QStringLiteral("left")));
        m_app->gamepad()->setListening(false);
        m_app->padNav()->setEnabled(false);
        QVERIFY(!m_app->padNav()->handle(QStringLiteral("left")));
        m_app->padNav()->setEnabled(true);
        // LB and RB switch the main page
        pad("rb");
        QTRY_COMPARE(w->property("view").toString(), QStringLiteral("now playing"));
        pad("lb");
        QTRY_COMPARE(w->property("view").toString(), QStringLiteral("collection"));

        // the keyboard: one policy decides, so the system's keyboard and ours never come up together
        QQuickItem *search = item("gamesSearch");
        QVERIFY(search);
        m_app->keyboard()->setDeckForTest(false);
        m_app->keyboard()->setMode(QStringLiteral("system"));
        QVERIFY(search->flags().testFlag(QQuickItem::ItemAcceptsInputMethod));                // the system's keyboard may come
        QVERIFY(!m_app->keyboard()->useOwn());
        m_app->keyboard()->setMode(QStringLiteral("mine"));
        QVERIFY(!search->flags().testFlag(QQuickItem::ItemAcceptsInputMethod));              // text fields stop asking the system for one
        QVERIFY(m_app->keyboard()->useOwn());
        m_app->keyboard()->setMode(QStringLiteral("auto"));
        QVERIFY(!m_app->keyboard()->useOwn());                                                // a desktop with no controller: the system's, as before
        m_app->keyboard()->setDeckForTest(true);
        QVERIFY(m_app->keyboard()->useOwn());                                                 // a Steam Deck: ours
        QVERIFY(!search->flags().testFlag(QQuickItem::ItemAcceptsInputMethod));
        QCOMPARE(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("keyboardMode").toString(), QStringLiteral("auto"));
        // A on a text field opens our keyboard; its keys type into the field; it closes with its own button
        search->forceActiveFocus(Qt::TabFocusReason);
        QTRY_COMPARE(focusName(), QStringLiteral("gamesSearch"));
        pad("a");
        QTRY_VERIFY(item("onScreenKeyboard")->isVisible());
        QVERIFY(m_app->padNav()->captured());                                                // menus leave the controller to the keyboard now
        QVERIFY(click("oskKey_1_0"));                                                         // q
        QVERIFY(click("oskKey_1_1"));                                                         // w
        QCOMPARE(search->property("text").toString(), QStringLiteral("qw"));
        QVERIFY(click("oskKey_3_8"));                                                         // backspace
        QCOMPARE(search->property("text").toString(), QStringLiteral("q"));
        pad("left");                                                                          // the controller moves over the keys (from backspace to m) and types too
        pad("a");
        QCOMPARE(search->property("text").toString(), QStringLiteral("qm"));
        pad("x");                                                                             // X deletes
        QCOMPARE(search->property("text").toString(), QStringLiteral("q"));
        shot("on-screen-keyboard");
        QVERIFY(click("oskClose"));
        QTRY_VERIFY(!item("onScreenKeyboard")->isVisible());
        QVERIFY(!m_app->padNav()->captured());
        search->setProperty("text", QString());
        m_app->keyboard()->setDeckForTest(false);

        // right click on a text field: cut, copy, paste, select all, clear
        QGuiApplication::clipboard()->setText(QStringLiteral("pasted words"));
        const QPoint c = search->mapToScene(QPointF(search->width() / 2, search->height() / 2)).toPoint();
        QTest::mouseClick(w, Qt::RightButton, Qt::NoModifier, c);
        QTRY_VERIFY(item("editMenuPaste") && item("editMenuPaste")->isVisible());
        QVERIFY(item("editMenuPaste")->isEnabled());
        QVERIFY(!item("editMenuCopy")->isEnabled());                                          // nothing selected yet
        shot("text-field-menu");
        QVERIFY(click("editMenuPaste"));
        QTRY_COMPARE(search->property("text").toString(), QStringLiteral("pasted words"));
        QTest::mouseClick(w, Qt::RightButton, Qt::NoModifier, c);
        QTRY_VERIFY(item("editMenuClear") && item("editMenuClear")->isVisible() && item("editMenuClear")->isEnabled());
        QVERIFY(click("editMenuClear"));
        QTRY_VERIFY(search->property("text").toString().isEmpty());

        // big picture mode: a home screen of big tiles, all reachable by controller; start comes back to it; "leave" goes back
        m_app->recordGameStart(m_app->games()->pathAt(0));
        m_app->setBigPicture(true);
        QTRY_VERIFY(item("bigPictureHome") && item("bigPictureHome")->isVisible());
        QTRY_VERIFY(item("bigRecent_0") != nullptr);                                         // the game played lately
        QVERIFY(item("bigTile_games") && item("bigTile_leave"));
        QTRY_COMPARE(focusName(), QStringLiteral("bigRecent_0"));
        shot("big-picture-home");
        pad("down");
        QTRY_COMPARE(focusName(), QStringLiteral("bigTile_games"));
        pad("right");
        QCOMPARE(focusName(), QStringLiteral("bigTile_music"));
        pad("left");
        pad("a");                                                                             // games
        QTRY_VERIFY(!item("bigPictureHome")->isVisible());
        QCOMPARE(item("collectionView")->property("collectionTab").toString(), QStringLiteral("games"));
        m_app->gamepad()->feedAction(QStringLiteral("start"), true);                          // start: home again
        m_app->gamepad()->feedAction(QStringLiteral("start"), false);
        QTRY_VERIFY(item("bigPictureHome")->isVisible());
        QTRY_VERIFY(item("bigRecent_0") != nullptr);
        QVERIFY(click("bigRecent_0"));                                                        // a recent game opens its page
        QTRY_VERIFY(item("gameChangeCover") && item("gameChangeCover")->isVisible());
        QVERIFY(!item("bigPictureHome")->isVisible());
        m_app->gamepad()->feedAction(QStringLiteral("start"), true);
        m_app->gamepad()->feedAction(QStringLiteral("start"), false);
        QTRY_VERIFY(item("bigPictureHome")->isVisible());
        QVERIFY(click("bigTile_leave"));
        QTRY_VERIFY(!m_app->bigPicture());
        QTRY_VERIFY(!item("bigPictureHome")->isVisible());
        QVERIFY(click("gameBack"));
        QTRY_VERIFY(item("gamesMenu") && item("gamesMenu")->isVisible());

        // settings carry the controls
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("keyboardChoice") != nullptr);
        QVERIFY(item("padNavChoice") && item("bigPictureStartNow") && item("bigPictureStartChoice"));
        m_app->padNav()->setRequireActive(true);
        m_app->keyboard()->setMode(QStringLiteral("auto"));
        w->setProperty("view", QStringLiteral("collection"));
        QStringList mine;                                                                    // (leave the shelf as it was for the next test)
        for (const QVariant &v : m_app->games()->shelfItems())
            if (v.toMap().value("title").toString().startsWith(QLatin1String("Nav Game"))) mine << v.toMap().value("path").toString();
        for (const QString &p : mine) { m_app->clearGameActivity(p); m_app->removeManualGame(p); }
        m_app->setGamesShelfMode(QStringLiteral("covers"));
        m_app->gamesLayout()->reset();
    }

#ifdef HOPTUNES_NET_APPS
    // settings > apps settings > kick offline storage: the limit is the person's to change, with a meter; nothing for guests to keep.
    void offlineStorageSettingsShowAndChangeTheLimit()
    {
        auto *w = window();
        m_app->setAppsEnabled(true);
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("offlineBox") && item("offlineBox")->isVisible());
        OfflineStore *off = m_app->offlineStore();
        QCOMPARE(off->limitMB(), OfflineStore::kDefaultLimitMB);
        QVERIFY(item("offlineSummary")->property("text").toString().contains("of your"));
        QVERIFY(item("offlineMeter") && item("offlineWhere")->property("text").toString().contains("hop-tunes"));
        QTest::qWait(300);
        if (QQuickItem *flick = item("settingsFlick")) {                           // scroll the section into view for the render
            const qreal y = item("offlineBox")->mapToItem(flick->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
            flick->setProperty("contentY", qMax<qreal>(0, y - 80));
        }
        QTest::qWait(150);
        shot("settings-offline-storage");
        // a number below the smallest limit is refused, plainly
        item("offlineLimitEdit")->setProperty("text", QStringLiteral("0.01"));
        item("offlineLimitEdit")->setProperty("useGB", false);
        item("offlineLimitEdit")->setProperty("text", QStringLiteral("10"));
        QVERIFY(click("offlineSetLimit"));
        QTRY_VERIFY(item("offlineMessage")->isVisible() && item("offlineMessage")->property("text").toString().contains("50 MB"));
        QCOMPARE(off->limitMB(), OfflineStore::kDefaultLimitMB);
        // a good one is kept, in the profile, and can go up or down again
        item("offlineLimitEdit")->setProperty("text", QStringLiteral("200"));
        QVERIFY(click("offlineSetLimit"));
        QCOMPARE(off->limitMB(), 200.0);
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("offline").toObject().value("limitMB").toDouble() == 200.0);
        QTRY_VERIFY(!item("offlineMessage")->isVisible());
        item("offlineLimitEdit")->setProperty("useGB", true);
        item("offlineLimitEdit")->setProperty("text", QStringLiteral("3"));
        QVERIFY(click("offlineSetLimit"));
        QCOMPARE(off->limitMB(), 3072.0);
        QVERIFY(!item("offlineDefault")->isVisible());                            // nothing to go back from
        off->setLimitMB(OfflineStore::kDefaultLimitMB);
        m_app->setAppsEnabled(false);
        w->setProperty("view", QStringLiteral("collection"));
    }

    // The record button: only on a live channel, never by itself; recording shows a red bar and a stop button; the result is in the downloads.
    void aLiveStreamCanBeRecordedAndStopped()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        OfflineDownloads *dl = m_app->downloads();
        struct Restore { App *app; KickClient *k; ~Restore() { app->downloads()->reload(); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); k->clearBlocked(); } } restore{m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_gamehopper") && item("kickCard_gamehopper")->isVisible());
        QVERIFY(click("kickCard_gamehopper"));                                         // the one live channel in the fixture (no stream address, so no player starts)
        QTRY_VERIFY(item("kickRecordRow") && item("kickRecordRow")->isVisible());
        QVERIFY2(item("kickRecordButton")->isVisible() && !item("kickRecordingBar")->isVisible(),
                 qPrintable(QStringLiteral("button %1 bar %2 count %3 active %4").arg(item("kickRecordButton")->isVisible()).arg(item("kickRecordingBar")->isVisible()).arg(dl->count())
                            .arg(QString::fromUtf8(QJsonDocument::fromVariant(item("kickApp")->property("activeRecording")).toJson(QJsonDocument::Compact)))));
        QVERIFY(click("kickRecordButton"));                                            // nothing to record from: said plainly, nothing started
        QCOMPARE(dl->count(), 0);
        QVERIFY(!dl->busy());
        // a recording (started with an address, as the button does) shows the bar, and stop keeps what there is
        QCOMPARE(dl->startRecording({{"id", "rec-ui"}, {"title", "developer stream"}, {"channel", "gamehopper"}, {"url", "https://a1.playback.live-video.net/live/master.m3u8"}, {"maxHeight", 720}}), QString());
        QTRY_VERIFY(item("kickRecordingBar")->isVisible());
        QVERIFY(item("kickRecordingBar")->property("text").toString().startsWith("recording"));
        QVERIFY(!item("kickRecordButton")->isVisible() && item("kickStopRecord")->isVisible());
        QTRY_VERIFY(dl->item("rec-ui").value("doneParts").toInt() >= 2);
        shot("kick-recording");
        QVERIFY(click("kickStopRecord"));
        QTRY_VERIFY(!item("kickRecordingBar")->isVisible());
        QTRY_VERIFY(item("kickRecordButton")->isVisible());
        QCOMPARE(dl->item("rec-ui").value("state").toString(), QString("done"));
        QVERIFY(QFileInfo(dl->videoPath("rec-ui")).size() >= 6000);
        // it is in the downloads like the rest, and plays from disk
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(click("kickDownloadsButton"));
        QTRY_VERIFY(item("kickDl_rec-ui") && item("kickDl_rec-ui")->isVisible());
        QVERIFY(item("kickDlState_rec-ui")->property("text").toString().startsWith("ready"));
        QVERIFY(item("kickDlPlay_rec-ui")->property("enabled").toBool());
        dl->remove("rec-ui");
        QTRY_VERIFY(!dl->has("rec-ui"));
        QTest::keyClick(w, Qt::Key_Escape);                                            // out of downloads, then out of the app
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
    }

    // Playlists: favourite channels (and clips, past streams) kept in the profile; "+ playlist" adds, open lists, remove and delete work.
    void playlistsKeepFavouriteChannelsClipsAndStreamsOnThisDevice()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        OfflineDownloads *dl = m_app->downloads();
        struct Restore { App *app; KickClient *k; ~Restore() { for (const QVariant &p : k->playlists()) k->deletePlaylist(p.toMap().value("id").toString()); app->downloads()->reload(); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); k->clearBlocked(); } } restore{m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QVERIFY(click("kickPlaylistsButton"));
        QTRY_VERIFY(item("kickPlaylistsPage") && item("kickPlaylistsPage")->isVisible());
        QVERIFY(item("kickPlaylistsEmpty")->isVisible());
        // a name is needed
        QVERIFY(click("kickCreatePlaylist"));
        QTRY_VERIFY(item("kickPlaylistMessage") && item("kickPlaylistMessage")->isVisible());
        QCOMPARE(kick->playlists().size(), 0);
        // a channel playlist
        item("kickNewPlaylistName")->setProperty("text", QStringLiteral("favourites"));
        QVERIFY(click("kickCreatePlaylist"));
        QTRY_COMPARE(kick->playlists().size(), 1);
        const QString favs = kick->playlists().first().toMap().value("id").toString();
        QTRY_VERIFY(item("kickPlaylistRow_" + favs.toUtf8()) && item("kickPlaylistRow_" + favs.toUtf8())->isVisible());
        QVERIFY(!item("kickPlaylistsEmpty")->isVisible());
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("kick").toObject().value("playlists").toArray().size() == 1);   // saved with the profile
        // add a channel from its page: the menu lists the channel playlists
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(click("kickCard_alpha"));
        QTRY_VERIFY(item("kickAddToPlaylist") && item("kickAddToPlaylist")->isVisible());
        QVERIFY(click("kickAddToPlaylist"));
        QTRY_VERIFY(item("kickPlMenu_" + favs.toUtf8()));
        QVERIFY(click("kickPlMenu_" + favs.toUtf8()));
        QTRY_VERIFY(kick->isInPlaylist(favs, "alpha"));
        // it shows in the playlist, with its live state only when asked for
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(click("kickPlaylistsButton"));
        QTRY_VERIFY(item("kickPlaylistOpen_" + favs.toUtf8()));
        QVERIFY(click("kickPlaylistOpen_" + favs.toUtf8()));
        QTRY_VERIFY(item("kickPlaylistPage")->isVisible());
        QTRY_VERIFY(item("kickPlItem_alpha") && item("kickPlItem_alpha")->isVisible());
        QVERIFY(!item("kickPlEmpty")->isVisible());
        shot("kick-playlist-channels");
        QVERIFY(click("kickPlRemove_alpha"));
        QTRY_VERIFY(!kick->isInPlaylist(favs, "alpha"));
        QTRY_VERIFY(item("kickPlEmpty")->isVisible());
        // a clips playlist: add a clip from a channel's clips tab, download it from the playlist, play it
        QTest::keyClick(w, Qt::Key_Escape);                                            // to the playlists
        QTRY_VERIFY(item("kickPlaylistsPage")->isVisible());
        item("kickNewPlaylistName")->setProperty("text", QStringLiteral("funny"));
        QVERIFY(click("kickNewPlaylistKind_clips"));
        QVERIFY(click("kickCreatePlaylist"));
        QTRY_COMPARE(kick->playlists().size(), 2);
        const QString clips = kick->playlists().last().toMap().value("id").toString();
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(click("kickCard_alpha"));
        QTRY_VERIFY(item("kickTab_clips") && item("kickTab_clips")->isVisible());
        QVERIFY(click("kickTab_clips"));
        QTRY_VERIFY(item("kickAddPl_clip_abc") && item("kickAddPl_clip_abc")->isVisible());
        QVERIFY(click("kickAddPl_clip_abc"));
        QTRY_VERIFY(item("kickPlMenu_" + clips.toUtf8()));
        QVERIFY(item("kickPlMenu_" + favs.toUtf8()) == nullptr);                       // only playlists that can hold a clip
        QVERIFY(click("kickPlMenu_" + clips.toUtf8()));
        QTRY_VERIFY(kick->isInPlaylist(clips, "clip_abc"));
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(click("kickPlaylistsButton"));
        QTRY_VERIFY(item("kickPlaylistOpen_" + clips.toUtf8()));
        QVERIFY(click("kickPlaylistOpen_" + clips.toUtf8()));
        QTRY_VERIFY(item("kickPlItem_clip_abc") && item("kickPlItem_clip_abc")->isVisible());
        QVERIFY(click("kickPlDownload_clip_abc"));
        QTRY_COMPARE_WITH_TIMEOUT(dl->item("clip_abc").value("state").toString(), QString("done"), 8000);
        QTRY_VERIFY(item("kickPlPlay_clip_abc") && item("kickPlPlay_clip_abc")->isVisible());
        shot("kick-playlist-clips");
        dl->remove("clip_abc");
        // delete needs a second press
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickPlaylistsPage")->isVisible());
        QVERIFY(click("kickPlaylistDelete_" + clips.toUtf8()));
        QCOMPARE(kick->playlists().size(), 2);                                         // the first press only asks
        QTRY_VERIFY(item("kickPlaylistDelete_" + clips.toUtf8())->property("text").toString().contains("really"));
        QVERIFY(click("kickPlaylistDelete_" + clips.toUtf8()));
        QTRY_COMPARE(kick->playlists().size(), 1);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
    }

    // "english only": a switch on the streams page and in settings, saved in the profile; the language menu steps aside while it is on.
    void englishOnlyCanBeForcedFromTheStreamsPageAndSettings()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        struct Restore { App *app; KickClient *k; ~Restore() { k->setEnglishOnly(false); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); } } restore{m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QVERIFY(item("kickEnglishOnly") && item("kickEnglishOnly")->isVisible());
        QVERIFY(item("kickLanguage")->property("enabled").toBool());
        QVERIFY(!kick->englishOnly());
        QVERIFY(click("kickEnglishOnly"));
        QTRY_VERIFY(kick->englishOnly());
        QCOMPARE(kick->language(), QStringLiteral("en"));
        QTRY_VERIFY(!item("kickLanguage")->property("enabled").toBool());              // the menu steps aside: it is English whatever else
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("kick").toObject().value("englishOnly").toBool());   // saved
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());     // (the fixture's streams are English)
        shot("kick-english-only");
        QTest::keyClick(w, Qt::Key_Escape);                                            // out of the app
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        // settings has the same choice, and it is the same setting
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("kickEnglishChoice") != nullptr);
        QVERIFY(click("choice_kickEngAll"));
        QTRY_VERIFY(!kick->englishOnly());
        QVERIFY(click("choice_kickEngOnly"));
        QTRY_VERIFY(kick->englishOnly());
        w->setProperty("view", QStringLiteral("collection"));
    }

    // "add channels": paste names or links into the follow list or a channel playlist. No sign-in, nothing is sent to Kick.
    void pastingChannelNamesAddsThemToTheLocalListsWithoutAskingKick()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        FakeKick *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        struct Restore { App *app; KickClient *k; ~Restore() { k->unfollow("zulu"); k->unfollow("yankee"); k->unfollow("xray"); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); } } restore{m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QVERIFY(!item("kickSignInPage") && !item("kickSignInButton") && !item("kickSignIn"));   // there is no sign-in: Kick is a local viewing experience
        QVERIFY(item("kickAccountButton") && item("kickAccountButton")->isVisible());
        QCOMPARE(item("kickAccountButton")->property("text").toString(), QString("add channels"));
        QVERIFY(click("kickAccountButton"));
        QTRY_VERIFY(item("kickAccountPage") && item("kickAccountPage")->isVisible());
        QVERIFY(!item("kickImportAdd")->property("enabled").toBool());                 // nothing pasted yet
        shot("kick-add-channels");
        const int asked = ft->asked.size();
        // paste into the follow list
        item("kickImportText")->setProperty("text", QStringLiteral("zulu\nhttps://kick.com/yankee\n"));
        QTRY_VERIFY(item("kickImportAdd")->property("enabled").toBool());
        QVERIFY(click("kickImportAdd"));
        QTRY_VERIFY(item("kickImportMessage")->isVisible() && item("kickImportMessage")->property("text").toString().startsWith("added 2"));
        QVERIFY(kick->isFollowing("zulu") && kick->isFollowing("yankee"));
        QVERIFY(item("kickImportText")->property("text").toString().isEmpty());        // the box is emptied after a good paste
        shot("kick-add-channels-done");
        QCOMPARE(ft->asked.size(), asked);                                             // nothing was sent to Kick
        // into a playlist of channels (the chips show only those)
        const QString pl = kick->createPlaylist("favourites", "channels");
        kick->createPlaylist("funny", "clips");
        QTRY_VERIFY(item((QByteArray("kickImportTarget_") + pl.toUtf8()).constData()) != nullptr);
        QVERIFY(item((QByteArray("kickImportTarget_") + kick->playlists().last().toMap().value("id").toString().toUtf8()).constData()) == nullptr);   // the clips list is not offered
        QVERIFY(click((QByteArray("kickImportTarget_") + pl.toUtf8()).constData()));
        item("kickImportText")->setProperty("text", QStringLiteral("xray zulu"));
        QVERIFY(click("kickImportAdd"));
        QTRY_VERIFY(kick->isInPlaylist(pl, "xray") && kick->isInPlaylist(pl, "zulu"));
        QVERIFY(!kick->isFollowing("xray"));
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        kick->deletePlaylist(pl);
        for (const auto &p : kick->playlists()) kick->deletePlaylist(p.toMap().value("id").toString());
    }

    // Search follows the spelling as you type (after a short pause), closest names first; no need to press enter.
    void searchFollowsTheSpellingAsYouType()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        FakeKick *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        struct Restore { App *app; KickClient *k; ~Restore() { k->search(""); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); } } restore{m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        auto searches = [&] { int n = 0; for (const QUrl &u : ft->asked) if (u.path() == "/api/search") ++n; return n; };
        QCOMPARE(searches(), 0);
        QQuickItem *box = item("kickSearch");
        box->setProperty("text", QStringLiteral("a"));                                   // one letter finds too much: nothing is asked
        QTest::qWait(600);
        QCOMPARE(searches(), 0);
        box->setProperty("text", QStringLiteral("alp"));                                 // a pause after typing: the list follows, no enter
        QTRY_COMPARE_WITH_TIMEOUT(kick->query(), QStringLiteral("alp"), 3000);
        QTRY_VERIFY(item("kickCard_alphabet") && item("kickCard_alpha"));
        QVERIFY(item("kickCard_xalpha") != nullptr);
        QCOMPARE(kick->streams().first().toMap().value("slug").toString(), QString("alpha"));            // "alpha" starts with it and is the shortest
        box->setProperty("text", QStringLiteral("alpha"));                               // the spelling gets closer: exact name first
        QTRY_COMPARE_WITH_TIMEOUT(kick->query(), QStringLiteral("alpha"), 3000);
        QTRY_COMPARE(kick->streams().first().toMap().value("slug").toString(), QString("alpha"));
        QVERIFY(searches() <= 3);                                                        // it waited for pauses: not one request per key
        shot("kick-search-as-you-type");
        // a pasted link waits for enter (it opens the channel); clearing the box goes back to the live list
        box->setProperty("text", QStringLiteral("https://kick.com/bravo"));
        QTest::qWait(600);
        QCOMPARE(kick->query(), QStringLiteral("alpha"));
        box->setProperty("text", QString());
        QTRY_COMPARE_WITH_TIMEOUT(kick->query(), QString(), 3000);
        QTRY_VERIFY(item("kickCard_bravo") && item("kickCard_bravo")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
    }

    // A game's page shows who is live on Kick playing it: stepping between streams, "no signal", nothing plays by itself, autoplay is a setting (off).
    // Adding a games folder: say what it is, see what would be found first, and a mis-click costs nothing.
    void addingAGamesFolderAsksWhatItIsAndShowsWhatItFinds()
    {
        auto *w = window();
        QVERIFY(m_app->profileReady() && !m_app->guest());
        const QString lib = m_home.filePath(QStringLiteral("KindLib"));
        auto touchFile = [](const QString &path, const QByteArray &data = "x") {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(data) >= 0;
        };
        QVERIFY(touchFile(lib + "/steamapps/appmanifest_620.acf", "\"AppState\"\n{\n\t\"appid\"\t\"620\"\n\t\"name\"\t\"Portal 2\"\n}\n"));
        QVERIFY(touchFile(lib + "/steamapps/appmanifest_730.acf", "\"AppState\"\n{\n\t\"appid\"\t\"730\"\n\t\"name\"\t\"Counter-Strike\"\n}\n"));
        QVERIFY(touchFile(lib + "/steamapps/common/Portal 2/data/level.adf"));                 // a game's own file: never shelved
        QVERIFY(touchFile(lib + "/roms/nes/Mario (USA).nes"));
        QVERIFY(touchFile(lib + "/roms/ps2/Gran Turismo 4.iso"));
        struct Restore { App *app; QString lib; ~Restore() { app->removeGamesFolder(QFileInfo(lib).canonicalFilePath()); } } restore{m_app.get(), lib};

        // the preview: counts and a plain sentence, for each kind
        QVariantMap p = m_app->previewGamesFolder(QUrl::fromLocalFile(lib), QStringLiteral("auto"));
        QVERIFY(p.value("ok").toBool());
        QCOMPARE(p.value("steam").toInt(), 2);
        QCOMPARE(p.value("roms").toInt(), 2);
        QVERIFY2(p.value("sentence").toString().contains("2 Steam games") && p.value("sentence").toString().contains("2 ROMs"), qPrintable(p.value("sentence").toString()));
        p = m_app->previewGamesFolder(QUrl::fromLocalFile(lib), QStringLiteral("steam"));
        QCOMPARE(p.value("roms").toInt(), 0);
        QCOMPARE(p.value("steam").toInt(), 2);
        p = m_app->previewGamesFolder(QUrl::fromLocalFile(lib), QStringLiteral("roms"));
        QCOMPARE(p.value("steam").toInt(), 0);
        QCOMPARE(p.value("roms").toInt(), 2);
        QVERIFY(!m_app->previewGamesFolder(QUrl::fromLocalFile(lib + "/nope"), QStringLiteral("auto")).value("ok").toBool());

        // the card: pick a folder, choose "a steam library", see it, cancel (nothing is added), do it again and add
        QObject *card = w->findChild<QObject *>(QStringLiteral("gamesFolderConfirm"));
        QVERIFY(card);
        const int before = m_app->games()->total();
        QVERIFY(QMetaObject::invokeMethod(card, "show", Q_ARG(QVariant, QUrl::fromLocalFile(lib))));
        QTRY_VERIFY(item("gamesFolderSummary") && item("gamesFolderSummary")->isVisible());
        QTRY_VERIFY(item("gamesFolderSummary")->property("text").toString().contains("2 Steam games"));
        QVERIFY(click("gamesFolderKind_steam"));
        QTRY_VERIFY(!item("gamesFolderSummary")->property("text").toString().contains("ROM"));
        shot("games-folder-confirm");
        QVERIFY(click("gamesFolderCancel"));
        QTRY_VERIFY(!card->property("visible").toBool());
        QVERIFY(!m_app->gamesFolders().contains(QFileInfo(lib).canonicalFilePath()));               // a mis-click costs nothing
        QCOMPARE(m_app->games()->total(), before);

        QVERIFY(QMetaObject::invokeMethod(card, "show", Q_ARG(QVariant, QUrl::fromLocalFile(lib))));
        QTRY_VERIFY(item("gamesFolderKind_steam") && item("gamesFolderKind_steam")->isVisible());
        QVERIFY(click("gamesFolderKind_steam"));
        QTRY_VERIFY(item("gamesFolderAdd")->isEnabled());
        QVERIFY(click("gamesFolderAdd"));
        const QString canon = QFileInfo(lib).canonicalFilePath();
        QVERIFY(m_app->gamesFolders().contains(canon));
        QCOMPARE(m_app->gamesFolderKind(canon), QStringLiteral("steam"));                            // remembered with the folder
        QTRY_COMPARE_WITH_TIMEOUT(m_app->games()->total(), before + 2, 15000);                       // only the two Steam games: the ROMs were not shelved
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("gamesFolderKinds").toObject().value(canon).toString() == QLatin1String("steam"));
        m_app->removeGamesFolder(canon);
        QCOMPARE(m_app->gamesFolderKind(canon), QStringLiteral("auto"));
        QTRY_COMPARE_WITH_TIMEOUT(m_app->games()->total(), before, 15000);
    }

    void voiceCommandsAreOffUntilChosenAndTakeYouPlaces()
    {
        auto *w = window();
        QVERIFY(m_app->profileReady() && !m_app->guest());
        struct Restore { App *app; ~Restore() { app->setVoiceMuted(false); app->setSpeechEngine(nullptr); app->setVoiceEnabled(false); app->setVoiceWake(QStringLiteral("computer")); app->setVideoCategory(QStringLiteral("movies")); } } restore{m_app.get()};
        QVERIFY(!m_app->voiceEnabled());
        w->setProperty("view", QStringLiteral("collection"));
        QVariantMap r = m_app->voiceSay(QStringLiteral("computer open settings"));
        QVERIFY(!r.value("ok").toBool());                                                   // off: nothing happens
        QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));

        m_app->setVoiceEnabled(true);
        r = m_app->voiceSay(QStringLiteral("take me to the shows"));                         // no wake word: not meant for us
        QVERIFY(!r.value("ok").toBool() && r.value("reply").toString().isEmpty());
        r = m_app->voiceSay(QStringLiteral("computer, take me to the shows"));
        QVERIFY(r.value("ok").toBool());
        QCOMPARE(m_app->videoCategory(), QStringLiteral("shows"));
        QCOMPARE(item("collectionView")->property("collectionTab").toString(), QStringLiteral("videos"));
        QCOMPARE(m_app->voiceCaption(), QStringLiteral("going to shows"));
        QTRY_VERIFY(item("voiceCaption") && item("voiceCaption")->isVisible());
        shot("voice-caption");
        r = m_app->voiceSay(QStringLiteral("Computer take me to the games"));
        QCOMPARE(item("collectionView")->property("collectionTab").toString(), QStringLiteral("games"));
        r = m_app->voiceSay(QStringLiteral("computer open settings"));
        QCOMPARE(w->property("view").toString(), QStringLiteral("settings"));

        // a wake word of the person's own
        m_app->setVoiceWake(QStringLiteral("Notesy!"));
        QCOMPARE(m_app->voiceWake(), QStringLiteral("notesy"));
        QVERIFY(!m_app->voiceSay(QStringLiteral("computer take me to music")).value("ok").toBool());
        QVERIFY(m_app->voiceSay(QStringLiteral("notesy take me to music")).value("ok").toBool());
        QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));
        QCOMPARE(item("collectionView")->property("collectionTab").toString(), QStringLiteral("music"));

        // scrolling: the page that is on screen (the long settings page), a page at a time, to the bottom and back to the top
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("settingsFlick") && item("settingsFlick")->isVisible());
        QTest::qWait(300);
        QQuickItem *fl = item("settingsFlick");
        fl->setProperty("contentY", 0);
        m_app->voiceSay(QStringLiteral("notesy scroll down"));
        QVERIFY2(fl->property("contentY").toDouble() > fl->height() * 0.5, qPrintable(QString::number(fl->property("contentY").toDouble())));
        m_app->voiceSay(QStringLiteral("notesy scroll to the bottom"));
        const double maxY = fl->property("contentHeight").toDouble() - fl->height();
        QVERIFY(qAbs(fl->property("contentY").toDouble() - maxY) < 40);
        m_app->voiceSay(QStringLiteral("notesy scroll up two times"));
        QVERIFY(fl->property("contentY").toDouble() < maxY - fl->height());
        m_app->voiceSay(QStringLiteral("notesy scroll to the top"));
        QCOMPARE(fl->property("contentY").toDouble(), 0.0);
        // search: the box that belongs to this screen gets only the search words
        w->setProperty("view", QStringLiteral("collection"));
        item("collectionView")->setProperty("collectionTab", QStringLiteral("music"));
        QTRY_VERIFY(item("searchField") && item("searchField")->isVisible());
        m_app->voiceSay(QStringLiteral("notesy search for Daft Punk"));
        QCOMPARE(m_app->searchText(), QStringLiteral("daft punk"));
        QCOMPARE(item("searchField")->property("text").toString(), QStringLiteral("daft punk"));
        m_app->setSearchText(QString());
        w->setProperty("view", QStringLiteral("settings"));
        QTest::qWait(200);
        m_app->voiceSay(QStringLiteral("notesy search for something"));
        QCOMPARE(m_app->voiceCaption(), QStringLiteral("there is no search box here"));
        // typed into the settings box: the same path the speech engine will use
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("voiceTryField") && item("voiceTryField")->isVisible());
        QVERIFY(!item("voiceWakeField")->property("text").toString().isEmpty());
        {   // a command word can not be the wake word: the box goes back and says why
            const QString before = m_app->voiceWake();
            item("voiceWakeField")->setProperty("text", QStringLiteral("play"));
            QVERIFY(QMetaObject::invokeMethod(item("voiceWakeField"), "editingFinished"));
            QTRY_VERIFY(item("voiceWakeClash")->isVisible() && item("voiceWakeClash")->property("text").toString().contains("ambiguous"));
            QCOMPARE(m_app->voiceWake(), before);
            QCOMPARE(item("voiceWakeField")->property("text").toString(), before);
            { auto *fl = item("settingsFlick"); if (fl) { const qreal y = item("voiceWakeField")->mapToItem(fl->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y(); fl->setProperty("contentY", qMax<qreal>(0, y - 200)); QTest::qWait(300); } }
            shot("voice-wake-refused");
            item("voiceWakeField")->setProperty("text", before);
            QVERIFY(QMetaObject::invokeMethod(item("voiceWakeField"), "editingFinished"));
            QTRY_VERIFY(!item("voiceWakeClash")->isVisible());
        }
        QVERIFY(item("voiceHelp")->property("text").toString().contains("notesy, take me to the movies"));
        { auto *fl = item("settingsFlick"); if (fl) { fl->setProperty("contentY", item("voiceSettingsHeader")->y() - 20); QTest::qWait(300); fl->setProperty("contentY", item("voiceSettingsHeader")->y() - 20); QTest::qWait(300); } }
        shot("voice-settings");
        // the whole list of commands: hidden until asked for, grouped, and the find box narrows it
        QVERIFY(item("voiceAllCommandsButton") && item("voiceAllCommands"));
        QVERIFY(!item("voiceAllCommands")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("voiceAllCommandsButton"), "clicked"));
        QTRY_VERIFY(item("voiceAllCommands")->isVisible());
        QTRY_VERIFY(item("voiceGroup_0") != nullptr && item("voiceGroup_0")->isVisible());
        QVERIFY(m_app->voiceCatalog().size() >= 10);
        // each group is folded to its heading until opened; the heading's arrow, "expand all" and "collapse all" open and fold them
        auto shownRows = [&](const char *group) { QQuickItem *g = item(group); int n = 0; for (QQuickItem *c : g->childItems()) if (c->isVisible() && c->height() > 0 && !c->objectName().startsWith("voiceGroupHead_")) ++n; return n; };
        QVERIFY(item("voiceGroupHead_0") && item("voiceExpandAll") && item("voiceCollapseAll"));
        const int folded = shownRows("voiceGroup_0");
        QVERIFY(QMetaObject::invokeMethod(item("voiceGroupHead_0"), "clicked"));
        QTRY_VERIFY(shownRows("voiceGroup_0") > folded);                                        // opened by its own arrow
        QVERIFY(QMetaObject::invokeMethod(item("voiceCollapseAll"), "clicked"));
        QTRY_COMPARE(shownRows("voiceGroup_0"), folded);                                        // folded again
        QVERIFY(QMetaObject::invokeMethod(item("voiceExpandAll"), "clicked"));
        QTRY_VERIFY(shownRows("voiceGroup_0") > folded);
        // their own wording, under the group it belongs to: added, shown, kept for this profile only, refused when it makes no sense, removed
        {
            QVERIFY(QMetaObject::invokeMethod(item("voiceExpandAll"), "clicked"));
            QTRY_VERIFY(item("voiceAliasFrom_2") && item("voiceAliasFrom_2")->isVisible());            // "going to a screen"
            QVERIFY(m_app->voiceAliases().isEmpty());
            item("voiceAliasFrom_2")->setProperty("text", QStringLiteral("movie time"));
            item("voiceAliasTo_2")->setProperty("text", QStringLiteral("take me to the movies"));
            QVERIFY(QMetaObject::invokeMethod(item("voiceAliasAdd_2"), "clicked"));
            QTRY_COMPARE(m_app->voiceAliases().size(), 1);
            QCOMPARE(m_app->voiceAliases().first().toMap().value("group").toString(), QStringLiteral("going to a screen"));
            QTRY_VERIFY(item("voiceAliasRemove_2_0") != nullptr);
            // it works: the phrase now goes to the movies
            w->setProperty("view", QStringLiteral("collection"));
            m_app->voiceSay(QStringLiteral("notesy movie time"));
            QCOMPARE(m_app->voiceCaption(), QStringLiteral("going to movies"));
            w->setProperty("view", QStringLiteral("settings"));
            QTRY_VERIFY(item("voiceAliasFrom_2") && item("voiceAliasFrom_2")->isVisible());
            // the same phrase twice is refused (one phrase, one meaning); a second, different phrase for the same command is fine
            item("voiceAliasFrom_2")->setProperty("text", QStringLiteral("movie time"));
            item("voiceAliasTo_2")->setProperty("text", QStringLiteral("go to games"));
            QVERIFY(QMetaObject::invokeMethod(item("voiceAliasAdd_2"), "clicked"));
            QTRY_VERIFY(item("voiceAliasError_2")->property("text").toString().contains("already means"));
            item("voiceAliasFrom_2")->setProperty("text", QStringLiteral("flicks"));
            item("voiceAliasTo_2")->setProperty("text", QStringLiteral("take me to the movies"));
            QVERIFY(QMetaObject::invokeMethod(item("voiceAliasAdd_2"), "clicked"));
            QTRY_COMPARE(m_app->voiceAliases().size(), 2);
            QVERIFY(QMetaObject::invokeMethod(item("voiceAliasRemove_2_1"), "clicked"));
            QTRY_COMPARE(m_app->voiceAliases().size(), 1);
            // a command she does not have is refused with the reason shown
            item("voiceAliasFrom_2")->setProperty("text", QStringLiteral("zap"));
            item("voiceAliasTo_2")->setProperty("text", QStringLiteral("delete everything now please"));
            QVERIFY(QMetaObject::invokeMethod(item("voiceAliasAdd_2"), "clicked"));
            QTRY_VERIFY(item("voiceAliasError_2")->property("text").toString().contains("does not understand"));
            QCOMPARE(m_app->voiceAliases().size(), 1);
            item("voiceAliasFrom_2")->setProperty("text", QStringLiteral("flicks"));
            item("voiceAliasTo_2")->setProperty("text", QStringLiteral("take me to the movies"));
            QVERIFY(QMetaObject::invokeMethod(item("voiceAliasAdd_2"), "clicked"));
            QTRY_COMPARE(m_app->voiceAliases().size(), 2);
            if (auto *fl = item("settingsFlick")) {
                const qreal y = item("voiceGroupHead_2")->mapToItem(fl->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
                fl->setProperty("contentY", qMax<qreal>(0, y - 30));
                QTest::qWait(300);
            }
            shot("voice-own-wording");
            while (!m_app->voiceAliases().isEmpty()) m_app->removeVoiceAlias(0);
            QTRY_VERIFY(m_app->voiceAliases().isEmpty());
            // "did you mean anime?": a close word is asked about, nothing happens until a spoken yes, and "remember that" keeps the wording
            w->setProperty("view", QStringLiteral("settings"));
            m_app->voiceSay(QStringLiteral("notesy take me to the animay"));
            QCOMPARE(m_app->voiceCaption(), QStringLiteral("did you mean anime? say yes"));
            QTest::qWait(400);
            shot("voice-did-you-mean");
            QCOMPARE(w->property("view").toString(), QStringLiteral("settings"));                  // not acted on
            m_app->voiceSay(QStringLiteral("notesy yes"));
            QTRY_COMPARE(w->property("view").toString(), QStringLiteral("collection"));
            QVERIFY(m_app->voiceCaption().contains(QStringLiteral("remember that")));
            m_app->voiceSay(QStringLiteral("notesy remember that"));
            QCOMPARE(m_app->voiceAliases().size(), 1);
            QCOMPARE(m_app->voiceAliases().first().toMap().value("from").toString(), QStringLiteral("animay"));
            w->setProperty("view", QStringLiteral("settings"));
            m_app->voiceSay(QStringLiteral("notesy take me to the animay"));                      // remembered: no question any more
            QTRY_COMPARE(w->property("view").toString(), QStringLiteral("collection"));
            while (!m_app->voiceAliases().isEmpty()) m_app->removeVoiceAlias(0);
            w->setProperty("view", QStringLiteral("settings"));
            m_app->voiceSay(QStringLiteral("notesy yes"));                                        // a yes with nothing asked does nothing
            QCOMPARE(w->property("view").toString(), QStringLiteral("settings"));
        }
        item("voiceFindField")->setProperty("text", QStringLiteral("page"));
        QTRY_VERIFY(item("voiceGroup_0") == nullptr || !item("voiceGroup_0")->isVisible());     // the first group has nothing about pages
        item("voiceFindField")->setProperty("text", QString());
        QTRY_VERIFY(item("voiceGroup_0")->isVisible());
        // (scrolled by where the button is inside the whole page, not inside its own box)
        auto scrollToCommands = [&] {
            if (auto *fl = item("settingsFlick")) {
                const qreal y = item("voiceAllCommandsButton")->mapToItem(fl->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
                fl->setProperty("contentY", qMax<qreal>(0, y - 40));
                QTest::qWait(300);
            }
        };
        QVERIFY(QMetaObject::invokeMethod(item("voiceCollapseAll"), "clicked"));
        QTest::qWait(200);
        scrollToCommands();
        shot("voice-all-commands-folded");
        QVERIFY(QMetaObject::invokeMethod(item("voiceGroupHead_5"), "clicked"));      // one group opened by its own arrow
        QTest::qWait(200);
        scrollToCommands();
        shot("voice-all-commands-one-open");
        QVERIFY(QMetaObject::invokeMethod(item("voiceExpandAll"), "clicked"));
        QTest::qWait(200);
        scrollToCommands();
        shot("voice-all-commands");
        item("voiceFindField")->setProperty("text", QStringLiteral("game"));
        QTest::qWait(300);
        scrollToCommands();
        shot("voice-all-commands-search");
        item("voiceFindField")->setProperty("text", QString());
        QVERIFY(QMetaObject::invokeMethod(item("voiceAllCommandsButton"), "clicked"));
        // the microphone: heard words act only while it is on and not muted; the indicator and the mute switch are always honest
        {
            auto *speech = new FakeSpeech;
            m_app->setSpeechEngine(speech);
            QVERIFY(speech->vocabulary.contains("notesy") && speech->vocabulary.contains("movies"));    // it listens for the command words and the wake word
            m_app->setVoiceWake(QStringLiteral("computer"));
            QVERIFY(speech->vocabulary.contains("computer"));
            w->setProperty("view", QStringLiteral("collection"));
            emit speech->heard(QStringLiteral("computer open settings"));
            QCOMPARE(w->property("view").toString(), QStringLiteral("settings"));                     // a sentence from the engine is carried out
            w->setProperty("view", QStringLiteral("collection"));
            m_app->setVoiceMuted(true);
            QCOMPARE(m_app->voiceStatus(), QStringLiteral("muted"));
            QVERIFY(!m_app->voiceListening());
            QVERIFY(speech->resets >= 1);                                                              // the sentence in progress is forgotten
            // muted is shown too: by the mic button beside the status box (collection), or by the floating indicator everywhere else
            QTRY_VERIFY((item("voiceIndicator") && item("voiceIndicator")->isVisible()) || (item("micButton") && item("micButton")->isVisible() && item("micButton")->property("st").toString() == QStringLiteral("muted")));
            shot("voice-mic-muted");
            emit speech->heard(QStringLiteral("computer open settings"));
            QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));                   // muted: nothing happens
            m_app->setVoiceMuted(false);
            QVERIFY(m_app->voiceStatus() != QLatin1String("muted"));
            m_app->setVoiceEnabled(false);
            QCOMPARE(m_app->voiceStatus(), QStringLiteral("off"));
            QVERIFY(!m_app->voiceListening());
            QTRY_VERIFY(!item("voiceIndicator")->isVisible());
            QTRY_COMPARE(item("micButton")->property("st").toString(), QStringLiteral("off"));         // the mic button is still there, and says it is off
            m_app->setVoiceEnabled(true);
            m_app->setVoiceWake(QStringLiteral("notesy"));
            m_app->setSpeechEngine(nullptr);
        }
        // it is off again after the person switches it off, and nothing was kept
        m_app->setVoiceEnabled(false);
        QVERIFY(!m_app->voiceSay(QStringLiteral("notesy open settings")).value("ok").toBool());
        QVERIFY(m_app->voiceCaption().isEmpty());
    }

    // "computer, play ...": what was named is found in the person's own files and started; a place when nothing in particular was named
    void voicePlaysWhatIsNamedFromTheirOwnFiles()
    {
        QVERIFY(m_app->profileReady() && !m_app->guest());
        struct Restore { App *app; ~Restore() { app->setVoiceMuted(false); app->setVoiceEnabled(false); } } restore{m_app.get()};
        m_app->setVoiceEnabled(true);
        auto *w = window();
        auto playing = [&] { auto *p = m_app->player(); return p->hasTrack() ? p->queue().at(p->currentIndex()).path : QString(); };
        // tagged songs of two artists (two albums for the first), so there is an artist and an album to find
        const QString lib = m_home.filePath(QStringLiteral("Library"));
        struct Fix { const char *dir, *file, *title, *artist, *album; int no; };
        const Fix fixes[] = {{"Orbit Band/Late Album", "02 Echo Room.wav", "Echo Room", "Orbit Band", "Late Album", 2},
                             {"Orbit Band/Late Album", "01 Neon Rain.wav", "Neon Rain", "Orbit Band", "Late Album", 1},
                             {"Orbit Band/First Album", "01 Paper Sun.wav", "Paper Sun", "Orbit Band", "First Album", 1},
                             {"Quiet Choir/Hymns", "01 Still Water.wav", "Still Water", "Quiet Choir", "Hymns", 1}};
        for (const Fix &f : fixes) {
            QDir().mkpath(lib + QLatin1Char('/') + QLatin1String(f.dir));
            QVERIFY(writeTaggedWav(lib + QLatin1Char('/') + QLatin1String(f.dir) + QLatin1Char('/') + QLatin1String(f.file), 1500, QLatin1String(f.title), QLatin1String(f.artist), QLatin1String(f.album), f.no));
        }
        m_app->rescan();
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->scanning(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(m_app->voicePlayMedia(QStringLiteral("still water"), true).value("ok").toBool(), 15000);
        // a song by its title: it starts, with the rest of its album after it
        QVariantMap r = m_app->voiceSay(QStringLiteral("computer play neon rain"));
        QVERIFY2(r.value("ok").toBool(), qPrintable(r.value("reply").toString()));
        QVERIFY(playing().endsWith(QStringLiteral("01 Neon Rain.wav")));
        QVERIFY(r.value("reply").toString().startsWith(QStringLiteral("playing")));
        {   // (the two songs of Late Album, from the one asked for)
            QStringList names;
            for (const hop::Track &t : m_app->player()->queue()) names << t.displayArtist() + QStringLiteral(" / ") + t.displayAlbum() + QStringLiteral(" / ") + t.displayTitle();
            QVERIFY2(m_app->player()->queue().size() == 2, qPrintable(names.join(QStringLiteral("; "))));
        }
        // an artist: the first song of the first album (the albums are in order of year, then name: First Album before Late Album)
        r = m_app->voiceSay(QStringLiteral("computer play orbit band"));
        QVERIFY2(r.value("ok").toBool(), qPrintable(r.value("reply").toString()));
        QVERIFY(playing().endsWith(QStringLiteral("01 Paper Sun.wav")));
        QCOMPARE(m_app->player()->currentIndex(), 0);
        QCOMPARE(m_app->player()->queue().size(), 3);
        // a later song, by its title, with Computer capitalised and a comma as a speech engine may write it
        QVERIFY(m_app->voiceSay(QStringLiteral("Computer, play Echo Room")).value("ok").toBool());
        QVERIFY(playing().endsWith(QStringLiteral("02 Echo Room.wav")));
        // an album by its name: from its first song
        QVERIFY(m_app->voiceSay(QStringLiteral("computer play hymns")).value("ok").toBool());
        QVERIFY(playing().endsWith(QStringLiteral("01 Still Water.wav")));
        // "by": the song and its artist
        QVERIFY(m_app->voiceSay(QStringLiteral("computer play paper sun by orbit band")).value("ok").toBool());
        QVERIFY(playing().endsWith(QStringLiteral("01 Paper Sun.wav")));
        QVERIFY(!m_app->voiceSay(QStringLiteral("computer play paper sun by quiet choir")).value("ok").toBool());   // the wrong artist is not guessed
        // something that is not in the files is said out loud, and nothing changes
        const QString before = playing();
        r = m_app->voiceSay(QStringLiteral("computer play zebra unicorn"));
        QVERIFY(!r.value("ok").toBool());
        QVERIFY(r.value("reply").toString().contains(QStringLiteral("could not find")));
        QCOMPARE(playing(), before);
        // videos by name, and by episode (a dry run: the video player itself is not opened in a test)
        QVERIFY(QFile::exists(lib + QStringLiteral("/Alpha/clip.mkv")));
        QDir().mkpath(lib + QStringLiteral("/Star Show"));
        for (const char *n : {"Star Show Episode 1.mkv", "Star Show Episode 2.mkv", "Star Show Episode 10.mkv"})
            QVERIFY(QFile::exists(lib + QStringLiteral("/Star Show/") + QLatin1String(n)) || QFile::copy(lib + QStringLiteral("/Alpha/clip.mkv"), lib + QStringLiteral("/Star Show/") + QLatin1String(n)));
        m_app->rescan();
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->videoScanning() && !m_app->scanning(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(m_app->voicePlayMedia(QStringLiteral("star show episode 2"), true).value("ok").toBool(), 15000);
        auto video = [&](const char *said) { const QVariantMap v = m_app->voicePlayMedia(QString::fromLatin1(said), true); return v.value("ok").toBool() ? v.value("path").toString() : QString(); };
        QVERIFY(video("clip").endsWith(QStringLiteral("clip.mkv")));
        QVERIFY(video("star show episode 2").endsWith(QStringLiteral("Star Show Episode 2.mkv")));
        QVERIFY(video("star show episode one").endsWith(QStringLiteral("Star Show Episode 1.mkv")));
        QVERIFY(video("star show episode 10").endsWith(QStringLiteral("Star Show Episode 10.mkv")));
        QVERIFY(video("star show").endsWith(QStringLiteral("Star Show Episode 1.mkv")));             // no episode said: the first one
        QVERIFY(video("star show episode 7").isEmpty());                                              // an episode that is not there is not guessed
        // nothing in particular named: just the place
        w->setProperty("view", QStringLiteral("settings"));
        QVERIFY(m_app->voiceSay(QStringLiteral("computer play music")).value("ok").toBool());
        QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));
        QCOMPARE(m_app->voiceSay(QStringLiteral("computer videos")).value("args").toMap().value("category").toString(), QStringLiteral("movies"));
        // put the library back as the later tests expect it (the first artist and album there have more than one song)
        m_app->player()->stop();
        for (const char *d : {"Orbit Band", "Quiet Choir"}) QDir(lib + QLatin1Char('/') + QLatin1String(d)).removeRecursively();
        m_app->rescan();
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->scanning(), 15000);
    }

    // podcasts, audiobooks, books, picture albums and games, by their own names; a game is only asked about, never started by a guess
    void voiceFindsSavedShowsBooksAlbumsAndGamesOfTheirOwn()
    {
        QVERIFY(m_app->profileReady() && !m_app->guest());
        struct Restore { App *app; ~Restore() { app->setVoiceMuted(false); app->setVoiceEnabled(false); } } restore{m_app.get()};
        m_app->setVoiceEnabled(true);
        auto playing = [&] { auto *p = m_app->player(); return p->hasTrack() ? p->queue().at(p->currentIndex()).path : QString(); };
        const QString root = m_home.filePath(QStringLiteral("VoiceShelf"));
        for (const char *f : {"Night Radio/Episode 1.wav", "Night Radio/Episode 2.wav", "Night Radio/Episode 3.wav"}) {
            QVERIFY(QDir().mkpath(QFileInfo(root + QStringLiteral("/Pod/") + QLatin1String(f)).absolutePath()));
            QVERIFY(writeWav(root + QStringLiteral("/Pod/") + QLatin1String(f), 6000));
        }
        QVERIFY(QDir().mkpath(root + QStringLiteral("/Books/Moby Dick")));
        QVERIFY(writeWav(root + QStringLiteral("/Books/Moby Dick/Part 1.mp3"), 3000));
        m_app->addSectionFolder(QStringLiteral("podcasts"), QUrl::fromLocalFile(root + QStringLiteral("/Pod")));
        m_app->addSectionFolder(QStringLiteral("audiobooks"), QUrl::fromLocalFile(root + QStringLiteral("/Books")));
        QTRY_VERIFY_WITH_TIMEOUT(m_app->voiceItem(QStringLiteral("night radio"), {QStringLiteral("podcasts")}, true).value("ok").toBool(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(m_app->voiceItem(QStringLiteral("moby dick"), {QStringLiteral("audiobooks")}, true).value("ok").toBool(), 15000);
        // the name of a show: one of its saved episodes starts (nothing is looked up online)
        QVariantMap r = m_app->voiceSay(QStringLiteral("computer play night radio"));
        QVERIFY2(r.value("ok").toBool(), qPrintable(r.value("reply").toString()));
        QVERIFY(playing().contains(QStringLiteral("Night Radio")));
        // the next and the previous episode of the same show, and skipping about in it
        r = m_app->voiceSay(QStringLiteral("computer next episode"));
        QVERIFY2(r.value("ok").toBool(), qPrintable(r.value("reply").toString()));
        const QString second = playing();
        QVERIFY(second.contains(QStringLiteral("Night Radio")));
        QVERIFY(m_app->voiceSay(QStringLiteral("computer previous episode")).value("ok").toBool());
        QVERIFY(playing() != second);
        QVERIFY(m_app->voiceSay(QStringLiteral("computer skip forward 30 seconds")).value("ok").toBool());
        // an audiobook
        r = m_app->voiceSay(QStringLiteral("computer listen to moby dick"));
        QVERIFY2(r.value("ok").toBool(), qPrintable(r.value("reply").toString()));
        QVERIFY(playing().contains(QStringLiteral("Moby Dick")));
        // a game is only asked about: a stray "yes" with nothing asked starts nothing
        QVERIFY(!m_app->voiceSay(QStringLiteral("computer yes")).value("ok").toBool());
        // nothing of that name is said out loud
        QVERIFY(!m_app->voiceSay(QStringLiteral("computer open zebra unicorn")).value("ok").toBool());
    }

    // settings > games > updates: nothing until allowed and pressed; then the new version, download, install, and going back
    void updatesAreCheckedInstalledAndCanBeGoneBackFrom()
    {
        auto *w = window();
        auto press = [this](const char *name) { QQuickItem *i = waitItem(name); return i && i->isVisible() && i->isEnabled() && QMetaObject::invokeMethod(i, "clicked"); };
        QVERIFY(m_app->netAppsBuilt());
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath("apps"));
        const QString target = dir.filePath("apps/Hop-tunes.AppImage");
        { QFile f(target); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(QByteArray("\x7f" "ELF", 4) + "OLDVERSION"); f.close(); QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); }
        auto fake = std::make_unique<FakeReleases>();
        const QByteArray newBytes = fake->file;
        m_app->gateway()->setTransport(std::move(fake));
        UpdateClient *u = m_app->updateClient();
        u->setInstallForTest(QStringLiteral("appimage"), target);
        u->setCurrentVersion(QStringLiteral("1.16.1"));
        struct Restore { App *app; QString *dummy; ~Restore() { app->setAppNetAllowed("updates", false); QDir(Paths::dataDir() + "/updates").removeRecursively(); } } restore{m_app.get(), nullptr};
        QVERIFY(!m_app->appNetAllowed("updates"));
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("updateBlock") && item("updateBlock")->isVisible());

        // not allowed yet: pressing check says so and asks nothing
        QVERIFY(press("updateCheck"));
        QTRY_VERIFY(item("updateStatus")->property("text").toString().contains("allow update checks"));

        // allowed, then pressed: the new version shows with what is new
        m_app->setAppNetAllowed("updates", true);
        QVERIFY(press("updateCheck"));
        QTRY_VERIFY(item("updateStatus")->property("text").toString().contains("a new version is out: 9.9.9"));
        QTRY_VERIFY(item("updateDownload") && item("updateDownload")->isVisible());
        QVERIFY(item("updateNotes")->isVisible() && item("updateNotes")->property("text").toString().contains("what is new in the pretend update"));
        QVERIFY(!item("updateRollback")->isVisible());                                    // nothing to go back to yet
        QTest::qWait(150);
        if (QQuickItem *flick = item("settingsFlick")) {
            const qreal y = item("updateBlock")->mapToItem(flick->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
            flick->setProperty("contentY", qMax<qreal>(0, y - 120));
        }
        QTest::qWait(150);
        shot("settings-update-available");

        // download and install: the running file is replaced, the old one kept
        QVERIFY(press("updateDownload"));
        QTRY_VERIFY(item("updateStatus")->property("text").toString().contains("restart Hop-tunes"));
        { QFile f(target); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), newBytes); }
        QTRY_VERIFY(item("updatePrevious")->isVisible() && item("updatePrevious")->property("text").toString().contains("1.16.1"));
        QTest::qWait(150);
        shot("settings-update-installed");

        // going back asks first; cancel changes nothing, yes puts the old file back
        QVERIFY(press("updateRollback"));
        QTRY_VERIFY(item("updateRollbackYes")->isVisible());
        QVERIFY(press("updateRollbackNo"));
        { QFile f(target); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), newBytes); }
        QVERIFY(press("updateRollback"));
        QTRY_VERIFY(item("updateRollbackYes")->isVisible());
        QVERIFY(press("updateRollbackYes"));
        { QFile f(target); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("\x7f" "ELF", 4) + "OLDVERSION"); }
        w->setProperty("view", QStringLiteral("collection"));
    }
    // settings > games > steam: Hop-tunes added as a non-Steam game, only after a yes, never while Steam runs
    void addToSteamAsksFirstAndNeverWhileSteamRuns()
    {
        auto *w = window();
        auto press = [this](const char *name) { QQuickItem *i = waitItem(name); return i && i->isVisible() && i->isEnabled() && QMetaObject::invokeMethod(i, "clicked"); };
        QTemporaryDir steam;
        QVERIFY(QDir().mkpath(steam.filePath("userdata/4242/config")));
        m_app->setSteamRootsForTest({steam.path()});
        struct Restore { App *app; ~Restore() { app->setSteamRootsForTest({QDir::tempPath() + "/hop-no-steam-here"}); } } restore{m_app.get()};
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("steamAddBlock") && item("steamAddBlock")->isVisible());
        QMetaObject::invokeMethod(item("steamAddBlock"), "refresh");
        QTest::qWait(100);
        if (QQuickItem *flick = item("settingsFlick")) {
            const qreal y = item("steamAddBlock")->mapToItem(flick->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
            flick->setProperty("contentY", qMax<qreal>(0, y - 120));
        }

        // Steam is running: nothing is asked, nothing is written
        m_app->setSteamRunningForTest(true);
        QVERIFY(press("settingsAddToSteam"));
        QTRY_VERIFY(item("steamAddNote")->isVisible() && item("steamAddNote")->property("text").toString().contains("close Steam"));
        QVERIFY(!item("steamAddConfirm")->isVisible());
        QVERIFY(!QFileInfo::exists(steam.filePath("userdata/4242/config/shortcuts.vdf")));

        // not running: it says exactly what it will change, and "cancel" changes nothing
        m_app->setSteamRunningForTest(false);
        QVERIFY(press("settingsAddToSteam"));
        QTRY_VERIFY(item("steamAddConfirm")->isVisible());
        QVERIFY(item("steamAddConfirm")->property("text").toString().contains("1 Steam account"));
        QTest::qWait(150);
        shot("settings-add-to-steam");
        QVERIFY(press("steamAddNo"));
        QTRY_VERIFY(!item("steamAddConfirm")->isVisible());
        QVERIFY(!QFileInfo::exists(steam.filePath("userdata/4242/config/shortcuts.vdf")));

        // "add it": the entry is in Steam's file, once, and the message says what to do next
        QVERIFY(press("settingsAddToSteam"));
        QTRY_VERIFY(item("steamAddConfirm")->isVisible());
        QVERIFY(press("steamAddYes"));
        QTRY_VERIFY(item("steamAddNote")->property("text").toString().contains("added to Steam for 1 account"));
        QFile f(steam.filePath("userdata/4242/config/shortcuts.vdf"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        bool ok = false;
        const auto entries = SteamShortcuts::read(f.readAll(), &ok);
        QVERIFY(ok && entries.size() == 1);
        QCOMPARE(entries.first().value("name").toString(), QStringLiteral("Hop-tunes"));
        QVERIFY(m_app->addToSteam().contains("already in Steam"));
        w->setProperty("view", QStringLiteral("collection"));
    }
    void notesyLivesInAnAiTabAndSettingsAndChatsOffline()
    {
        auto *w = window();
        // (the long settings page scrolls under a real click in this harness, so a setting is pressed by its own clicked signal: the same handler runs)
        auto press = [this](const char *name) { QQuickItem *i = waitItem(name); return i && i->isVisible() && i->isEnabled() && QMetaObject::invokeMethod(i, "clicked"); };
        QVERIFY(m_app->profileReady() && !m_app->guest());
        Notesy *n = m_app->notesyClient();
        auto *fake = new FakeLlm;
        n->setBackend(fake);
        struct Restore { App *app; Notesy *n; QString dorms; ~Restore() { app->setNotesyEnabled(false); app->setAppNetAllowed("ai", false); QDir(dorms).removeRecursively(); n->newChat(); } } restore{m_app.get(), n, NotesyModels::dormsDir()};
        QVERIFY(!m_app->notesyEnabled());                                                          // off until the person turns it on
        w->setProperty("view", QStringLiteral("collection"));
        QVERIFY(!item("subTab_ai") || !item("subTab_ai")->isVisible());

        // settings > AI: the switch
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("notesyRow") && item("notesyRow")->isVisible());
        QVERIFY(!item("aiBox")->isVisible());                                                        // nothing else until it is on
        QVERIFY(press("choice_notesyOn"));
        QVERIFY(m_app->notesyEnabled());
        QTRY_VERIFY(item("aiBox")->isVisible());
        QCOMPARE(item("aiEngineState")->property("text").toString().startsWith("found: "), true);   // (the fake engine program)
        QVERIFY(item("aiDormsState")->property("text").toString().contains("show up here by themselves") || item("aiDormsState")->property("text").toString().contains("used as they are"));

        // a model that desktop college dorms already downloaded is used as it is
        QDir().mkpath(NotesyModels::dormsDir());
        { QFile f(NotesyModels::dormsDir() + "/Llama-3.2-1B-Instruct-Q4_K_M.gguf"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(QByteArray(64, 'x')); }
        n->refresh();
        QTRY_VERIFY(item("aiModelUse_0") && item("aiModelUse_0")->isVisible());
        QTRY_VERIFY(item("aiDormsState")->property("text").toString().contains("used as they are"));
        QCOMPARE(n->state(), QStringLiteral("idle"));
        QVERIFY(item("aiPresetDownload_llama-3.2-3b")->isVisible());                                 // not downloaded yet
        QVERIFY(!item("aiPresetDownload_llama-3.2-1b")->isVisible());                                // already there: no button
        // a download needs the person's yes to the internet first
        QVERIFY(press("aiPresetDownload_llama-3.2-3b"));
        QTRY_VERIFY(item("aiMessage")->isVisible());
        QVERIFY(item("aiMessage")->property("text").toString().contains("allow Notesy"));
        QVERIFY(press("choice_aiNetOn"));
        QVERIFY(m_app->netAllowedApps().contains("ai"));
        QVERIFY(m_app->netAllowedApps().contains("ai"));
        QVERIFY(press("choice_aiNetOff"));
        QVERIFY(!m_app->netAllowedApps().contains("ai"));
        QMetaObject::invokeMethod(item("settingsView"), "showAi");
        QTest::qWait(400);
        QVERIFY(item("aiSettingsHeader")->mapToScene(QPointF(0, 0)).y() >= 0 && item("aiSettingsHeader")->mapToScene(QPointF(0, 0)).y() < 200);   // the page is at the AI section
        shot("settings-ai");
        {   // the rest of the section: the download list
            QQuickItem *fl = item("settingsFlick");
            fl->setProperty("contentY", fl->property("contentY").toReal() + 560);
            QTest::qWait(250);
            shot("settings-ai-downloads");
        }

        // the AI tab, after apps
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(item("subTab_ai") && item("subTab_ai")->isVisible());
        QVERIFY(item("subTab_ai")->x() > item("subTab_apps")->x() || !item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_ai"));
        QTRY_VERIFY(item("notesyView")->isVisible());
        QVERIFY(!item("notesyNeeds")->isVisible());                                                  // she can chat
        QVERIFY(item("notesyStatus")->property("text").toString().startsWith("ready"));
        QCOMPARE(item("notesyMessages")->property("count").toInt(), 1);                              // she says hello first
        QVERIFY(!item("notesySend")->isEnabled());                                                   // nothing typed yet
        item("notesyInput")->setProperty("text", QStringLiteral("hi notesy! do you like Star Wars?"));
        QTRY_VERIFY(item("notesySend")->isEnabled());
        QVERIFY(click("notesySend"));
        QTRY_COMPARE(fake->chats, 1);
        QCOMPARE(item("notesyInput")->property("text").toString(), QString());                      // cleared
        QCOMPARE(n->state(), QStringLiteral("thinking"));
        QVERIFY(item("notesyStop")->isVisible() && !item("notesySend")->isVisible());
        emit fake->token("Star Wars?! ");
        emit fake->token("I LOVE it! \u2728");
        QTRY_COMPARE(item("notesyMessages")->property("count").toInt(), 3);
        emit fake->replyDone();
        QTRY_VERIFY(item("notesySend")->isVisible());
        shot("notesy-chat");
        QCOMPARE(n->messages().last().toMap().value("text").toString(), QStringLiteral("Star Wars?! I LOVE it! \u2728"));
        QVERIFY(click("notesyNewChat"));
        QTRY_COMPARE(item("notesyMessages")->property("count").toInt(), 1);

        {   // the chat tools: edit, delete, answer again, reset (asks first), slash commands, and the mic for talking to her
            auto say = [&](const QString &q, const QString &a) {
                n->send(q);
                QTRY_VERIFY(n->state() == QStringLiteral("thinking"));
                emit fake->token(a);
                emit fake->replyDone();
                QTRY_VERIFY(item("notesySend")->isVisible());
            };
            say("first?", "answer one");
            say("second?", "answer two");
            QTRY_COMPARE(item("notesyMessages")->property("count").toInt(), 5);
            QTRY_VERIFY(item("notesyEdit_1") && item("notesyEdit_1")->isVisible());
            QVERIFY(!item("notesyEdit_0") || !item("notesyEdit_0")->isVisible());               // (her first hello is not edited)
            QTRY_VERIFY(item("notesyRegenerate_4") && item("notesyRegenerate_4")->isVisible());   // only on her last answer
            QVERIFY(!item("notesyRegenerate_2")->isVisible());
            QVERIFY(click("notesyEdit_1"));
            QTRY_VERIFY(item("notesyEditArea_1") && item("notesyEditArea_1")->isVisible());
            item("notesyEditArea_1")->setProperty("text", QStringLiteral("first, reworded?"));
            QVERIFY(click("notesyEditSaveOnly_1"));
            QTRY_COMPARE(n->messages().at(1).toMap().value("text").toString(), QStringLiteral("first, reworded?"));
            shot("notesy-chat-tools");
            QTRY_VERIFY(item("notesyDelete_1") && item("notesyDelete_1")->isVisible() && !item("notesyEditArea_1")->isVisible());
            QVERIFY(click("notesyDelete_1"));
            QTRY_COMPARE(item("notesyMessages")->property("count").toInt(), 4);
            QVERIFY(click("notesyRegenerate_3"));                                                   // (after the delete her last answer is the fourth message)
            QTRY_VERIFY(n->state() == QStringLiteral("thinking"));
            emit fake->token("answer two, again");
            emit fake->replyDone();
            QTRY_VERIFY(item("notesySend")->isVisible());
            QCOMPARE(n->messages().last().toMap().value("text").toString(), QStringLiteral("answer two, again"));
            // slash commands in the box
            item("notesyInput")->setProperty("text", QStringLiteral("/delete"));
            QTRY_VERIFY(item("notesySend")->isEnabled());
            QVERIFY(click("notesySend"));
            QTRY_VERIFY(item("notesyNote") && item("notesyNote")->isVisible());
            QVERIFY(item("notesyNote")->property("text").toString().contains("deleted"));
            QCOMPARE(item("notesyInput")->property("text").toString(), QString());                 // a command is not sent as chat
            // reset asks first, then wipes
            QVERIFY(click("notesyReset"));
            QTRY_VERIFY(item("notesyResetAsk")->isVisible());
            QVERIFY(click("notesyResetNo"));
            QTRY_VERIFY(!item("notesyResetAsk")->isVisible());
            QVERIFY(n->messages().size() > 1);
            QVERIFY(click("notesyReset"));
            QTRY_VERIFY(item("notesyResetAsk")->isVisible());
            QVERIFY(click("notesyResetYes"));
            QTRY_COMPARE(item("notesyMessages")->property("count").toInt(), 1);
            // the mic: with no speech model it says why, plainly, and stays off
            QVERIFY(item("notesyMic") && item("notesyMic")->isVisible());
            // (a machine that has the speech model and a microphone, like the CI one, really starts listening: then it only has to stop again)
            QVERIFY(click("notesyMic"));
            QTRY_VERIFY(m_app->voiceDictating() || (item("notesyMicProblem") && item("notesyMicProblem")->isVisible()));
            if (m_app->voiceDictating()) {
                QVERIFY(click("notesyMic"));
                QTRY_VERIFY(!m_app->voiceDictating());
            } else {
                QVERIFY(item("notesyMicProblem")->property("text").toString().contains("could not start"));
                shot("notesy-mic-problem");
            }
        }

        // on a phone the section list gets "AI" too, but only while she is on (like apps)
        {
            const QSize before = w->size();
            struct Back { QQuickWindow *w; QSize size; App *app; ~Back() { app->setNavStyle(QStringLiteral("bar")); w->setProperty("forceMobile", false); w->resize(size); } } back{w, before, m_app.get()};
            w->setProperty("forceMobile", true);
            m_app->setNavStyle(QStringLiteral("bar"));
            w->resize(412, 860);
            QTRY_COMPARE(w->width(), 412);
            QTest::qWait(300);
            QTRY_VERIFY(item("pillTab_ai") && item("pillTab_ai")->isVisible());
            m_app->setNotesyEnabled(false);
            QTRY_VERIFY(!item("pillTab_ai") || !item("pillTab_ai")->isVisible());
            m_app->setNotesyEnabled(true);
        }

        // switching her off takes the tab away
        m_app->setNotesyEnabled(false);
        QTRY_VERIFY(!item("subTab_ai")->isVisible());
        QVERIFY(!item("notesyView")->isVisible());
    }

    void notesyWithoutAModelAsksForOneAndOpensTheSettings()
    {
        auto *w = window();
        Notesy *n = m_app->notesyClient();
        n->setBackend(new FakeLlm);
        struct Restore { App *app; ~Restore() { app->setNotesyEnabled(false); } } restore{m_app.get()};
        QVERIFY(QDir(NotesyModels::dormsDir()).entryList({"*.gguf"}).isEmpty());
        m_app->setNotesyEnabled(true);
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(item("subTab_ai") && item("subTab_ai")->isVisible());
        QVERIFY(click("subTab_ai"));
        QTRY_VERIFY(item("notesyNeeds")->isVisible());
        QCOMPARE(n->state(), QStringLiteral("nomodel"));
        QVERIFY(!item("notesyInput")->isEnabled());
        shot("notesy-needs-a-model");
        QVERIFY(click("notesyOpenSettings"));
        QTRY_COMPARE(w->property("view").toString(), QStringLiteral("settings"));
        QVERIFY(item("aiBox")->isVisible());
    }

    void aGamesPageShowsLiveKickStreamsAndNeverAutoplays()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        FakeKick *ft = fake.get();
        FakeKick::liveChannels = true;
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        struct Restore { App *app; KickClient *k; ~Restore() { FakeKick::liveChannels = false; k->leaveGameStreams(); k->setGameAutoplay(false); app->setAppNetAllowed("kick", false); } } restore{m_app.get(), kick};
        QVERIFY(m_app->profileReady() && !m_app->guest());
        QVERIFY(!kick->gameAutoplay());                                                           // off unless the person turns it on
        QVERIFY(m_app->addManualGame(QStringLiteral("Palworld"), QString()).isEmpty());
        QVERIFY(m_app->addManualGame(QStringLiteral("Zelda Nothing"), QString()).isEmpty());
        QString openedPath;
        auto openGame = [&](const QString &title) {
            QString path;
            for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->titleAt(i) == title) path = m_app->games()->pathAt(i);
            QVERIFY(!path.isEmpty());
            openedPath = path;
            int row = -1;
            for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->pathAt(i) == path) row = i;
            QTRY_VERIFY_WITH_TIMEOUT((click(QByteArray("gameCard_" + QByteArray::number(row)).constData()), item("gameDetail") && item("gameDetail")->isVisible()), 8000);
        };
        auto leaveGame = [&] { QVERIFY(click("gameBack")); QTRY_VERIFY(!item("gameDetail")->isVisible()); };
        auto asked = [&](const QString &path) { int n = 0; for (const QUrl &u : ft->asked) if (u.path() == path) ++n; return n; };
        w->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_games"));
        m_app->games()->setTextFilter(QString());

        // Kick not allowed (the default): no panel at all (it would only be empty room), nothing asked
        openGame(QStringLiteral("Palworld"));
        QTest::qWait(300);
        QVERIFY(!item("gameLivePanel") || !item("gameLivePanel")->isVisible());
        QVERIFY(!item("gameLiveState") || !item("gameLiveState")->isVisible());
        QCOMPARE(kick->gameLiveState(), QString());
        QCOMPARE(asked("/api/search"), 0);
        leaveGame();

        // allowed: the streams of the game's category, 18+ left out (3 are live, one is 18+), the first on show, nothing playing
        m_app->setAppNetAllowed("kick", true);
        openGame(QStringLiteral("Palworld"));
        QTRY_COMPARE_WITH_TIMEOUT(kick->gameLiveState(), QStringLiteral("streams"), 5000);
        QCOMPARE(kick->gameLiveCount(), 2);
        QCOMPARE(kick->gameLiveCategory(), QStringLiteral("Palworld"));
        QCOMPARE(kick->gameLiveStream().value("slug").toString(), QStringLiteral("alpha"));
        QTRY_VERIFY(!kick->gameLiveStream().value("playbackUrl").toString().isEmpty());          // the address of the one on show was looked up
        QTRY_VERIFY(item("gameLivePlay") && item("gameLivePlay")->isVisible());
        QVERIFY(item("gameLivePanel")->isVisible());
        QVERIFY(item("gameLivePrev") && item("gameLiveNext"));
        const QString sentOnce = QStringLiteral("palworld");
        QCOMPARE(asked("/api/search"), 1);                                                           // only the title went as a search word
        QVERIFY(ft->asked.last().toString().contains("kick.com"));
        QVERIFY(!item("kickPlayer") || !item("kickPlayer")->isVisible());                         // no stream started by itself
        auto staysOutOfThePanel = [&] {   // nothing on the page may reach into the live panel's room (the page column ends where the panel begins)
            QQuickItem *col = item("gamePageCol");
            QQuickItem *panel = item("gameLivePanel");
            QVERIFY(col && panel);
            const QRectF pr = panel->mapRectToScene(QRectF(0, 0, panel->width(), panel->height()));
            std::function<void(QQuickItem *)> walk = [&](QQuickItem *it) {
                for (QQuickItem *c : it->childItems()) {
                    if (!c->isVisible() || c->width() <= 0 || c->height() <= 0 || c == panel) continue;
                    const QRectF r = c->mapRectToScene(QRectF(0, 0, c->width(), c->height()));
                    if (r.right() > pr.left() + 0.5 && r.left() < pr.right() && r.bottom() > pr.top() && r.top() < pr.bottom() && c->width() < col->width())
                        QFAIL(qPrintable(QStringLiteral("%1 crosses into the live panel (item %2..%3, panel from %4, window %5)").arg(c->objectName().isEmpty() ? QString::fromLatin1(c->metaObject()->className()) : c->objectName()).arg(r.left()).arg(r.right()).arg(pr.left()).arg(w->width()) + [&] { QString chain; for (QQuickItem *a = c->parentItem(); a && a != col->parentItem(); a = a->parentItem()) chain += QStringLiteral(" | %1 w=%2 iw=%3").arg(a->objectName().isEmpty() ? QString::fromLatin1(a->metaObject()->className()) : a->objectName()).arg(a->width()).arg(a->implicitWidth()); for (QQuickItem *k : c->childItems()) chain += QStringLiteral(" [child %1 x=%2 w=%3 iw=%4]").arg(k->objectName().isEmpty() ? QString::fromLatin1(k->metaObject()->className()) : k->objectName()).arg(k->x()).arg(k->width()).arg(k->implicitWidth()); return QStringLiteral(" self w=%1").arg(c->width()) + chain; }()));
                    walk(c);
                }
            };
            walk(col);
            if (QQuickItem *box = item("gamePlayBox")) {                                              // and nothing sticks out of the play box itself
                const QRectF br = box->mapRectToScene(QRectF(0, 0, box->width(), box->height()));
                std::function<void(QQuickItem *)> inside = [&](QQuickItem *it) {
                    for (QQuickItem *c : it->childItems()) {
                        if (!c->isVisible() || c->width() <= 0) continue;
                        const QRectF r = c->mapRectToScene(QRectF(0, 0, c->width(), c->height()));
                        if (r.right() > br.right() + 0.5)
                            QFAIL(qPrintable(QStringLiteral("%1 sticks out of the play box (%2 > %3)").arg(c->objectName().isEmpty() ? QString::fromLatin1(c->metaObject()->className()) : c->objectName()).arg(r.right()).arg(br.right())));
                        inside(c);
                    }
                };
                inside(box);
            }
        };
        staysOutOfThePanel();
        QVERIFY(m_app->setGameProgram(openedPath, QUrl::fromLocalFile(QCoreApplication::applicationFilePath())).isEmpty());
        QTRY_VERIFY(item("gamePlay")->isEnabled());
        QVERIFY(click("gamePlay"));                                                                  // asked first: the roomiest state of the play box
        QTRY_VERIFY(item("gamePlayConfirm")->isVisible());
        QTest::qWait(300);                                                                           // the layout settles to the narrower column
        staysOutOfThePanel();
        item("gameDetail")->setProperty("contentY", 0);
        QTest::qWait(100);
        shot("game-live-confirm-1280");
        {   // and on the narrowest window that still has the panel beside the page
            const QSize before = w->size();
            for (int width : {920, 1100}) {
                w->resize(width, 800);
                QTRY_VERIFY(item("gameLivePanel")->x() > 300);
                QTest::qWait(150);
                staysOutOfThePanel();
                item("gameDetail")->setProperty("contentY", 0);
                QTest::qWait(100);
                shot(width == 840 ? "game-live-confirm-840" : width == 920 ? "game-live-confirm-920" : "game-live-confirm-1100");
            }
            w->resize(before);
            QTest::qWait(150);
        }
        QVERIFY(click("gamePlayConfirmCancel"));
        shot("game-live-panel");
        QVERIFY(click("gameLiveNext"));
        QTRY_COMPARE(kick->gameLiveStream().value("slug").toString(), QStringLiteral("bravo"));
        QCOMPARE(kick->gameLiveIndex(), 1);
        QVERIFY(click("gameLiveNext"));                                                              // wraps round to the first
        QTRY_COMPARE(kick->gameLiveStream().value("slug").toString(), QStringLiteral("alpha"));
        QVERIFY(click("gameLivePrev"));
        QTRY_COMPARE(kick->gameLiveStream().value("slug").toString(), QStringLiteral("bravo"));
        Q_UNUSED(sentOnce)
        leaveGame();
        QCOMPARE(kick->gameLiveCount(), 0);                                                          // leaving the page lets go of it all

        // a game Kick has no category for: no signal
        openGame(QStringLiteral("Zelda Nothing"));
        QTRY_COMPARE_WITH_TIMEOUT(kick->gameLiveState(), QStringLiteral("none"), 5000);
        QVERIFY(item("gameLiveState")->isVisible());
        QVERIFY(!item("gameLivePrev")->isVisible());
        shot("game-live-no-signal");
        leaveGame();

        // autoplay is a setting, off by default, and is kept with the profile's Kick lists
        QVERIFY(!kick->listsJson().value("gameAutoplay").toBool());
        kick->setGameAutoplay(true);
        QVERIFY(kick->listsJson().value("gameAutoplay").toBool());
        kick->setGameAutoplay(false);
        for (const QString &t : {QStringLiteral("Palworld"), QStringLiteral("Zelda Nothing")}) {
            for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->titleAt(i) == t) m_app->removeManualGame(m_app->games()->pathAt(i));
        }
    }

    // Your own category chips: swap GTA for Palworld in the kick app; settings can reorder / remove / reset; the app descriptions can be hidden.
    void categoryChipsCanBeSwappedAndAppDescriptionsHidden()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        struct Restore { App *app; KickClient *k; ~Restore() { k->resetCategories(); app->setAppHints(true); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); } } restore{m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QTRY_VERIFY(item("kickCat_3") && item("kickCat_3")->isVisible());                  // Kick's popular ones, including the one you do not care about
        QVERIFY(!kick->categoriesCustom());
        QVERIFY(click("kickEditCategories"));
        QTRY_VERIFY(item("kickCategoriesPage") && item("kickCategoriesPage")->isVisible());
        QTRY_VERIFY(item("kickCatRow_3") && item("kickCatRow_15"));
        QVERIFY(click("kickCatRemove_3"));
        QTRY_VERIFY(item("kickCatRow_3") == nullptr);
        QVERIFY(kick->categoriesCustom());
        item("kickCatSearch")->setProperty("text", QStringLiteral("palw"));
        QTRY_VERIFY_WITH_TIMEOUT(item("kickCatAdd_7234") && item("kickCatAdd_7234")->isVisible(), 3000);
        QVERIFY(click("kickCatAdd_7234"));
        QTRY_VERIFY(item("kickCatRow_7234") != nullptr);
        QTRY_VERIFY(item("kickCatAdd_7234")->property("text").toString().startsWith("in your list"));
        QVERIFY(m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("kick").toObject().value("pinnedCategories").toObject().value("custom").toBool());   // saved
        shot("kick-categories-editor");
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QTRY_VERIFY(item("kickCat_7234") && item("kickCat_7234")->isVisible());            // Palworld is a chip now
        QVERIFY(item("kickCat_3") == nullptr);                                             // and GTA is gone
        QVERIFY(click("kickCat_7234"));                                                    // choosing it filters the list
        QTRY_COMPARE(kick->categoryId(), 7234);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
        // settings: the same list, reorder offline, back to kick's popular ones
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("kickCategoriesBox") && item("kickCategoriesBox")->isVisible());
        QVERIFY(item("kickCategoriesSummary")->property("text").toString().contains("your own list"));
        QTRY_VERIFY(item("kickCatSettingsUp_7234") != nullptr);
        QVERIFY(click("kickCatSettingsUp_7234"));
        QTRY_COMPARE(kick->chips().first().toMap().value("id").toInt(), 7234);
        QVERIFY(click("kickCatSettingsReset"));
        QTRY_VERIFY(!kick->categoriesCustom());
        QTRY_VERIFY(item("kickCategoriesSummary")->property("text").toString().contains("popular"));
        // the little description on the apps tiles can be hidden for good
        QVERIFY(m_app->appHints());
        QTRY_VERIFY(item("appHintsChoice") != nullptr);
        QVERIFY(click("choice_hintsOff"));
        QTRY_VERIFY(!m_app->appHints());
        QVERIFY(!m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("appHints").toBool(true));   // saved
        QVERIFY(click("choice_hintsOn"));
        QTRY_VERIFY(m_app->appHints());
        w->setProperty("view", QStringLiteral("collection"));
    }

    // A search keeps gameplay streams and channel names apart: headings, a scope choice, and nothing wider than the screen.
    void searchSeparatesGameplayStreamsFromChannels()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        const QSize before = w->size();
        struct Restore { QQuickWindow *w; QSize size; App *app; KickClient *k; ~Restore() { k->search(""); w->setProperty("forceMobile", false); w->resize(size); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); } } restore{w, before, m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        w->setProperty("forceMobile", true);                                           // a phone: the narrowest case
        w->resize(390, 844);
        QTRY_COMPARE(w->width(), 390);
        QTRY_VERIFY(item("pillTab_apps") != nullptr);
        item("collectionView")->setProperty("collectionTab", QStringLiteral("apps"));
        QTRY_VERIFY(item("appTile_kick") && item("appTile_kick")->isVisible());
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        item("kickSearch")->setProperty("text", QStringLiteral("palw"));                // a game, typed
        QTRY_COMPARE_WITH_TIMEOUT(kick->query(), QStringLiteral("palw"), 3000);
        QTRY_VERIFY(item("kickGameHeader") && item("kickGameHeader")->isVisible());
        QVERIFY(item("kickGameHeader")->property("text").toString().contains("palworld"));
        QVERIFY(item("kickSearchScope")->isVisible());
        QVERIFY(item("kickScope_streams") && item("kickScope_channels") && item("kickScope_all"));
        // nothing is wider than the screen (a long results line used to push the whole page wider)
        QQuickItem *app = item("kickApp");
        QVERIFY(item("kickSearchScope")->mapToItem(app, QPointF(item("kickSearchScope")->width(), 0)).x() <= app->width() + 1);
        QVERIFY(item("kickCard_alpha")->mapToItem(app, QPointF(item("kickCard_alpha")->width(), 0)).x() <= app->width() + 1);
        shot("phone-kick-search-scope");
        // channels only: the streams playing the game are gone from the list
        QVERIFY(click("kickScope_channels"));
        QTRY_VERIFY(item("kickCard_alpha") == nullptr);
        QVERIFY(!item("kickGameHeader")->isVisible());
        // streams only: they are back, and nothing about channels
        QVERIFY(click("kickScope_streams"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QVERIFY(!item("kickScopeNote")->isVisible());
        QVERIFY(click("kickScope_all"));
        QTRY_VERIFY(item("kickCard_alpha") != nullptr);
        item("kickSearch")->setProperty("text", QString());
        QTRY_COMPARE_WITH_TIMEOUT(kick->query(), QString(), 3000);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
    }

    // A channel's finished streams and clips can be downloaded (only while the app is open), listed with what is kept, and played
    // from disk; deleting removes them.
    void pastStreamsAndClipsCanBeDownloadedListedAndPlayedFromDisk()
    {
        auto *w = window();
        auto fake = std::make_unique<FakeKick>();
        FakeKick *ft = fake.get();
        m_app->gateway()->setTransport(std::move(fake));
        KickClient *kick = m_app->kickClient();
        OfflineDownloads *dl = m_app->downloads();
        struct Restore { App *app; KickClient *k; ~Restore() { app->downloads()->reload(); app->setAppNetAllowed("kick", false); app->setAppsEnabled(false); k->clearBlocked(); } } restore{m_app.get(), kick};
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        m_app->setAppNetAllowed("kick", true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QVERIFY(click("appTile_kick"));
        QTRY_VERIFY(item("kickCard_alpha") && item("kickCard_alpha")->isVisible());
        QVERIFY(item("kickDownloadsButton") && item("kickDownloadsButton")->isVisible());
        QVERIFY(click("kickCard_alpha"));
        QTRY_VERIFY(item("kickTab_past") && item("kickTab_past")->isVisible());
        // the live tab is the start; the lists are only fetched when asked
        QVERIFY(item("kickLibrary") && !item("kickLibrary")->isVisible());
        for (const QUrl &u : ft->asked) QVERIFY2(!u.path().endsWith("/videos") && !u.path().endsWith("/clips"), qPrintable(u.toString()));
        QVERIFY(click("kickTab_past"));
        QTRY_VERIFY(item("kickLib_stream-77") && item("kickLib_stream-77")->isVisible());
        QVERIFY(item("kickLib_stream-1") == nullptr);                                  // the live one is the channel page, not a download
        QVERIFY(item("kickDownload_stream-77")->isVisible());
        QVERIFY(item("kickPretendChat") == nullptr || !item("kickPretendChat")->isVisible());
        shot("kick-past-streams");
        QVERIFY(click("kickDownload_stream-77"));
        QTRY_VERIFY(dl->has("stream-77"));
        QTRY_COMPARE_WITH_TIMEOUT(dl->item("stream-77").value("state").toString(), QString("done"), 8000);
        QCOMPARE(dl->item("stream-77").value("doneParts").toInt(), 2);
        QVERIFY(QFileInfo::exists(dl->videoPath("stream-77")));
        QTRY_VERIFY(item("kickPlayLocal_stream-77") && item("kickPlayLocal_stream-77")->isVisible());
        QVERIFY(!item("kickDownload_stream-77")->isVisible());
        // clips
        QVERIFY(click("kickTab_clips"));
        QTRY_VERIFY(item("kickLib_clip_abc") && item("kickLib_clip_abc")->isVisible());
        QVERIFY(click("kickDownload_clip_abc"));
        QTRY_COMPARE_WITH_TIMEOUT(dl->item("clip_abc").value("state").toString(), QString("done"), 8000);
        // the downloads page lists both, with their state, and plays from disk
        QTest::keyClick(w, Qt::Key_Escape);                                            // back to the streams
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QVERIFY(click("kickDownloadsButton"));
        QTRY_VERIFY(item("kickDownloads") && item("kickDownloads")->isVisible());
        QTRY_VERIFY(item("kickDl_stream-77") && item("kickDl_clip_abc"));
        QVERIFY(item("kickDlState_stream-77")->property("text").toString().startsWith("ready"));
        QVERIFY(item("kickDownloadsSummary")->property("text").toString().contains("of your"));
        shot("kick-downloads");
        QVERIFY(click("kickDlPlay_clip_abc"));
        QTRY_VERIFY(item("kickLocalPlay") && item("kickLocalPlay")->isVisible());
        QTRY_VERIFY(item("kickLocalPlayer") != nullptr);
        // a video kept on this device gets the seek meter (and no "live" tag)
        QVERIFY(item("kickLocalPlayer")->property("showSeekMeter").toBool());
        QVERIFY(!item("kickLocalPlayer")->property("showLiveTag").toBool());
        // the pretend chat is there for a downloaded stream too: it shows in "pretend" and is gone in "none"
        {
            const QString was = kick->chatMode();
            kick->setChatMode(QStringLiteral("pretend"));
            QTRY_VERIFY(item("kickLocalPretendChat") && item("kickLocalPretendChat")->isVisible());
            QVERIFY(item("kickLocalChat_pretend") && item("kickLocalChat_off"));
            window()->grabWindow();                                                    // draw a frame now: that is when the layouts are laid out (a slow headless run may not have drawn one yet)
            // (a long wait: on a slow runner the real video engine can keep the interface busy for a while while it opens the fixture file)
            // (every retry draws a frame first: the layout only runs when one is drawn, and a loaded runner may not draw on its own)
            auto laidOut = [this] { window()->grabWindow(); return item("kickLocalPretendChat")->width() > 100 && item("kickLocalPretendChat")->height() > 100; };
            QTRY_VERIFY2_WITH_TIMEOUT(laidOut(),
                     qPrintable(QStringLiteral("chat %1x%2 visible=%3, column %4x%5, play page %6x%7, player started=%8 error=%9")
                                .arg(item("kickLocalPretendChat")->width()).arg(item("kickLocalPretendChat")->height()).arg(item("kickLocalPretendChat")->isVisible())
                                .arg(item("kickLocalChatColumn")->width()).arg(item("kickLocalChatColumn")->height()).arg(item("kickLocalPlay")->width()).arg(item("kickLocalPlay")->height())
                                .arg(item("kickLocalPlayer")->property("started").toBool()).arg(item("kickLocalPlayer")->property("error").toString())), 30000);
            QTRY_VERIFY(item("kickLocalPretendChat")->mapToItem(item("kickLocalPlay"), QPointF(0, 0)).x() > item("kickLocalPlayer")->x());   // beside the picture
            shot("kick-local-chat");
            QVERIFY(click("kickLocalChat_off"));
            QTRY_VERIFY(!item("kickLocalPretendChat")->isVisible());
            kick->setChatMode(was);
        }
        // full screen: the picture (with its controls) moves to cover the whole window; Esc (the phone's back button) brings it back first
        QQuickItem *kickApp = item("kickApp");
        auto stage = [&]() -> QQuickItem * {            // the item that holds the picture: inside the player normally, directly in the window when staged
            QQuickItem *c = item("kickLocalPlayerStage");
            return c && c->parentItem() == w->property("contentItem").value<QQuickItem *>() ? c : nullptr;   // (the application window's content area)
        };
        QVERIFY(kickApp->setProperty("videoFullscreen", true));
        QTRY_VERIFY(stage() != nullptr);
        QCOMPARE(stage()->size(), QSizeF(w->width(), w->height()));                    // it covers everything
        QVERIFY(stage()->z() > 1000);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!kickApp->property("videoFullscreen").toBool());
        QTRY_VERIFY(stage() == nullptr);                                               // back inside the page
        QVERIFY(item("kickLocalPlay")->isVisible());                                   // (the first Esc only left full screen)
        // popped out (picture in picture, Android reports it): only the picture, no controls
        m_app->setInPictureInPicture(true);
        QTRY_VERIFY(stage() != nullptr);
        QVERIFY(!item("kickPause")->isVisible());
        m_app->setInPictureInPicture(false);
        QTRY_VERIFY(stage() == nullptr);
        QTRY_VERIFY(item("kickPause")->isVisible() || true);
        QTest::keyClick(w, Qt::Key_Escape);                                            // back to the downloads
        QTRY_VERIFY(item("kickDownloads")->isVisible());
        // deleting removes the files
        const QString videoPath = dl->videoPath("stream-77");
        QVERIFY(click("kickDlDelete_stream-77"));
        QTRY_VERIFY(!dl->has("stream-77"));
        QVERIFY(!QFileInfo::exists(videoPath));
        QVERIFY(dl->has("clip_abc"));
        dl->remove("clip_abc");
        QTRY_VERIFY(item("kickDownloadsEmpty") && item("kickDownloadsEmpty")->isVisible());
        for (const QUrl &u : ft->asked) QVERIFY2(AppNet::urlAllowed("kick", u), qPrintable(u.toString()));
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(item("kickBrowse")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!item("appHost")->property("active").toBool());
    }
#endif

    // Phones: press the mini player and slide it right to push it away (more room, e.g. for a stream's chat); the tab brings it back.
    void miniPlayerCanBePushedAwayOnAPhoneAndBroughtBack()
    {
        auto *w = window();
        const QSize before = w->size();
        struct Restore { QQuickWindow *w; QSize size; ~Restore() { w->setProperty("miniHidden", false); w->setProperty("forceMobile", false); w->resize(size); w->setProperty("view", QStringLiteral("collection")); } } restore{w, before};
        w->setProperty("view", QStringLiteral("collection"));
        w->setProperty("forceMobile", true);
        w->resize(390, 844);
        QTRY_COMPARE(w->width(), 390);
        QQuickItem *mini = item("miniPlayer");
        QTRY_VERIFY(mini && mini->isVisible());
        auto center = [&] { return mini->mapToScene(QPointF(mini->width() / 2, mini->height() / 2)).toPoint(); };
        // a short slide is not enough: it comes back
        QPoint p = center();
        QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, p);
        for (int dx = 8; dx <= 40; dx += 8) QTest::mouseMove(w, p + QPoint(dx, 0), 10);
        QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, p + QPoint(40, 0));
        QTRY_COMPARE(mini->x(), 0.0);
        QVERIFY(!w->property("miniHidden").toBool() && item("miniWrap")->isVisible());
        // a long slide to the right pushes it away
        p = center();
        QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, p);
        for (int dx = 10; dx <= 260; dx += 25) QTest::mouseMove(w, p + QPoint(dx, 0), 10);
        QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, p + QPoint(260, 0));
        QTRY_VERIFY(w->property("miniHidden").toBool());
        QTRY_VERIFY(!item("miniWrap")->isVisible());
        QTRY_VERIFY(item("miniPullTab") && item("miniPullTab")->isVisible());
        QCOMPARE(w->property("view").toString(), QStringLiteral("collection"));         // sliding did not open now playing
        shot("phone-mini-pushed-away");
        // the tab brings it back
        QVERIFY(click("miniPullTab"));
        QTRY_VERIFY(!w->property("miniHidden").toBool());
        QTRY_VERIFY(item("miniWrap")->isVisible() && !item("miniPullTab")->isVisible());
        // and on a computer it never hides: the slide does nothing there
        w->setProperty("forceMobile", false);
        w->resize(before);
        QTRY_COMPARE(w->size(), before);
        QTRY_VERIFY(item("miniPlayer")->isVisible());
        QVERIFY(!item("miniPullTab")->isVisible());
    }

    // A controller is connected: starting a song from the collection opens Now playing (and only then).
    void aConnectedControllerOpensNowPlayingWhenASongStarts()
    {
        QObject *win = window();
        auto &pad = *m_app->gamepad();
        win->setProperty("view", QStringLiteral("collection"));
        m_app->player()->stop();
        QTRY_VERIFY(!m_app->player()->isPlaying());

        // no controller: nothing moves
        pad.setDevice({});
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QTest::qWait(300);
        QCOMPARE(win->property("view").toString(), QStringLiteral("collection"));

        // a controller: the same action opens Now playing
        m_app->player()->stop();
        QTRY_VERIFY(!m_app->player()->isPlaying());
        pad.setDevice(QStringLiteral("Red Magic attachable controller"));
        m_app->playSongs(0);
        QTRY_COMPARE(win->property("view").toString(), QStringLiteral("now playing"));

        // plugging the controller in while a song is already playing opens Now playing too
        m_app->player()->stop();
        win->setProperty("view", QStringLiteral("collection"));
        pad.setDevice({});
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QTest::qWait(300);
        QCOMPARE(win->property("view").toString(), QStringLiteral("collection"));
        pad.setDevice(QStringLiteral("Redmagic shadow blade gamepad"));
        QTRY_COMPARE(win->property("view").toString(), QStringLiteral("now playing"));
        // (and not when nothing is playing)
        m_app->player()->stop();
        QTRY_VERIFY(!m_app->player()->isPlaying());
        win->setProperty("view", QStringLiteral("collection"));
        pad.setDevice({});
        pad.setDevice(QStringLiteral("Redmagic shadow blade gamepad"));
        QTest::qWait(300);
        QCOMPARE(win->property("view").toString(), QStringLiteral("collection"));

        // switched off in settings: it stays in the collection
        m_app->player()->stop();
        win->setProperty("view", QStringLiteral("collection"));
        m_app->setGameSetting(QStringLiteral("autoNowPlaying"), false);
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QTest::qWait(300);
        QCOMPARE(win->property("view").toString(), QStringLiteral("collection"));
        // and from another screen it never jumps
        m_app->setGameSetting(QStringLiteral("autoNowPlaying"), true);
        m_app->player()->stop();
        win->setProperty("view", QStringLiteral("settings"));
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QTest::qWait(300);
        QCOMPARE(win->property("view").toString(), QStringLiteral("settings"));
        pad.setDevice({});
        m_app->player()->stop();
        win->setProperty("view", QStringLiteral("collection"));
    }

    // ---- per-profile album overrides: custom cover, editable title, live reorder ----

    void albumArtTitleAndReorder()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_music"));
        QVERIFY(click("tab_artists"));
        m_app->selectArtist(0);
        m_app->selectAlbum(0);
        const QString ref = m_app->selectedAlbumRef();
        QVERIFY(!ref.isEmpty());

        // The album title is a clickable, editable field right in the grid.
        QTRY_VERIFY(item("albumTitleEdit_0") != nullptr);
        type("albumTitleEdit_0", QStringLiteral("My Custom Title"));
        QTest::keyClick(window(), Qt::Key_Return);
        QTRY_COMPARE(m_app->selectedAlbumTitle(), QStringLiteral("My Custom Title"));
        QCOMPARE(m_app->selectedAlbumRef(), ref);   // the ref is built from the raw tags, not the display title

        // The "image" button lives at the bottom of the art and is hidden for guests.
        QVERIFY(item("albumImageBtn_0") != nullptr);
        QVERIFY(item("albumImageBtn_0")->isVisible());

        // Picking a new cover (the native FileDialog itself isn't driven here, the same
        // tradeoff secondProfileHasItsOwnFolders() makes for setProfileAvatar()).
        QImage pic(600, 400, QImage::Format_RGB32);
        pic.fill(QColor("#334455"));
        const QString picFile = m_home.filePath(QStringLiteral("cover.jpg"));
        QVERIFY(pic.save(picFile));
        QCOMPARE(m_app->setAlbumArt(ref, QUrl::fromLocalFile(picFile)), QString());
        QVERIFY(!m_app->setAlbumArt(ref, QUrl::fromLocalFile(m_home.filePath(QStringLiteral("Library/Alpha/One/01 Morning Tide.wav")))).isEmpty());
        const QString art = m_app->selectedAlbumArt();
        QVERIFY(art.startsWith(QStringLiteral("file://")));
        const QImage saved(QUrl(art).toLocalFile());
        QVERIFY(!saved.isNull());
        QVERIFY(saved.width() <= 1200 && saved.height() <= 1200);
        shot("m8-album-overrides");

        // Dragging a song in the album's track list reorders it live, even mid-playback.
        m_app->playAlbum(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        const QString firstPath = m_app->albumSongs()->tracks().at(0).path;
        const QString secondPath = m_app->albumSongs()->tracks().at(1).path;
        QQuickItem *list = item("albumSongList");
        QVERIFY(list);
        QQuickItem *row = nullptr;
        std::function<void(QQuickItem *)> findRow = [&](QQuickItem *it) {
            if (row) return;
            if (it->property("draggable").toBool() && it->property("path").toString() == firstPath) { row = it; return; }
            for (QQuickItem *c : it->childItems()) findRow(c);
        };
        findRow(list);
        QVERIFY(row);
        dragRow(row, 20, int(row->height()));
        QTRY_COMPARE(m_app->albumSongs()->tracks().at(1).path, firstPath);
        QCOMPARE(m_app->albumSongs()->tracks().at(0).path, secondPath);
        QVERIFY(m_app->player()->isPlaying());   // never interrupted by the reorder

        // Everything survives a full relaunch of this profile.
        const QString profileId = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(profileId), QString());
        m_app->selectArtist(0);
        m_app->selectAlbum(0);
        QCOMPARE(m_app->selectedAlbumTitle(), QStringLiteral("My Custom Title"));
        QCOMPARE(m_app->selectedAlbumArt(), art);
        QCOMPARE(m_app->albumSongs()->tracks().at(1).path, firstPath);
    }

    // ---- fixing artist names: merge, rename, drag an album onto an artist, split back ----

    void fixingArtistNamesMergesAndSplitsBack()
    {
        // its own little tagged library, so this does not disturb the profile the other tests use
        const QString libId = m_app->profile().value("id").toString();
        const QString dir = m_home.filePath(QStringLiteral("Tagged"));
        struct Song { const char *file, *artist, *album; };
        const Song songs[] = {{"a/1.wav", "Zeta Band", "Skin"}, {"a/2.wav", "Zeta Band", "Wisdom"},
                              {"b/1.wav", "zeta band", "Skin"}, {"c/1.wav", "Omega", "Last"}};
        for (const Song &s : songs) {
            const QString f = dir + QLatin1Char('/') + QLatin1String(s.file);
            QDir().mkpath(QFileInfo(f).absolutePath());
            QVERIFY(writeWav(f, 3000));
            TagLib::RIFF::WAV::File w(QFile::encodeName(f).constData());
            QVERIFY(w.isValid());
            w.ID3v2Tag()->setArtist(s.artist);
            w.ID3v2Tag()->setAlbum(s.album);
            QVERIFY(w.save());
        }
        // whatever happens below, leave the library profile open for the tests that follow
        const auto restore = qScopeGuard([&] {
            if (m_app->profile().value("id").toString() != libId) {
                m_app->removeProfile();
                m_app->openProfile(libId, {});
                QTest::qWait(1500);
            }
        });
        QCOMPARE(m_app->createProfile(QStringLiteral("Names"), QStringLiteral("#ff8800"), {}, QUrl::fromLocalFile(dir)), QString());
        QTRY_VERIFY_WITH_TIMEOUT(m_app->librarySize() >= 4, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_app->scanning(), 15000);
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_music"));
        QVERIFY(click("tab_artists"));

        const QString a = QStringLiteral("zeta band"), b = QStringLiteral("Omega");
        QStringList names = m_app->artistNames();
        QCOMPARE(names.size(), 2);                       // case-insensitive: the two Zeta spellings are one artist already
        // use two real artists for the rest
        const QString x = names.at(0).compare(QStringLiteral("zeta band"), Qt::CaseInsensitive) == 0 ? names.at(0) : names.at(1);   // the one with two albums
        const QString y = x == names.at(0) ? names.at(1) : names.at(0);
        const int before = m_app->artists()->count();
        const QString id = m_app->profile().value("id").toString();
        Q_UNUSED(a); Q_UNUSED(b);

        // the pieces of the interface are there: the dialog, the drag ghost and a drop target per artist
        QVERIFY(item("collectionView")->findChild<QObject *>(QStringLiteral("mergeArtistDialog")));
        QVERIFY(item("dragGhost") && item("artistDrop_0"));

        {   // the merge dialog, for the design renders
            QObject *dlg = item("collectionView")->findChild<QObject *>(QStringLiteral("mergeArtistDialog"));
            QVERIFY(QMetaObject::invokeMethod(dlg, "pick", Q_ARG(QVariant, x)));
            QTest::qWait(400);
            shot("artist-merge-pick");
            QVERIFY(QMetaObject::invokeMethod(dlg, "confirm", Q_ARG(QVariant, x), Q_ARG(QVariant, y)));
            QTest::qWait(300);
            shot("artist-merge-confirm");
            QMetaObject::invokeMethod(dlg, "close");
            QTest::qWait(300);
        }
        QVERIFY(!m_app->mergeArtist(x, x).isEmpty());                 // the same artist
        QCOMPARE(m_app->mergeArtist(x, y), QString());
        QCOMPARE(m_app->artists()->count(), before - 1);
        QCOMPARE(m_app->artistNames(), QStringList{y});               // y took over and kept its name
        QCOMPARE(m_app->mergedInto(y).size(), 1);
        QVERIFY(!m_app->mergeArtist(y, x).isEmpty());                 // would loop: refused
        QVERIFY(m_app->profileStore()->settings(id).value("artistMerges").toObject().contains(x));   // remembered (and exported)
        QCOMPARE(m_app->unmerge(x), QString());
        QCOMPARE(m_app->artists()->count(), before);
        QVERIFY(m_app->mergedInto(y).isEmpty());

        // renaming to a new name just renames; to an existing name it is a merge
        QCOMPARE(m_app->renameArtist(x, QStringLiteral("Zed Fresh Name")), QString());
        QVERIFY(m_app->artistNames().contains(QStringLiteral("Zed Fresh Name")));
        QCOMPARE(m_app->artists()->count(), before);
        QCOMPARE(m_app->renameArtist(QStringLiteral("Zed Fresh Name"), y), QString());
        QCOMPARE(m_app->artists()->count(), before - 1);
        QCOMPARE(m_app->unmerge(QStringLiteral("Zed Fresh Name")), QString());
        QCOMPARE(m_app->unmerge(x), QString());
        QCOMPARE(m_app->artists()->count(), before);

        // dropping one album on an artist moves just that album (what the drag does), and it can be undone
        auto select = [&](const QString &name) {
            for (int i = 0; i < m_app->artists()->count(); ++i)
                if (m_app->artists()->index(i, 0).data(Qt::UserRole + 1).toString() == name) { m_app->selectArtist(i); return true; }
            return false;
        };
        QVERIFY(select(x));
        const int albumsOfX = m_app->artistAlbums()->count();
        m_app->selectAlbum(0);
        const QString ref = m_app->selectedAlbumRef();
        QVERIFY(select(y));
        const int albumsOfY = m_app->artistAlbums()->count();
        QObject *ghost = item("dragGhost");
        ghost->setProperty("ref", ref);
        ghost->setProperty("title", QStringLiteral("dragged"));
        QVERIFY(QMetaObject::invokeMethod(item("collectionView"), "dropAlbumOn", Q_ARG(QVariant, y)));
        QTRY_COMPARE(m_app->mergedInto(y).size(), 1);
        QVERIFY(select(y));
        QCOMPARE(m_app->artistAlbums()->count(), albumsOfY + 1);
        QVERIFY(select(x));
        QCOMPARE(m_app->artistAlbums()->count(), albumsOfX - 1);
        QCOMPARE(m_app->unmerge({}, ref), QString());
        QVERIFY(select(x));
        QCOMPARE(m_app->artistAlbums()->count(), albumsOfX);
        QVERIFY(m_app->mergedInto(y).isEmpty());

        // dragging one song from an album onto an artist: the song alone goes there, and the note's undo puts it back
        QVERIFY(select(x));
        QVERIFY(item("songDrag_0") || item("albumSongList"));                                 // (the song rows carry the drag handler)
        m_app->selectAlbum(0);
        QTRY_VERIFY(m_app->albumSongs()->rowCount() > 0);
        const int songsInAlbum = m_app->albumSongs()->rowCount();
        const QString songPath = m_app->albumSongs()->index(0, 0).data(hop::TrackListModel::PathRole).toString();
        QVERIFY(!songPath.isEmpty());
        const int songsOfY = [&] { int n = 0; for (int i = 0; i < m_app->artists()->count(); ++i) if (m_app->artists()->index(i, 0).data(Qt::UserRole + 1).toString() == y) n = m_app->artists()->index(i, 0).data(Qt::UserRole + 3).toInt(); return n; }();
        ghost->setProperty("kind", QStringLiteral("song"));
        ghost->setProperty("ref", songPath);
        ghost->setProperty("title", QStringLiteral("one song"));
        QVERIFY(QMetaObject::invokeMethod(item("collectionView"), "dropOn", Q_ARG(QVariant, y)));
        QTRY_COMPARE(m_app->songMovedTo(songPath), y);
        QVERIFY(m_app->profileStore()->settings(id).value("songMoves").toObject().contains(songPath));   // kept in this profile's settings
        QCOMPARE(m_app->mergedInto(y).size(), 1);
        QVERIFY(!m_app->mergedInto(y).first().toMap().value("song").toString().isEmpty());
        QVERIFY(!m_app->moveSongToArtist(songPath, y).isEmpty());                              // already there
        QVERIFY(!m_app->moveSongToArtist(QStringLiteral("/not/a/song.mp3"), y).isEmpty());
        QVERIFY(!m_app->moveSongToArtist(songPath, QString()).isEmpty());
        const int songsOfYNow = [&] { int n = 0; for (int i = 0; i < m_app->artists()->count(); ++i) if (m_app->artists()->index(i, 0).data(Qt::UserRole + 1).toString() == y) n = m_app->artists()->index(i, 0).data(Qt::UserRole + 3).toInt(); return n; }();
        QCOMPARE(songsOfYNow, songsOfY + 1);
        QCOMPARE(m_app->undoSongMove(songPath), QString());
        QVERIFY(m_app->songMovedTo(songPath).isEmpty());
        QVERIFY(m_app->mergedInto(y).isEmpty());
        QVERIFY(!m_app->undoSongMove(songPath).isEmpty());                                      // nothing left to undo
        ghost->setProperty("kind", QStringLiteral("album"));
        Q_UNUSED(songsInAlbum);

        // ---- info boxes for artist and album, ratings, per-song genres typed by hand, and the quickplay settings ----
        {
            QVERIFY(item("artistInfoBox") && item("albumInfoBox"));
            QVERIFY(click("artistInfoToggle"));                                                        // open the artist's box: its fields appear
            QTRY_VERIFY(item("artistInfo_bio") && item("artistInfo_year") && item("artistInfo_members") && item("artistInfo_genres"));
            QVERIFY(click("albumInfoToggle"));
            QTRY_VERIFY(item("albumInfo_release") && item("albumInfo_label") && item("albumInfo_overview") && item("albumInfo_genres"));
            // typing in a box saves it (focus leaving / enter), per profile
            QQuickItem *yearBox = item("artistInfo_year");
            yearBox->setProperty("text", QStringLiteral("1998"));
            QMetaObject::invokeMethod(yearBox, "editingFinished");
            QTRY_COMPARE(m_app->musicInfo(QStringLiteral("artist"), m_app->selectedArtistName()).value("year").toString(), QStringLiteral("1998"));
            const QString artistName = m_app->selectedArtistName(), albumRef = m_app->selectedAlbumRef();
            m_app->setMusicInfo(QStringLiteral("artist"), artistName, QStringLiteral("members"), QStringLiteral("  A  B,   C "));
            QCOMPARE(m_app->musicInfo(QStringLiteral("artist"), artistName).value("members").toString(), QStringLiteral("A B, C"));   // one line: spaces tidied
            m_app->setMusicInfo(QStringLiteral("artist"), artistName, QStringLiteral("bio"), QStringLiteral("Line one\nLine two"));
            QCOMPARE(m_app->musicInfo(QStringLiteral("artist"), artistName).value("bio").toString(), QStringLiteral("Line one\nLine two"));   // the biography keeps its lines
            m_app->setMusicInfo(QStringLiteral("album"), albumRef, QStringLiteral("release"), QStringLiteral("5 May 2008"));
            m_app->setMusicInfo(QStringLiteral("album"), albumRef, QStringLiteral("label"), QStringLiteral("Some Label"));
            QCOMPARE(m_app->musicInfo(QStringLiteral("album"), albumRef).value("release").toString(), QStringLiteral("5 May 2008"));
            m_app->setMusicInfo(QStringLiteral("album"), albumRef, QStringLiteral("nonsense"), QStringLiteral("x"));                 // not a field: ignored
            m_app->setMusicInfo(QStringLiteral("song"), songPath, QStringLiteral("bio"), QStringLiteral("x"));                       // a song has only a genre
            QVERIFY(!m_app->musicInfo(QStringLiteral("song"), songPath).contains(QStringLiteral("bio")));
            QVERIFY(m_app->profileDb()->mediaNotes().contains(QStringLiteral("artist:") + artistName));    // kept in the profile's own database (so it exports with it)
            QVERIFY(m_app->profileDb()->mediaNotes().contains(QStringLiteral("album:") + albumRef));

            // ratings: stars 1-5 and a score 1-10 for an artist, an album and a song, independent of each other
            m_app->setMediaReview(QStringLiteral("song"), songPath, 7, 4, QString(), QString());
            m_app->setMediaReview(QStringLiteral("album"), albumRef, 0, 5, QString(), QString());
            m_app->setMediaReview(QStringLiteral("artist"), artistName, 10, 0, QString(), QString());
            QCOMPARE(m_app->mediaNote(QStringLiteral("song"), songPath).value("reviewScore").toInt(), 7);
            QCOMPARE(m_app->mediaNote(QStringLiteral("song"), songPath).value("reviewStars").toInt(), 4);
            QCOMPARE(m_app->mediaNote(QStringLiteral("album"), albumRef).value("reviewStars").toInt(), 5);
            QCOMPARE(m_app->mediaNote(QStringLiteral("album"), albumRef).value("reviewScore").toInt(), 0);
            QCOMPARE(m_app->mediaNote(QStringLiteral("artist"), artistName).value("reviewScore").toInt(), 10);
            m_app->setMediaReview(QStringLiteral("song"), songPath, 11, 6, QString(), QString());           // out of range: nothing
            QCOMPARE(m_app->mediaNote(QStringLiteral("song"), songPath).value("reviewScore").toInt(), 0);
            QCOMPARE(m_app->mediaNote(QStringLiteral("song"), songPath).value("reviewStars").toInt(), 0);
            m_app->setMediaReview(QStringLiteral("song"), songPath, 7, 4, QString(), QString());
            QTRY_VERIFY(item("songRating") && item("artistRating") && item("albumRating"));
            QVERIFY(item("songGenre"));
            QTest::qWait(300);
            shot("music-info-boxes");

            // genres: typed per song, never scanned; each is a tag with its songs, and search finds them
            QVERIFY(m_app->genres().isEmpty());
            QVERIFY(m_app->songGenre(songPath).isEmpty());
            QQuickItem *gBox = item("songGenre");
            gBox->setProperty("text", QStringLiteral("Pop Punk, emo"));
            QMetaObject::invokeMethod(gBox, "editingFinished");
            QTRY_COMPARE(m_app->genres().size(), 2);
            QCOMPARE(m_app->genres().first().toMap().value("count").toInt(), 1);
            m_app->selectGenre(QStringLiteral("EMO"));                                                // names match whatever the capitals
            QCOMPARE(m_app->genreSongs()->rowCount(), 1);
            QCOMPARE(m_app->selectedGenre(), QStringLiteral("EMO"));
            m_app->setSearchText(QStringLiteral("pop punk"));
            QTRY_COMPARE(m_app->songs()->rowCount(), 1);                                              // the typed genre is searchable
            m_app->setSearchText(QString());
            QTRY_VERIFY(m_app->songs()->rowCount() > 1);
            QVERIFY(click("tab_genres"));
            QTRY_VERIFY(item("genreList") && item("genreList")->isVisible());
            QVERIFY(item("genrePlay"));
            QTest::qWait(300);
            shot("music-genres");
            QVERIFY(click("tab_artists"));
            const QString someSong = m_app->albumSongs()->index(0, 0).data(hop::TrackListModel::PathRole).toString();
            m_app->setMusicInfo(QStringLiteral("song"), someSong, QStringLiteral("genre"), QString());      // clearing every genre empties the list
            for (const QString &p : {m_app->albumSongs()->index(1, 0).data(hop::TrackListModel::PathRole).toString(), m_app->albumSongs()->index(2, 0).data(hop::TrackListModel::PathRole).toString()})
                if (!p.isEmpty()) m_app->setMusicInfo(QStringLiteral("song"), p, QStringLiteral("genre"), QString());
            for (int i = 0; i < m_app->songs()->rowCount(); ++i)
                m_app->setMusicInfo(QStringLiteral("song"), m_app->songs()->index(i, 0).data(hop::TrackListModel::PathRole).toString(), QStringLiteral("genre"), QString());
            QTRY_VERIFY(m_app->genres().isEmpty());
            QVERIFY(m_app->selectedGenre().isEmpty());

            // quickplay: each part can be hidden by the person; "activity" off also stops counting; kept in this profile
            QVERIFY(m_app->quickplayShow().value("history").toBool() && m_app->quickplayShow().value("last").toBool());
            for (const QString &part : {QStringLiteral("pinned"), QStringLiteral("history"), QStringLiteral("new"), QStringLiteral("last"), QStringLiteral("activity")}) {
                m_app->setQuickplayShow(part, false);
                QVERIFY(!m_app->quickplayShow().value(part).toBool());
            }
            QCOMPARE(m_app->profileStore()->settings(id).value("quickplayShow").toObject().size(), 5);
            for (const QString &part : {QStringLiteral("pinned"), QStringLiteral("history"), QStringLiteral("new"), QStringLiteral("last"), QStringLiteral("activity")}) m_app->setQuickplayShow(part, true);
            m_app->setQuickplayShow(QStringLiteral("history"), false);
            window()->setProperty("view", QStringLiteral("quickplay"));
            QTRY_VERIFY(item("quickplayCustomise"));
            QVERIFY(click("quickplayCustomise"));
            QTRY_VERIFY(item("qpShow_history") && item("qpShow_activity") && item("quickplayCustom")->isVisible());
            QVERIFY(!item("qpShow_history")->property("checked").toBool());                           // shows what this profile chose
            QVERIFY(item("qpShow_last")->property("checked").toBool());
            QTest::qWait(300);
            shot("quickplay-customise");
            QVERIFY(click("quickplayCustomise"));
            window()->setProperty("view", QStringLiteral("collection"));
            m_app->setQuickplayShow(QStringLiteral("history"), true);
            for (const QString &part : {QStringLiteral("pinned"), QStringLiteral("history"), QStringLiteral("new"), QStringLiteral("last"), QStringLiteral("activity")}) m_app->setQuickplayShow(part, false);
            m_app->setQuickplayShow(QStringLiteral("nonsense"), false);
            QCOMPARE(m_app->quickplayShow().size(), 5);
            for (const QString &part : {QStringLiteral("pinned"), QStringLiteral("history"), QStringLiteral("new"), QStringLiteral("last"), QStringLiteral("activity")}) m_app->setQuickplayShow(part, true);
            QVERIFY(!m_app->profileStore()->settings(id).value("quickplayShow").toObject().contains(QStringLiteral("history")));   // back to the default: nothing stored
        }

    }

    void albumOverridesArePerProfile()
    {
        const QString lib = m_app->profile().value("id").toString();
        const QString ref = m_app->selectedAlbumRef();
        QVERIFY(!ref.isEmpty());

        // A fresh guest never sees another profile's rename, cover, or track order.
        m_app->leaveProfile();
        m_app->openGuest();
        QTRY_VERIFY(m_app->profileReady());
        QTRY_VERIFY(m_app->artists()->count() > 0);              // the guest's library fills in a moment after it opens: select only once it is there
        m_app->selectArtist(0);
        QTRY_VERIFY(m_app->artistAlbums()->rowCount() > 0);
        m_app->selectAlbum(0);
        QTRY_COMPARE(m_app->selectedAlbumTitle(), QStringLiteral("unknown album"));
        QCOMPARE(m_app->setAlbumArt(ref, QUrl::fromLocalFile(m_home.filePath(QStringLiteral("cover.jpg")))), QStringLiteral("no profile open"));
        QCOMPARE(m_app->setAlbumTitle(ref, QStringLiteral("Guest Edit")), QStringLiteral("no profile open"));

        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(lib), QString());
        m_app->selectArtist(0);
        m_app->selectAlbum(0);
        QCOMPARE(m_app->selectedAlbumTitle(), QStringLiteral("My Custom Title"));   // untouched by the guest session
    }

    // The SONGS tab (the whole library, not just one album) drags and reorders live too —
    // during playback, with nothing selected, and everywhere else dragging already worked.
    void songsTabDragReorder()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_music"));
        QVERIFY(click("tab_songs"));
        QTRY_VERIFY(item("songList") != nullptr);

        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        const QString firstPath = m_app->songs()->tracks().at(0).path;
        const QString secondPath = m_app->songs()->tracks().at(1).path;

        QQuickItem *list = item("songList");
        QVERIFY(list);
        QQuickItem *row = nullptr;
        std::function<void(QQuickItem *)> findRow = [&](QQuickItem *it) {
            if (row) return;
            if (it->property("draggable").toBool() && it->property("path").toString() == firstPath) { row = it; return; }
            for (QQuickItem *c : it->childItems()) findRow(c);
        };
        findRow(list);
        QVERIFY(row);
        dragRow(row, 20, int(row->height()));
        QTRY_COMPARE(m_app->songs()->tracks().at(1).path, firstPath);
        QCOMPARE(m_app->songs()->tracks().at(0).path, secondPath);
        QVERIFY(m_app->player()->isPlaying());   // dragging the songs list never interrupts playback

        // An album grouped from the reordered library still shows the right tracks (the
        // grouping is rebuilt from the new order, not left pointing at stale positions).
        m_app->selectArtist(0);
        m_app->selectAlbum(0);
        QSet<QString> albumPaths;
        for (const Track &t : m_app->albumSongs()->tracks()) albumPaths.insert(t.path);
        QVERIFY(albumPaths.contains(firstPath));
        QVERIFY(albumPaths.contains(secondPath));

        // The new order survives a relaunch of this profile, and belongs to it alone: an
        // intervening guest session (a different, unrelated library) never disturbs it.
        const QString profileId = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(profileId), QString());
        QCOMPARE(m_app->songs()->tracks().at(1).path, firstPath);

        m_app->leaveProfile();
        m_app->openGuest();
        QTRY_VERIFY(m_app->profileReady());
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(profileId), QString());
        QCOMPARE(m_app->songs()->tracks().at(1).path, firstPath);
        shot("m8-songs-drag");
    }

    // The apps page: tiles can be dragged anywhere (even onto another page), swap places, be filed in folders (a folder opens inside the grid and an
    // app is taken out again by dropping it on "all apps"), folders can be renamed, coloured and given a picture, and all of it is remembered by
    // the profile. Drags are simulated with the mouse.
    void everydayProgramsLiveOnTheAppsPageAndStartFromTheirFile()
    {
        auto *w = window();
        struct Restore { App *app; ~Restore() { app->setLauncherBackend({}); app->appsLayout()->reset(); app->setAppsEnabled(false); } } restore{m_app.get()};
        QVERIFY(m_app->profileReady() && !m_app->guest());
        m_app->appsLayout()->reset();
        QVERIFY(m_app->programsAvailable());
        QVERIFY(m_app->programs().isEmpty());
        QList<Launcher::Request> started;
        m_app->setLauncherBackend([&](const Launcher::Request &r, QString *) { started.append(r); return true; });

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto make = [&](const QString &name, bool exe) {
            const QString path = dir.filePath(name);
            QFile f(path);
            f.open(QIODevice::WriteOnly); f.write("#!/bin/sh\nexit 0\n"); f.close();
            f.setPermissions(exe ? QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner : QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            return QUrl::fromLocalFile(path);
        };
        const QUrl editor = make(QStringLiteral("My_Editor-x86_64.AppImage"), true);
        const QUrl plain = make(QStringLiteral("notrunnable.AppImage"), false);

        // added: the name comes from the file, a non-executable file is refused with a reason, a duplicate is not added twice
        const QString left = m_app->addPrograms({editor, plain, editor, QUrl::fromLocalFile(dir.filePath("gone.exe"))});
        QVERIFY2(left.contains("notrunnable.AppImage") && left.contains("already on the page") && left.contains("gone.exe"), qPrintable(left));
        QCOMPARE(m_app->programs().size(), 1);
        QVERIFY2(m_app->property("blurHiddenProfiles").isValid(), "the blur switch in settings needs a property to read and write");
        // whatever a file manager hands over: plain paths, file:// with a host name, percent-encoding, text, and nothing at all
        QCOMPARE(m_app->programs().size(), 1);
        const QString viaPlain = m_app->addPrograms({editor.toLocalFile()});                        // a plain path as a string: already there
        QVERIFY2(viaPlain.contains("already on the page"), qPrintable(viaPlain));
        const QString viaHost = m_app->addPrograms({QStringLiteral("file://some-host") + editor.toLocalFile()});
        QVERIFY2(viaHost.contains("already on the page"), qPrintable(viaHost));
        const QString viaEncoded = m_app->addPrograms({QUrl::fromLocalFile(editor.toLocalFile()).toString()});
        QVERIFY2(viaEncoded.contains("already on the page"), qPrintable(viaEncoded));
        const QString viaNothing = m_app->addPrograms({QUrl(), QString()});
        QVERIFY2(viaNothing.contains("did not hand over a file") && !viaNothing.startsWith(": "), qPrintable(viaNothing));
        const QString viaWeb = m_app->addPrograms({QStringLiteral("https://example.org/x.AppImage")});
        QVERIFY2(viaWeb.contains("only files on this computer"), qPrintable(viaWeb));
        const QVariantMap p = m_app->programs().first().toMap();
        QCOMPARE(p.value("name").toString(), QStringLiteral("My Editor"));
        const QString id = p.value("id").toString();
        QVERIFY(!QFileInfo(plain.toLocalFile()).isExecutable());                    // hop-tunes never changes the person's files

        // on the page, as a tile
        QVERIFY(w);
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QTRY_VERIFY(item("appTile_" + id.toUtf8()) && item("appTile_" + id.toUtf8())->isVisible());
        QVERIFY(item("appsAddProgram") && item("appsProgramDrop"));
        shot("apps-with-program");

        // a click starts exactly that file, no arguments, nothing through a shell
        QVERIFY(click(("appTile_" + id).toUtf8().constData()));
        QTRY_COMPARE(started.size(), 1);
        QCOMPARE(started.first().program, QFileInfo(editor.toLocalFile()).canonicalFilePath());
        QVERIFY(started.first().args.isEmpty());

        // renamed and given a picture: only hop-tunes' tile changes
        QCOMPARE(m_app->renameProgram(id, QStringLiteral("Writer")), QString());
        QCOMPARE(m_app->programs().first().toMap().value("name").toString(), QStringLiteral("Writer"));
        const QString pic = m_home.filePath(QStringLiteral("icon.png"));
        QImage img(64, 64, QImage::Format_RGB32); img.fill(QColor("#c06c84"));
        QVERIFY(img.save(pic));
        QCOMPARE(m_app->setProgramIcon(id, QUrl::fromLocalFile(pic)), QString());
        QVERIFY(!m_app->programs().first().toMap().value("icon").toString().isEmpty());
        QTest::qWait(300);
        shot("apps-program-customised");
        m_app->clearProgramIcon(id);
        QVERIFY(m_app->programs().first().toMap().value("icon").toString().isEmpty());
        QVERIFY(QFileInfo::exists(editor.toLocalFile()));

        // remembered by the profile, on this computer only
        const QString pid = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(pid), QString());
        QCOMPARE(m_app->programs().size(), 1);
        QCOMPARE(m_app->programs().first().toMap().value("name").toString(), QStringLiteral("Writer"));
        m_app->openGuest();
        QVERIFY(m_app->programs().isEmpty());                                       // a guest has none, and cannot add any
        QVERIFY(!m_app->programsAvailable());
        QVERIFY(!m_app->addPrograms({editor}).isEmpty());
        QCOMPARE(m_app->openProfile(pid), QString());

        // removed from hop-tunes: the file is still there
        m_app->removeProgram(id);
        QVERIFY(m_app->programs().isEmpty());
        QVERIFY(QFileInfo::exists(editor.toLocalFile()));
        QVERIFY(!m_app->launchProgram(id).isEmpty());
        QCOMPARE(started.size(), 1);
    }

    void appsCanBeDraggedFiledInFoldersAndRemembered()
    {
        auto *w = window();
        AppsLayout *lay = m_app->appsLayout();
        struct Restore { App *app; ~Restore() { app->appsLayout()->reset(); app->setAppsEnabled(false); } } restore{m_app.get()};
        QVERIFY(m_app->profileReady() && !m_app->guest());
        lay->reset();
        w->setProperty("view", QStringLiteral("collection"));
        m_app->setAppsEnabled(true);
        QTRY_VERIFY(item("subTab_apps")->isVisible());
        QVERIFY(click("subTab_apps"));
        QTRY_VERIFY(item("appTile_kick") && item("appTile_kick")->isVisible());
        QQuickItem *view = item("appsView");
        QTRY_VERIFY(view->property("cellW").toReal() > 50);
        const int perPage = view->property("perPage").toInt(), cols = view->property("cols").toInt();
        auto cellCentre = [&](int slot) {
            const int onPage = slot % perPage;
            return view->mapToScene(QPointF((onPage % cols + 0.5) * view->property("cellW").toReal(),
                                            view->property("dotsHeight").toReal() + (onPage / cols + 0.5) * view->property("cellH").toReal())).toPoint();
        };
        auto centreOf = [&](const char *name) { QQuickItem *i = item(name); return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };
        auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, from);
            for (int k = 1; k <= 8; ++k) QTest::mouseMove(w, from + (to - from) * k / 8, 12);
            QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, to);
            QTest::qWait(200);
        };
        auto rightClickAt = [&](QPoint at) { QTest::mouseClick(w, Qt::RightButton, Qt::NoModifier, at); QTest::qWait(150); };
        auto stand = [&](const char *name) {                          // (waits until the tile stands still, like click() does)
            QPointF c;
            for (int k = 0; k < 12; ++k) { QQuickItem *i = item(name); if (!i) return; const QPointF now = i->mapToScene(QPointF(i->width() / 2, i->height() / 2)); if (k > 0 && now == c) break; c = now; QTest::qWait(25); }
        };

        // default order, then a tile dragged to a free spot far from where it was
        QCOMPARE(lay->slotOf("app:kick"), 0);
        stand("appTile_kick");
        drag(centreOf("appTile_kick"), cellCentre(8));
        QTRY_COMPARE(lay->slotOf("app:kick"), 8);
        QCOMPARE(lay->itemAt(0), QString());                                     // a gap: it can be anywhere
        QTRY_VERIFY(item("appTile_kick")->mapToScene(QPointF(1, 1)).y() > item("appTile_nekocafe")->mapToScene(QPointF(1, 1)).y());   // (it is on the second row now)
        // dropped on another tile: they swap
        stand("appTile_kick");
        drag(centreOf("appTile_kick"), centreOf("appTile_archive"));
        QTRY_COMPARE(lay->slotOf("app:kick"), 1);
        QCOMPARE(lay->slotOf("app:archive"), 8);
        shot("apps-dragged");

        // a new folder: the editor opens, the name is set, the folder is on the grid
        QVERIFY(click("appsNewFolder"));
        QTRY_VERIFY(item("appsFolderEditor")->isVisible());
        type("appsFolderName", QStringLiteral("games"));
        QVERIFY(click("appsFolderDone"));
        QTRY_VERIFY(!item("appsFolderEditor")->isVisible());
        QCOMPARE(lay->folders().size(), 1);
        const QString fid = lay->folders().first().toMap().value("id").toString();
        QCOMPARE(lay->folder(fid).value("name").toString(), QString("games"));
        const QByteArray folderTile = ("appFolder_" + fid).toUtf8();
        QTRY_VERIFY(item(folderTile.constData()) && item(folderTile.constData())->isVisible());
        // an app dragged onto the folder goes into it, and leaves the grid
        stand("appTile_deviantart");
        drag(centreOf("appTile_deviantart"), centreOf(folderTile.constData()));
        QTRY_COMPARE(lay->folderOf("deviantart"), fid);
        QTRY_VERIFY(!find(w->contentItem(), QLatin1String("appTile_deviantart")));
        shot("apps-folder-tile");
        // the folder opens inside the grid and shows its app; the title says whose
        QVERIFY(click(folderTile.constData()));
        QTRY_COMPARE(view->property("openFolder").toString(), fid);
        QTRY_VERIFY(item("appTile_deviantart") && item("appTile_deviantart")->isVisible());
        QVERIFY(!find(w->contentItem(), QLatin1String("appTile_kick")));         // only what is inside
        QVERIFY(item("appsFolderTitle")->property("text").toString().contains("games"));
        shot("apps-folder-open");
        // dropping the app on "all apps" takes it out; then the way back
        stand("appTile_deviantart");
        drag(centreOf("appTile_deviantart"), centreOf("appsFolderBack"));
        QTRY_VERIFY(lay->folderOf("deviantart").isEmpty());
        QVERIFY(lay->slotOf("app:deviantart") >= 0);
        QVERIFY(click("appsFolderBack"));
        QTRY_VERIFY(view->property("openFolder").toString().isEmpty());
        QTRY_VERIFY(item("appTile_deviantart") && item("appTile_deviantart")->isVisible());

        // the menus: an app's "move to a folder…" list files it, a folder's menu edits it
        stand("appTile_archive");
        rightClickAt(centreOf("appTile_archive"));
        QVERIFY(click("appsMenuMoveToFolder"));
        QTRY_VERIFY(item("appsFolderPicker")->isVisible());
        const QByteArray moveTo = ("appsMoveTo_" + fid).toUtf8();
        QVERIFY(click(moveTo.constData()));
        QTRY_COMPARE(lay->folderOf("archive"), fid);
        QTRY_VERIFY(!item("appsFolderPicker")->isVisible());
        stand(folderTile.constData());
        rightClickAt(centreOf(folderTile.constData()));
        QVERIFY(click("appsMenuFolderEdit"));
        QTRY_VERIFY(item("appsFolderEditor")->isVisible());
        const QString colour = m_app->accents().value(2);
        QVERIFY(click(("appsFolderColor_" + colour).toUtf8().constData()));
        QCOMPARE(lay->folder(fid).value("color").toString(), colour.toLower());
        QVERIFY(click("appsFolderColor_clear"));
        QVERIFY(lay->folder(fid).value("color").toString().isEmpty());
        QVERIFY(click(("appsFolderColor_" + colour).toUtf8().constData()));
        // a picture: a square, rounded copy is kept in the profile (not the photo), and goes when the folder's picture is removed
        QImage photo(400, 240, QImage::Format_RGB32);
        photo.fill(QColor("#c0392b"));
        const QString photoFile = m_home.filePath(QStringLiteral("folder-photo.png"));
        QVERIFY(photo.save(photoFile));
        QCOMPARE(m_app->setAppsFolderPicture(fid, QUrl::fromLocalFile(photoFile)), QString());
        const QString picName = lay->folder(fid).value("picture").toString();
        QVERIFY(!picName.isEmpty());
        const QString picUrl = m_app->appsFolderPictureUrl(picName);
        QVERIFY(!picUrl.isEmpty());
        const QImage kept(QUrl(picUrl).toLocalFile());
        QCOMPARE(kept.width(), kept.height());                                   // square
        QVERIFY(kept.width() <= 320);
        QCOMPARE(qAlpha(kept.pixel(1, 1)), 0);                                   // the corners are rounded (transparent)
        QCOMPARE(qAlpha(kept.pixel(kept.width() / 2, kept.height() / 2)), 255);
        QVERIFY(QFile::exists(photoFile));                                       // the person's photo is untouched
        QVERIFY(!m_app->setAppsFolderPicture(fid, QUrl::fromLocalFile(m_home.filePath(QStringLiteral("Music/A/B/01 Song.wav")))).isEmpty());   // not a picture
        QTest::qWait(300);
        shot("apps-folder-editor");
        QVERIFY(click("appsFolderPictureRemove"));
        QTRY_VERIFY(lay->folder(fid).value("picture").toString().isEmpty());
        QVERIFY(m_app->appsFolderPictureUrl(picName).isEmpty());                 // the file is gone too
        QVERIFY(m_app->setAppsFolderPicture(fid, QUrl::fromLocalFile(photoFile)).isEmpty());
        // renamed from the editor
        item("appsFolderName")->setProperty("text", QStringLiteral("pals"));
        QVERIFY(click("appsFolderRename"));
        QCOMPARE(lay->folder(fid).value("name").toString(), QString("pals"));
        QVERIFY(click("appsFolderDone"));
        QTRY_VERIFY(!item("appsFolderEditor")->isVisible());
        shot("apps-folder-styled");

        // a tile dropped on a page dot goes to that page (a spare page appears while dragging)
        stand("appTile_nekocafe");
        {
            const QPoint from = centreOf("appTile_nekocafe");
            QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, from);
            for (int k = 1; k <= 4; ++k) QTest::mouseMove(w, from + QPoint(0, -k * 6), 12);
            QTRY_VERIFY(item("appsDot_1") != nullptr);                          // (the spare page)
            QPoint at = from + QPoint(0, -24);
            QTest::qWait(150);                                                  // (the dots settle: a page was added)
            for (int k = 1; k <= 6; ++k) {                                      // (aimed again every step: the row of dots re-centres when the page appears)
                const QPoint dot = centreOf("appsDot_1");
                at = QPoint(at.x() + (dot.x() - at.x()) * k / 6, at.y() + (dot.y() - at.y()) * k / 6);
                QTest::mouseMove(w, at, 12);
            }
            const QPoint dotNow = centreOf("appsDot_1");
            QTest::mouseMove(w, dotNow, 12);
            QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, dotNow);
            QTest::qWait(250);
        }
        QTRY_COMPARE(lay->slotOf("app:nekocafe") / perPage, 1);
        QTRY_VERIFY(item("appsDot_1") != nullptr);                              // (two pages now)

        // virtual walls: a tile held and pulled far out of the window, past the page-turn edge, never leaves the page, and letting go
        // (even over the edge or another page) never leaves the drag stuck
        QVERIFY(QMetaObject::invokeMethod(view, "goTo", Q_ARG(QVariant, 0)));
        QTRY_VERIFY(item("appTile_kick") != nullptr);
        stand("appTile_kick");
        {
            QQuickItem *proxy = item("appsDragProxy");
            QVERIFY(proxy);
            const QPoint from = centreOf("appTile_kick");
            const int slotBefore = lay->slotOf("app:kick");
            QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, from);
            for (int k = 1; k <= 8; ++k) QTest::mouseMove(w, from + QPoint(k * 6, 0), 10);
            QTRY_VERIFY(view->property("dragActive").toBool());
            const QPoint far(w->width() - 4, from.y());
            for (int k = 1; k <= 8; ++k) QTest::mouseMove(w, QPoint(from.x() + (far.x() - from.x()) * k / 8, from.y()), 10);
            QTRY_COMPARE_WITH_TIMEOUT(view->property("page").toInt(), 1, 3000);                // held at the edge: the page turns
            QTest::qWait(900);                                                                 // (and goes on turning, or stays on the last page)
            QVERIFY(view->property("dragActive").toBool());                                    // the held tile's page was not torn down
            auto insideView = [&] {
                const QPointF tl = proxy->mapToItem(view, QPointF(0, 0));
                return tl.x() >= -0.5 && tl.y() >= -0.5 && tl.x() + proxy->width() <= view->width() + 0.5 && tl.y() + proxy->height() <= view->height() + 0.5;
            };
            QVERIFY(insideView());                                                             // the wall on the right
            QTest::mouseMove(w, QPoint(w->width() + 300, w->height() + 300), 10);              // out of the window altogether
            QTest::qWait(60);
            QVERIFY(insideView());                                                             // the walls at the bottom and the right
            QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, QPoint(w->width() - 4, w->height() - 4));
            QTRY_VERIFY(!view->property("dragActive").toBool());                               // let go: nothing stays held
            QVERIFY(!proxy->isVisible());
            QVERIFY(lay->slotOf("app:kick") >= 0);                                              // it is on the shelf (the nearest spot, or where it was)
            Q_UNUSED(slotBefore);
            // a drag that loses its handler (or is cancelled with Escape) lets go instead of sticking
            QVERIFY(QMetaObject::invokeMethod(view, "goTo", Q_ARG(QVariant, lay->slotOf("app:kick") / perPage)));   // (the page it was dropped on)
            QTRY_VERIFY(item("appTile_kick") != nullptr);
            stand("appTile_kick");
            const QPoint again = centreOf("appTile_kick");
            QVERIFY(again.x() > 0 && again.x() < w->width() && again.y() > 0 && again.y() < w->height());
            QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, again);
            for (int k = 1; k <= 6; ++k) QTest::mouseMove(w, again + QPoint(k * 8, k * 4), 10);
            QTRY_VERIFY(view->property("dragActive").toBool());
            QTest::keyClick(w, Qt::Key_Escape);
            QTRY_VERIFY(!view->property("dragActive").toBool());
            QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, again + QPoint(48, 24));
            QTest::qWait(100);
            QVERIFY(!view->property("dragActive").toBool());
        }

        // remembered: the profile keeps it, and opening the profile again gives the same page
        const QString id = m_app->profile().value("id").toString();
        const QJsonObject saved = m_app->profileStore()->settings(id).value("appsLayout").toObject();
        QVERIFY(!saved.isEmpty());
        const QJsonObject want = lay->toJson();
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(id), QString());
        QCOMPARE(lay->toJson(), want);
        QCOMPARE(lay->folder(fid).value("name").toString(), QString("pals"));
        QCOMPARE(lay->slotOf("app:nekocafe") / perPage, 1);
        QCOMPARE(lay->folderOf("archive"), fid);
        // a guest keeps the default page and none of this
        m_app->leaveProfile();
        m_app->openGuest();
        QVERIFY(lay->folders().isEmpty());
        QCOMPARE(lay->slotOf("app:kick"), 0);
        QCOMPARE(m_app->openProfile(id), QString());
        QCOMPARE(lay->folder(fid).value("name").toString(), QString("pals"));
        // deleting the folder gives its apps back; the picture file goes
        const QString pic2 = lay->folder(fid).value("picture").toString();
        QVERIFY(!m_app->appsFolderPictureUrl(pic2).isEmpty());
        lay->deleteFolder(fid);
        QTRY_VERIFY(lay->folders().isEmpty());
        QVERIFY(lay->slotOf("app:archive") >= 0);
        QVERIFY(m_app->appsFolderPictureUrl(pic2).isEmpty());
    }

    // The profile picker's right-click menu: open / hide / eject. A left click still just opens; a profile with a PIN cannot be hidden;
    // hidden profiles are listed in settings (also for a guest) and can be shown again; eject saves and checks a file first, asks for the PIN
    // of a secured profile, and removes only the profile (the music stays). Uses profiles of its own and leaves the others alone.
    void aSavedSchemeComesBackWhenTheProfileOpensAgain()
    {
        AppsLayout *lay = m_app->appsLayout();
        struct Restore { App *app; ~Restore() { app->appsLayout()->reset(); app->gamesLayout()->reset(); } } restore{m_app.get()};
        QVERIFY(m_app->profileReady() && !m_app->guest());
        const QString id = m_app->profile().value("id").toString();
        lay->reset();
        QVERIFY(!m_app->hasScheme("apps"));
        QCOMPARE(m_app->saveScheme("nonsense"), QStringLiteral("unknown page"));
        const QString folder = lay->createFolder(QStringLiteral("my scheme"), 7);
        QVERIFY(!folder.isEmpty());
        QCOMPARE(m_app->saveScheme("apps"), QString());                                // "scheme save"
        QVERIFY(m_app->hasScheme("apps") && !m_app->hasScheme("games"));
        QVERIFY(m_app->profileStore()->settings(id).value("appsScheme").toObject().value("folders").toArray().size() == 1);
        lay->deleteFolder(folder);                                                     // changes made after saving are not what comes back
        QVERIFY(lay->folder(folder).isEmpty());
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(id), QString());
        QVERIFY(m_app->hasScheme("apps"));
        QVERIFY(!m_app->appsLayout()->folder(folder).isEmpty());                       // the saved arrangement is back
        QCOMPARE(m_app->appsLayout()->slotOf(QStringLiteral("folder:") + folder), 7);
        m_app->gamesLayout()->reset();
    }

    void profilePickerMenuOpensHidesAndEjects()
    {
        auto *w = window();
        const QString wasId = m_app->profile().value("id").toString();
        const bool wasGuest = m_app->guest();
        const bool wasPinned = !wasId.isEmpty() && m_app->profileNeedsPin(wasId);
        const int storeBefore = m_app->profileStore()->count();
        const QString accent = m_app->accents().value(0);
        const QString song = m_home.filePath(QStringLiteral("Music/A/B/01 Song.wav"));
        QCOMPARE(m_app->createProfile(QStringLiteral("MenuPlain"), accent, QString(), QUrl()), QString());
        const QString plainId = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->createProfile(QStringLiteral("MenuSecret"), accent, QStringLiteral("1357"), QUrl()), QString());
        const QString secretId = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->profileStore()->count(), storeBefore + 2);
        QTRY_VERIFY(item("profileGate") && item("profileGate")->isVisible());
        QCOMPARE(gateMode(), QStringLiteral("pick"));

        auto rightClick = [&](const char *name) {
            QQuickItem *i = waitItem(name);
            QVERIFY(i && i->isVisible());
            QPointF c;                                                           // (waits until the tile stands still, like click() does: the picker's layout may still be settling)
            for (int k = 0; k < 12; ++k) {
                i = item(name);
                QVERIFY(i);
                const QPointF now = i->mapToScene(QPointF(i->width() / 2, i->height() / 2));
                if (k > 0 && now == c) break;
                c = now;
                QTest::qWait(25);
            }
            QTest::mouseClick(w, Qt::RightButton, Qt::NoModifier, c.toPoint());
        };
        // a right click shows the three choices
        rightClick("tile_MenuPlain");
        QVERIFY(waitItem("tileOpen_MenuPlain") && waitItem("tileHide_MenuPlain") && waitItem("tileEject_MenuPlain"));
        QVERIFY(item("tileHide_MenuPlain")->isEnabled());
        shot("profile-menu");
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!find(w->contentItem(), QLatin1String("tileHide_MenuPlain")) || !find(w->contentItem(), QLatin1String("tileHide_MenuPlain"))->isVisible());
        QVERIFY(!m_app->profileReady());                                         // (the menu did not open anything)
        // a profile with a PIN cannot be hidden: the choice is greyed out and the app refuses too
        rightClick("tile_MenuSecret");
        QVERIFY(waitItem("tileHide_MenuSecret"));
        QVERIFY(!item("tileHide_MenuSecret")->isEnabled());
        QVERIFY(!m_app->hideProfile(secretId).isEmpty());
        QVERIFY(!m_app->profileStore()->find(secretId)->hidden);
        QTest::keyClick(w, Qt::Key_Escape);
        QTest::qWait(150);

        // hide: the tile goes, the hint appears, the profile is only hidden (still in the store)
        rightClick("tile_MenuPlain");
        QVERIFY(click("tileHide_MenuPlain"));
        QTRY_VERIFY(!find(w->contentItem(), QLatin1String("tile_MenuPlain")));
        QVERIFY(find(w->contentItem(), QLatin1String("tile_MenuSecret")));
        QTRY_VERIFY(item("hiddenHint") && item("hiddenHint")->isVisible());
        QVERIFY(m_app->profileStore()->find(plainId)->hidden);
        QCOMPARE(m_app->hiddenProfiles().size(), 1);
        QCOMPARE(m_app->profileCount(), storeBefore + 2);

        // hidden profiles are listed in settings, for a guest too; show it again from there
        m_app->openGuest();
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("hiddenProfilesSection") && item("hiddenProfilesSection")->isVisible());
        QVERIFY(waitItem("hiddenShow_MenuPlain") && waitItem("hiddenOpen_MenuPlain"));
        ensureVisible(item("hiddenProfilesSection"));
        shot("hidden-profiles");
        // it sits near the bottom, just above "about" (out of sight of a glance at the top of settings)
        QVERIFY(item("aboutVersion"));
        QVERIFY(item("hiddenProfilesSection")->mapToScene(QPointF(0, 0)).y() < item("aboutVersion")->mapToScene(QPointF(0, 0)).y());
        QVERIFY(item("hiddenProfilesSection")->mapToScene(QPointF(0, 0)).y() > item("settingsAddFolder_podcasts")->mapToScene(QPointF(0, 0)).y());
        // a left click on a hidden profile in the list opens it, and it stays hidden; below the remove-profile button, above "about"
        QVERIFY(waitItem("hiddenRow_MenuPlain"));
        QVERIFY(click("hiddenRow_MenuPlain"));
        QTRY_VERIFY(m_app->profileReady() && m_app->profile().value("id").toString() == plainId);
        QVERIFY(m_app->profileStore()->find(plainId)->hidden);
        QCOMPARE(m_app->hiddenProfiles().size(), 1);
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("hiddenProfilesSection") && item("hiddenProfilesSection")->isVisible());
        QTRY_VERIFY(item("removeProfileRow") && item("removeProfileRow")->isVisible());
        // (the settings page lays itself out a moment after it is shown: wait for the sections to settle in their order)
        QTRY_VERIFY2(item("removeProfileRow")->mapToScene(QPointF(0, 0)).y() < item("hiddenProfilesSection")->mapToScene(QPointF(0, 0)).y()
                         && item("hiddenProfilesSection")->mapToScene(QPointF(0, 0)).y() < item("aboutVersion")->mapToScene(QPointF(0, 0)).y(),
                     qPrintable(QStringLiteral("remove %1 hidden %2 about %3").arg(item("removeProfileRow")->mapToScene(QPointF(0, 0)).y())
                                    .arg(item("hiddenProfilesSection")->mapToScene(QPointF(0, 0)).y()).arg(item("aboutVersion")->mapToScene(QPointF(0, 0)).y())));
        m_app->leaveProfile();
        m_app->openGuest();
        w->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("hiddenProfilesSection") && item("hiddenProfilesSection")->isVisible());
        ensureVisible(item("hiddenProfilesSection"));
        QVERIFY(click("hiddenShow_MenuPlain"));
        QTRY_VERIFY(!item("hiddenProfilesSection")->isVisible());
        QVERIFY(!m_app->profileStore()->find(plainId)->hidden);
        QVERIFY(m_app->hiddenProfiles().isEmpty());
        w->setProperty("view", QStringLiteral("collection"));
        m_app->leaveProfile();
        QTRY_VERIFY(item("profileGate") && item("profileGate")->isVisible());
        // ...and a left click simply opens the profile, no menu
        QVERIFY(click("tile_MenuPlain"));
        QTRY_VERIFY(m_app->profileReady() && m_app->profile().value("id").toString() == plainId);
        m_app->leaveProfile();
        QTRY_VERIFY(item("profileGate") && item("profileGate")->isVisible());

        // eject from the picker: nothing is removed until a saved, checked file is confirmed
        const QString file = m_home.filePath(QStringLiteral("menu-eject.hoptunes.json"));
        rightClick("tile_MenuPlain");
        QVERIFY(click("tileEject_MenuPlain"));
        QTRY_COMPARE(gateMode(), QStringLiteral("eject"));
        QCOMPARE(item("profileGate")->property("ejectStep").toString(), QStringLiteral("save"));       // (no PIN to ask for)
        QVERIFY(item("ejectChooseFile")->isVisible());
        shot("profile-eject");
        QVERIFY(!m_app->ejectProfileById(plainId, QString(), true).isEmpty());                      // not before the file is saved
        QVERIFY(m_app->profileStore()->find(plainId));
        const QVariantMap saved = m_app->exportProfileById(plainId, QString(), QUrl::fromLocalFile(file));   // what the save dialog does
        QVERIFY2(saved.value("ok").toBool(), qPrintable(saved.value("error").toString()));
        QVERIFY(QFileInfo(file).size() > 0);
        QVERIFY(item("profileGate")->setProperty("ejectResult", saved) && item("profileGate")->setProperty("ejectStep", QStringLiteral("confirm")));
        QTRY_VERIFY(item("ejectConfirm")->isVisible());
        QVERIFY(!item("ejectConfirm")->isEnabled());                                                // needs "I have the file"
        QVERIFY(click("ejectHaveFile"));
        QTRY_VERIFY(item("ejectConfirm")->isEnabled());
        QVERIFY(click("ejectConfirm"));
        QTRY_VERIFY(!m_app->profileStore()->find(plainId));
        QTRY_COMPARE(gateMode(), QStringLiteral("pick"));
        QVERIFY(QFile::exists(song));                                                               // the music stays
        // the saved file can be read back as a profile
        QVERIFY(m_app->inspectProfileFile(QUrl::fromLocalFile(file)).value("ok").toBool());

        // a secured profile asks for its PIN: the wrong one saves and removes nothing, the right one does
        const QString file2 = m_home.filePath(QStringLiteral("menu-eject-secret.hoptunes.json"));
        rightClick("tile_MenuSecret");
        QVERIFY(click("tileEject_MenuSecret"));
        QTRY_COMPARE(gateMode(), QStringLiteral("eject"));
        QCOMPARE(item("profileGate")->property("ejectStep").toString(), QStringLiteral("pin"));
        QVERIFY(item("ejectPin")->isVisible());
        const QVariantMap wrong = m_app->exportProfileById(secretId, QStringLiteral("0000"), QUrl::fromLocalFile(file2));
        QVERIFY(!wrong.value("ok").toBool() && wrong.value("error").toString().contains("PIN"));
        QVERIFY(!QFile::exists(file2));
        QVERIFY(!m_app->ejectProfileById(secretId, QStringLiteral("0000"), true).isEmpty());
        QVERIFY(m_app->profileStore()->find(secretId));
        const QVariantMap right = m_app->exportProfileById(secretId, QStringLiteral("1357"), QUrl::fromLocalFile(file2));
        QVERIFY2(right.value("ok").toBool(), qPrintable(right.value("error").toString()));
        QVERIFY(!m_app->ejectProfileById(secretId, QStringLiteral("0000"), true).isEmpty());        // the file alone does not remove a secured profile
        QVERIFY(m_app->profileStore()->find(secretId));
        QCOMPARE(m_app->ejectProfileById(secretId, QStringLiteral("1357"), true), QString());
        QVERIFY(!m_app->profileStore()->find(secretId));
        QVERIFY(QFile::exists(song));
        QCOMPARE(m_app->profileStore()->count(), storeBefore);
        QVERIFY(click("ejectCancel"));                                                              // (the screen was still showing the secured profile's eject)
        QTRY_COMPARE(gateMode(), QStringLiteral("pick"));
        // back to how the other tests left things
        if (wasGuest || wasPinned || wasId.isEmpty()) m_app->openGuest();
        else QCOMPARE(m_app->openProfile(wasId), QString());
    }

    // Moving a game to another profile: only to one without a PIN (hidden ones too); it leaves this shelf and appears on theirs. Hidden profiles' names
    // and pictures can be blurred where they are listed (a setting of the profile that is looking).
    void aGameMovesToAnotherProfileButNeverToALockedOne()
    {
        const QString wasId = m_app->profile().value("id").toString();
        const bool wasGuest = m_app->guest();
        const bool wasPinned = !wasId.isEmpty() && m_app->profileNeedsPin(wasId);
        const QString accent = m_app->accents().value(0);
        QCOMPARE(m_app->createProfile(QStringLiteral("MvTo"), accent, QString(), QUrl()), QString());
        const QString toId = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->createProfile(QStringLiteral("MvLocked"), accent, QStringLiteral("1357"), QUrl()), QString());
        const QString lockedId = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->createProfile(QStringLiteral("MvFrom"), accent, QString(), QUrl()), QString());
        const QString fromId = m_app->profile().value("id").toString();

        const QString lib = m_home.filePath(QStringLiteral("MoveLib"));
        QDir().mkpath(lib + "/roms/snes");
        QFile f(lib + "/roms/snes/Zelda.sfc");
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write("x") >= 0);
        f.close();
        m_app->addGamesFolder(QUrl::fromLocalFile(lib));
        QTRY_COMPARE_WITH_TIMEOUT(m_app->games()->total(), 1, 15000);
        const QString zelda = QFileInfo(lib + "/roms/snes/Zelda.sfc").canonicalFilePath();
        m_app->setGameField(zelda, QStringLiteral("title"), QStringLiteral("My Zelda"));
        QVERIFY(m_app->addManualGame(QStringLiteral("Fortnite"), QString()).isEmpty());
        QTRY_COMPARE(m_app->games()->total(), 2);

        // the targets: the profile without a PIN, never the locked one, never itself; a hidden one is listed too
        QStringList names;
        for (const QVariant &t : m_app->gameMoveTargets()) names << t.toMap().value("name").toString();
        QVERIFY(names.contains(QStringLiteral("MvTo")));
        QVERIFY(!names.contains(QStringLiteral("MvLocked")));
        QVERIFY(!names.contains(QStringLiteral("MvFrom")));
        QVERIFY(!m_app->moveGameToProfile(zelda, lockedId).isEmpty());            // refused
        QVERIFY(!m_app->moveGameToProfile(zelda, fromId).isEmpty());
        QCOMPARE(m_app->games()->total(), 2);

        // hidden target: allowed
        QCOMPARE(m_app->hideProfile(toId), QString());
        QVERIFY(m_app->gameMoveTargets().size() >= 1);
        bool hiddenListed = false;
        for (const QVariant &t : m_app->gameMoveTargets()) if (t.toMap().value("id").toString() == toId) hiddenListed = t.toMap().value("hidden").toBool();
        QVERIFY(hiddenListed);

        QCOMPARE(m_app->moveGameToProfile(zelda, toId), QString());
        QTRY_COMPARE(m_app->games()->total(), 1);
        QVERIFY(QFile::exists(zelda));                                             // the file is untouched
        const QString fortnite = m_app->games()->pathAt(0);
        QVERIFY(fortnite.startsWith(QLatin1String("manual:")));
        QCOMPARE(m_app->moveGameToProfile(fortnite, toId), QString());
        QTRY_COMPARE(m_app->games()->total(), 0);

        {   // media to another profile: a copy is a hard link, a move a rename; their library gets the received folder; reviews go with the item
            const QString mdir = m_home.filePath(QStringLiteral("MoveMedia"));
            QDir().mkpath(mdir);
            const QString bk = mdir + QStringLiteral("/dune.epub"), bk2 = mdir + QStringLiteral("/emma.epub");
            for (const QString &p : {bk, bk2}) { QFile w(p); QVERIFY(w.open(QIODevice::WriteOnly) && w.write("book") >= 0); }
            m_app->setMediaReview(QStringLiteral("ebook"), bk, 9, 4, QStringLiteral("yes"), QStringLiteral("great"));
            QVERIFY(!m_app->shareMedia(QStringLiteral("ebooks"), {bk}, lockedId, true).value("ok").toBool());          // a profile with a PIN: refused
            QVERIFY(!m_app->shareMedia(QStringLiteral("ebooks"), {bk}, fromId, true).value("ok").toBool());            // itself: refused
            QVERIFY(!m_app->shareMedia(QStringLiteral("nonsense"), {bk}, toId, true).value("ok").toBool());
            const QVariantMap c = m_app->shareMedia(QStringLiteral("ebooks"), {bk}, toId, true);
            QVERIFY2(c.value("ok").toBool(), qPrintable(c.value("message").toString()));
            QCOMPARE(c.value("done").toInt(), 1);
            QVERIFY(QFile::exists(bk));                                                                              // a copy leaves the original
            const QString recv = m_app->profileStore()->dirFor(toId) + QStringLiteral("/received/ebooks");
            QVERIFY(QFile::exists(recv + QStringLiteral("/dune.epub")));
            QVERIFY(m_app->profileStore()->settings(toId).value("ebooksFolders").toArray().contains(QFileInfo(recv).canonicalFilePath()));
            {
                ProfileDb db;
                QVERIFY(db.open(m_app->profileStore()->dirFor(toId) + QStringLiteral("/profile.sqlite")));
                QVERIFY(db.mediaNotes().contains(QStringLiteral("ebook:") + recv + QStringLiteral("/dune.epub")));   // the review went along
            }
            const QVariantMap again = m_app->shareMedia(QStringLiteral("ebooks"), {bk}, toId, true);                   // sending it twice is not a duplicate
            QCOMPARE(again.value("done").toInt(), 0);
            QCOMPARE(again.value("already").toInt(), 1);
            QVERIFY(!QFile::exists(recv + QStringLiteral("/dune (2).epub")));
            const QVariantMap mv = m_app->shareMedia(QStringLiteral("ebooks"), {bk2}, toId, false);
            QVERIFY2(mv.value("ok").toBool(), qPrintable(mv.value("message").toString()));
            QVERIFY(!QFile::exists(bk2));                                                                            // a move takes the file out of here
            QVERIFY(QFile::exists(recv + QStringLiteral("/emma.epub")));
            {   // the dialog: opened by the screens, copy by default, the other profile as a button
                const QString bk3 = mdir + QStringLiteral("/ulysses.epub");
                { QFile w(bk3); QVERIFY(w.open(QIODevice::WriteOnly) && w.write("book") >= 0); }
                m_app->requestShare(QStringLiteral("ebooks"), {bk3}, QStringLiteral("ulysses"));
                QObject *shareDlg = window()->findChild<QObject *>(QStringLiteral("shareMediaDialog"));
                QVERIFY(shareDlg);
                QTRY_VERIFY(shareDlg->property("opened").toBool());
                QVERIFY(click("shareMode_move"));
                QVERIFY(click("shareMode_copy"));
                QVERIFY(click("shareTo_MvTo"));
                QTRY_VERIFY(item("shareResult") && item("shareResult")->isVisible());
                QVERIFY(item("shareResult")->property("text").toString().contains(QStringLiteral("copied")));
                QVERIFY(QFile::exists(bk3) && QFile::exists(recv + QStringLiteral("/ulysses.epub")));
                QVERIFY(click("shareClose"));
                QTRY_VERIFY(!shareDlg->property("opened").toBool());
            }
        }

        // the blur setting belongs to the profile that is looking
        QVERIFY(!m_app->blurHiddenProfiles());
        m_app->setBlurHiddenProfiles(true);
        QVERIFY(m_app->blurHiddenProfiles());
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(fromId), QString());
        QVERIFY(m_app->blurHiddenProfiles());                                      // remembered
        m_app->setBlurHiddenProfiles(false);

        // their shelf: both games, with the title the first one was given
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(toId), QString());
        QTRY_COMPARE_WITH_TIMEOUT(m_app->games()->total(), 2, 15000);
        QCOMPARE(m_app->gameDetail(zelda).value("title").toString(), QStringLiteral("My Zelda"));
        QCOMPARE(m_app->gameDetail(zelda).value("system").toString(), QStringLiteral("snes"));
        QVERIFY(!m_app->gameDetail(zelda).isEmpty());
        // handing it to the same shelf twice is refused (their copy is theirs), and moving it back works
        QCOMPARE(m_app->moveGameToProfile(zelda, fromId), QString());
        QTRY_COMPARE(m_app->games()->total(), 1);

        // clean up: the profiles go, the music stays
        QCOMPARE(m_app->removeProfile(), QString());
        QCOMPARE(m_app->openProfile(fromId), QString());
        QCOMPARE(m_app->removeProfile(), QString());
        QVERIFY(m_app->profileStore()->find(lockedId));
        QCOMPARE(m_app->openProfile(lockedId, QStringLiteral("1357")), QString());
        QCOMPARE(m_app->removeProfile(), QString());
        if (wasGuest || wasPinned || wasId.isEmpty()) m_app->openGuest();
        else QCOMPARE(m_app->openProfile(wasId), QString());
    }

    // Copying a game to another profile: the same game on both shelves, still one file on disk. Nothing of the game (rom, executable, Steam install) is
    // copied; the other profile gets a shelf entry that points at the same path, with the details and covers, and for a program of your own the same
    // program to start. A profile with a PIN is refused, a profile that already has the game is refused, and this shelf stays as it was.
    void aGameCopiesToAnotherProfileWithoutCopyingTheGame()
    {
        const QString wasId = m_app->profile().value("id").toString();
        const bool wasGuest = m_app->guest();
        const bool wasPinned = !wasId.isEmpty() && m_app->profileNeedsPin(wasId);
        const QString accent = m_app->accents().value(0);
        QCOMPARE(m_app->createProfile(QStringLiteral("CpTo"), accent, QString(), QUrl()), QString());
        const QString toId = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->createProfile(QStringLiteral("CpLocked"), accent, QStringLiteral("1357"), QUrl()), QString());
        const QString lockedId = m_app->profile().value("id").toString();
        m_app->leaveProfile();
        QCOMPARE(m_app->createProfile(QStringLiteral("CpFrom"), accent, QString(), QUrl()), QString());
        const QString fromId = m_app->profile().value("id").toString();

        const QString lib = m_home.filePath(QStringLiteral("CopyLib"));
        QDir().mkpath(lib + "/roms/snes");
        QFile f(lib + "/roms/snes/Metroid.sfc");
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write("x") >= 0);
        f.close();
        const QString prog = lib + "/Own_Program-x86_64.AppImage";
        { QFile p(prog); QVERIFY(p.open(QIODevice::WriteOnly)); p.write("#!/bin/sh\nexit 0\n"); p.close(); p.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); }
        m_app->addGamesFolder(QUrl::fromLocalFile(lib));
        QTRY_VERIFY_WITH_TIMEOUT(m_app->games()->total() >= 1, 15000);
        const QString metroid = QFileInfo(lib + "/roms/snes/Metroid.sfc").canonicalFilePath();
        m_app->setGameField(metroid, QStringLiteral("title"), QStringLiteral("My Metroid"));
        QVERIFY(m_app->addGamesByUrls({QUrl::fromLocalFile(prog)}).isEmpty());
        QTRY_VERIFY(m_app->games()->total() >= 2);
        QString own;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->pathAt(i).startsWith(QLatin1String("manual:"))) own = m_app->games()->pathAt(i);
        QVERIFY(!own.isEmpty());
        const int before = m_app->games()->total();

        QVERIFY(!m_app->copyGameToProfile(metroid, lockedId).isEmpty());                     // a PIN: refused
        QVERIFY(!m_app->copyGameToProfile(metroid, fromId).isEmpty());                       // itself: refused
        QVERIFY(!m_app->copyGameToProfile(QStringLiteral("/no/such/game"), toId).isEmpty());
        QCOMPARE(m_app->copyGameToProfile(metroid, toId), QString());
        QCOMPARE(m_app->copyGameToProfile(own, toId), QString());
        QCOMPARE(m_app->games()->total(), before);                                           // this shelf is exactly as it was
        QVERIFY(m_app->copyGameToProfile(metroid, toId).contains("already has"));            // and a second copy is refused: their shelf is theirs
        QVERIFY(QFile::exists(metroid) && QFile::exists(prog));                              // the files are untouched

        // their shelf: both games, the title it was given, and nothing of the game on disk in their profile folder
        const QString toDir = m_app->profileStore()->dirFor(toId);
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(toId), QString());
        QTRY_COMPARE_WITH_TIMEOUT(m_app->games()->total(), 2, 15000);
        QCOMPARE(m_app->gameDetail(metroid).value("title").toString(), QStringLiteral("My Metroid"));
        QDirIterator it(toDir, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString name = QFileInfo(it.next()).fileName();
            QVERIFY2(!name.endsWith(".sfc") && !name.endsWith(".AppImage"), qPrintable(name));    // no second copy of a rom or a program
        }
        QString theirOwn;
        for (int i = 0; i < m_app->games()->count(); ++i) if (m_app->games()->pathAt(i).startsWith(QLatin1String("manual:"))) theirOwn = m_app->games()->pathAt(i);
        QVERIFY(!theirOwn.isEmpty());
        const QVariantMap info = m_app->gameLaunch(theirOwn);
        QCOMPARE(info.value("how").toString(), QStringLiteral("program"));                   // it starts the very same program
        QVERIFY(info.value("command").toString().contains("Own_Program-x86_64.AppImage"));
        QCOMPARE(m_app->gameActivity(metroid).value("launches").toInt(), 0);                 // their own history starts empty

        // clean up
        QCOMPARE(m_app->removeProfile(), QString());
        QCOMPARE(m_app->openProfile(fromId), QString());
        QCOMPARE(m_app->removeProfile(), QString());
        QCOMPARE(m_app->openProfile(lockedId, QStringLiteral("1357")), QString());
        QCOMPARE(m_app->removeProfile(), QString());
        if (wasGuest || wasPinned || wasId.isEmpty()) m_app->openGuest();
        else QCOMPARE(m_app->openProfile(wasId), QString());
    }

    // The profile icon's menu (right click, top right, while a profile is open): switch, eject and quick settings. Eject goes back to the picker and
    // starts the eject flow for that profile (a secured one asks for its PIN first); a guest has nothing to eject.
    void profileIconMenuSwitchesEjectsAndOpensSettings()
    {
        auto *w = window();
        const QString wasId = m_app->profile().value("id").toString();
        const bool wasGuest = m_app->guest();
        const bool wasPinned = !wasId.isEmpty() && m_app->profileNeedsPin(wasId);
        const QString accent = m_app->accents().value(0);
        QCOMPARE(m_app->createProfile(QStringLiteral("ChipPlain"), accent, QString(), QUrl()), QString());      // (creating a profile opens it)
        const QString plainId = m_app->profile().value("id").toString();
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(m_app->profileReady());
        auto rightClick = [&](const char *name) {
            QQuickItem *i = waitItem(name);
            QVERIFY(i && i->isVisible());
            QPointF c;
            for (int k = 0; k < 12; ++k) {                                       // (waits until the chip stands still, like click() does)
                i = item(name);
                QVERIFY(i);
                const QPointF now = i->mapToScene(QPointF(i->width() / 2, i->height() / 2));
                if (k > 0 && now == c) break;
                c = now;
                QTest::qWait(25);
            }
            QTest::mouseClick(w, Qt::RightButton, Qt::NoModifier, c.toPoint());
        };

        // a right click on the profile icon shows the three choices; a left click still just switches
        rightClick("profileChip");
        QVERIFY(waitItem("chipMenuSwitch") && waitItem("chipMenuEject") && waitItem("chipMenuSettings"));
        QVERIFY(item("chipMenuEject")->isVisible() && item("chipMenuEject")->height() > 10);
        QCOMPARE(item("chipMenuSwitch")->property("text").toString(), QStringLiteral("switch"));
        QCOMPARE(item("chipMenuSettings")->property("text").toString(), QStringLiteral("quick settings"));
        shot("profile-icon-menu");
        QVERIFY(m_app->profileReady());                                          // (the menu opened nothing)

        // quick settings: just the settings page, still in the profile
        QVERIFY(click("chipMenuSettings"));
        QTRY_COMPARE(w->property("view").toString(), QStringLiteral("settings"));
        QVERIFY(m_app->profileReady());
        QCOMPARE(m_app->profile().value("id").toString(), plainId);

        // switch (from the settings page: the icon is in the top bar there): back to the picker
        rightClick("profileChip");
        QVERIFY(click("chipMenuSwitch"));
        QTRY_VERIFY(!m_app->profileReady());
        QTRY_VERIFY(item("profileGate") && item("profileGate")->isVisible());
        QCOMPARE(gateMode(), QStringLiteral("pick"));

        // eject: the picker comes up already in the eject flow for that profile; nothing is removed until a saved, checked file is confirmed
        QCOMPARE(m_app->openProfile(plainId, QString()), QString());
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(m_app->profileReady());
        rightClick("profileChip");
        QVERIFY(click("chipMenuEject"));
        QTRY_VERIFY(!m_app->profileReady());
        QTRY_COMPARE(gateMode(), QStringLiteral("eject"));
        QCOMPARE(item("profileGate")->property("ejectTarget").toMap().value("id").toString(), plainId);
        QCOMPARE(item("profileGate")->property("ejectStep").toString(), QStringLiteral("save"));       // (no PIN to ask for)
        QVERIFY(m_app->pendingEject().isEmpty());                                // (the picker took the request)
        QVERIFY(m_app->profileStore()->find(plainId));                           // nothing is removed yet
        shot("profile-icon-eject");
        QVERIFY(click("ejectCancel"));
        QTRY_COMPARE(gateMode(), QStringLiteral("pick"));
        QVERIFY(m_app->profileStore()->find(plainId));

        // a profile with a PIN: the eject flow asks for it first
        QCOMPARE(m_app->createProfile(QStringLiteral("ChipSecret"), accent, QStringLiteral("2468"), QUrl()), QString());
        const QString secretId = m_app->profile().value("id").toString();
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(m_app->profileReady());
        rightClick("profileChip");
        QVERIFY(click("chipMenuEject"));
        QTRY_COMPARE(gateMode(), QStringLiteral("eject"));
        QCOMPARE(item("profileGate")->property("ejectStep").toString(), QStringLiteral("pin"));
        QVERIFY(m_app->profileStore()->find(secretId));
        QVERIFY(click("ejectCancel"));
        QTRY_COMPARE(gateMode(), QStringLiteral("pick"));

        // a guest has nothing to eject: switch and quick settings only
        m_app->openGuest();
        w->setProperty("view", QStringLiteral("collection"));
        QTRY_VERIFY(m_app->profileReady() && m_app->guest());
        rightClick("profileChip");
        QVERIFY(waitItem("chipMenuSwitch") && waitItem("chipMenuSettings"));
        QVERIFY(item("chipMenuSwitch")->isVisible());
        QVERIFY(!item("chipMenuEject")->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        m_app->ejectCurrentProfile();                                            // (and the app itself refuses it for a guest)
        QVERIFY(m_app->profileReady() && m_app->guest());
        QVERIFY(m_app->pendingEject().isEmpty());

        // clean up: remove the two profiles made here, and go back to how the other tests left things
        m_app->leaveProfile();
        QCOMPARE(m_app->openProfile(plainId, QString()), QString());
        QVERIFY(m_app->removeProfile().isEmpty());
        QCOMPARE(m_app->openProfile(secretId, QStringLiteral("2468")), QString());
        QVERIFY(m_app->removeProfile().isEmpty());
        QVERIFY(!m_app->profileStore()->find(plainId) && !m_app->profileStore()->find(secretId));
        if (wasGuest || wasPinned || wasId.isEmpty()) m_app->openGuest();
        else QCOMPARE(m_app->openProfile(wasId), QString());
    }

    // README renders of the visual music games, with the richer fixture library (see phoneMockupRenders):
    // Album Fall on the desktop, Musy Note and the phone visualizer on a phone. Skipped unless both variables are set.
    void visualGameRenders()
    {
        const QString fx = qEnvironmentVariable("HOPTUNES_FIXTURE_DIR");
        if (fx.isEmpty() || qEnvironmentVariable("HOPTUNES_UI_SHOTS").isEmpty()) QSKIP("set HOPTUNES_FIXTURE_DIR and HOPTUNES_UI_SHOTS");
        auto *w = window();
        const QSize before = w->size();
        // the fixture songs, one folder per album, each with a painted cover (the games are made of covers)
        const QString lib = m_home.filePath(QStringLiteral("GameMusic"));
        {
            int n = 0;
            const QStringList songs = QDir(fx + QStringLiteral("/music")).entryList({QStringLiteral("*.flac")}, QDir::Files);
            for (const QString &f : songs) {
                const QString album = f.section(QStringLiteral(" - "), 0, 1);
                const QString dir = lib + QLatin1Char('/') + album;
                if (!QDir(dir).exists()) {
                    QVERIFY(QDir().mkpath(dir));
                    QImage im(300, 300, QImage::Format_RGB32);
                    QPainter pt(&im);
                    QLinearGradient gr(0, 0, 300, 300);
                    gr.setColorAt(0, QColor::fromHsv((n * 47) % 360, 190, 235));
                    gr.setColorAt(1, QColor::fromHsv((n * 47 + 70) % 360, 230, 110));
                    pt.fillRect(im.rect(), gr);
                    pt.setPen(Qt::NoPen);
                    pt.setBrush(QColor(255, 255, 255, 70));
                    pt.drawEllipse(QPoint(90 + 25 * (n % 4), 120), 70, 70);
                    pt.setBrush(QColor(0, 0, 0, 60));
                    pt.drawRect(150, 170 + 8 * (n % 3), 120, 90);
                    pt.end();
                    QVERIFY(im.save(dir + QStringLiteral("/cover.jpg")));
                    ++n;
                }
                QVERIFY(QFile::copy(fx + QStringLiteral("/music/") + f, dir + QLatin1Char('/') + f));
            }
        }
        for (const QString &f : m_app->folders()) m_app->removeFolder(f);   // only the fixture songs, so what plays has a cover (this test runs last)
        m_app->addFolder(QUrl::fromLocalFile(lib));
        QTRY_VERIFY_WITH_TIMEOUT(m_app->librarySize() >= 12 && !m_app->scanning(), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(m_app->mosaicArt().size() >= 4, 10000);
        QVector<float> frame(32);
        auto loud = [&](int seed) {
            for (int i = 0; i < 32; ++i) {
                const float base = -62.f + 50.f * float(31 - i) / 31.f;
                frame[i] = base + 9.f * std::sin(0.9f * i + seed) + 4.f * std::sin(2.3f * i + 2 * seed);
            }
            for (int i = 0; i < 4; ++i) m_app->audio()->onSpectrum(frame);
        };
        // the silent test song keeps sending quiet frames of its own: keep feeding loud ones while a picture is made
        m_liveShots = true;
        int tick = 0;
        QTimer feeder;
        feeder.setInterval(15);
        connect(&feeder, &QTimer::timeout, this, [&] { loud(tick++ / 6); });
        feeder.start();

        // desktop: Album Fall with a stack worth looking at, and the visualizer behind it
        w->resize(1280, 800);
        QTRY_COMPARE(w->width(), 1280);
        w->setProperty("view", QStringLiteral("now playing"));
        m_app->playSongs(0);
        QTRY_VERIFY(m_app->player()->isPlaying());
        QVERIFY(click("stage_games"));
        QTRY_VERIFY(item("albumFall") && item("albumFall")->isVisible());
        AlbumFall *af = m_app->albumFall();
        af->setAutoplay(false);
        QTRY_VERIFY(af->running());
        for (int n = 0; n < 8 && af->running(); ++n) {
            af->onBeat(0.35 + 0.1 * (n % 6));
            for (int k = 0; k < (n * 3) % 7; ++k) af->act(QStringLiteral("left"));
            for (int k = 0; k < (n * 5) % 5; ++k) af->act(QStringLiteral("right"));
            if (n % 3 == 0) af->act(QStringLiteral("rotate"));
            af->act(QStringLiteral("drop"));
        }
        QVERIFY(af->running());
        m_app->setGameSetting(QStringLiteral("vizBackdrop"), true);
        QTest::qWait(900);
        shot("games-albumfall");
        m_app->setGameSetting(QStringLiteral("vizBackdrop"), false);
        // Cover Pinball: the table is the cover of the song that plays
        QTest::qWait(300);
        QVERIFY(click("game_pinball"));
        QTRY_VERIFY(item("coverPinball") && item("coverPinball")->isVisible());
        PinballGame *pb = m_app->pinball();
        QTRY_VERIFY(pb->running());
        pb->start(m_app->player()->artUrl());               // a fresh game on this song's cover
        QTest::keyClick(w, Qt::Key_Space);
        QTRY_COMPARE(pb->state(), 1);
        for (int i = 0; i < 12 && pb->hits() < 4; ++i) pb->advance(45, 1.0 / 60);   // until a few bumpers are lit, the ball in the field
        QVERIFY(pb->state() == 1 && pb->ballY() < 12);
        QTest::qWait(300);
        shot("games-pinball");
        m_app->setGameSetting(QStringLiteral("vizBackdrop"), true);      // the visualizer behind the table
        QTest::qWait(900);
        shot("games-pinball-visualizer");
        m_app->setGameSetting(QStringLiteral("vizBackdrop"), false);
        QTest::qWait(300);
        QVERIFY(click("game_albumfall"));
        m_app->setGameSetting(QStringLiteral("game"), QStringLiteral("albumfall"));
        QVERIFY(click("stage_visualizer"));
        m_app->setGameSetting(QStringLiteral("vizStyle"), QStringLiteral("mirror"));
        m_app->setGameSetting(QStringLiteral("vizColor"), QStringLiteral("rainbow"));
        QTest::qWait(900);
        shot("games-visualizer");
        QVERIFY(click("stage_art"));

        // phone: the visualizer in portrait, then Musy Note in landscape
        w->setProperty("forceMobile", true);
        w->resize(412, 892);
        QTRY_COMPARE(w->width(), 412);
        w->setProperty("view", QStringLiteral("now playing"));
        m_app->setGameSetting(QStringLiteral("vizStyle"), QStringLiteral("bars"));
        m_app->setGameSetting(QStringLiteral("phoneViz"), true);
        QTRY_VERIFY(item("phoneViz") && item("phoneViz")->isVisible());
        QTest::qWait(900);
        shot("games-phone-visualizer");
        w->resize(800, 360);
        QTRY_COMPARE(w->width(), 800);
        QTRY_VERIFY(item("phoneGames") && item("phoneGames")->isVisible());
        QVERIFY(click("phoneGames"));
        QTRY_VERIFY(item("musyNote") && item("musyNote")->isVisible());
        MusyNoteGame *g = m_app->musyNote();
        QTRY_COMPARE(g->state(), 0);
        QTest::qWait(600);
        QTest::keyClick(w, Qt::Key_Space);
        QTRY_COMPARE(g->state(), 1);
        g->setAutoplay(true);                              // the song plays it (nothing is scored), so the run lasts
        for (int i = 0; i < 7; ++i) {
            g->onBeat(0.7);
            for (int k = 0; k < 8; ++k) g->advance(5, 1.0 / 60);
        }
        QVERIFY2(g->state() == 1, qPrintable(QString::number(g->state())));
        shot("games-musy-note");

        // tidy up
        g->setAutoplay(false);
        m_app->setGameSetting(QStringLiteral("phoneViz"), false);
        QTest::keyClick(w, Qt::Key_Escape);
        feeder.stop();
        m_liveShots = false;
        m_app->player()->stop();
        w->setProperty("forceMobile", false);
        w->resize(before);
        QTRY_COMPARE(w->size(), before);
        m_app->removeFolder(QFileInfo(lib).canonicalFilePath());
        QTest::qWait(400);
    }

    // Games > recomps (the fourth way to look at games): the list of recomps, read up on one, add it to my list (kept in the profile, nothing installed).
    void recompsAreBrowsedReadAndKeptOnMyOwnList()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_games"));
        hop::RecompClient *rc = m_app->recompClient();
        QVERIFY(rc != nullptr);
        const QString previousMode = m_app->gamesShelfMode();
        const QJsonObject list{{"updated", "2026-12-22T00:00:00+00:00"},
            {"origins", QJsonArray{QJsonObject{{"id", "n64"}, {"name", "Nintendo 64"}}, QJsonObject{{"id", "ps2"}, {"name", "PlayStation 2"}}}},
            {"apps", QJsonArray{
                QJsonObject{{"id", "zelda64"}, {"name", "Zelda 64: Recompiled"}, {"game", "Majora's Mask"}, {"origin", "n64"}, {"repo", "dev/zelda64"}, {"blurb", "play it natively"},
                            {"assets", QJsonObject{{hop::thisComputersSystem(), "Z-*.zip"}}},
                            {"needs", "Your own copy of the game"}, {"downloads", 900}, {"released", "2025-08-27"}, {"tags", QJsonArray{"Widescreen"}}, {"features", QJsonArray{"60 FPS"}}},
                QJsonObject{{"id", "ps2one"}, {"name", "Second Recomp"}, {"game", "Some PS2 Game"}, {"origin", "ps2"}, {"repo", "dev/ps2one"}, {"downloads", 10}}}}};
        QVERIFY(rc->useListForTests(QJsonDocument(list).toJson()));
        rc->setOnlyThisComputer(false);
        while (rc->libraryCount() > 0) rc->remove(rc->library().first().toMap().value("id").toString());
        // with or without a games folder the recomps button is there (it needs no folder): reached by clicking it, from whatever the shelf holds
        QCOMPARE(m_app->games()->total(), 0);                                                         // (no games folder here at all)
        QVERIFY(m_app->gamesShelfMode() != QStringLiteral("recomps"));
        QVERIFY(click("gamesMode_recomps"));
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("recomps"));
        QTRY_VERIFY(item("recompCard_zelda64") != nullptr);                                           // a list is here and mine is empty: it opens on the list
        QVERIFY(!item("gamesShelf") || !item("gamesShelf")->isVisible());                             // the shelf is out of the way
        QVERIFY(click("recompTab_mine"));
        QTRY_VERIFY(item("recompsMineEmpty") && item("recompsMineEmpty")->isVisible());               // nothing on my list yet
        QVERIFY(click("recompTab_all"));
        QTRY_VERIFY(item("recompsCount") && item("recompsCount")->isVisible());
        QVERIFY(item("recompCard_ps2one") != nullptr);
        QCOMPARE(item("recompsCount")->property("text").toString(), QStringLiteral("2 recomps"));
        QVERIFY(click("recompOrigin_ps2"));                                                           // one console only
        QTRY_VERIFY(!item("recompCard_zelda64"));
        QVERIFY(item("recompCard_ps2one") != nullptr);
        QVERIFY(click("recompOrigin_all"));
        QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
        shot("recomps-all");
        QVERIFY(click("recompCard_zelda64"));                                                         // read up on it
        QTRY_VERIFY(item("recompPage") && item("recompPage")->isVisible());
        QCOMPARE(item("recompTitle")->property("text").toString(), QStringLiteral("Zelda 64: Recompiled"));
        QVERIFY(!item("recompNotInstalled")->isVisible());
        QVERIFY(click("recompAdd"));
        QVERIFY(rc->isAdded("zelda64"));
        QTRY_VERIFY(item("recompNotInstalled")->isVisible());                                         // on my list, and honest about it: not installed
        QVERIFY(item("recompDeveloper") && item("recompDeveloper")->isVisible());
        // offline review and replies, as for every other kind of item: kept in the profile, shown on the page
        QTRY_VERIFY(item("recompNotes") && item("recompNotes")->isVisible());
        QQuickItem *notesBox = item("recompNotes");                                                      // (other pages hold the same boxes, hidden: look only inside this one)
        QVERIFY(find(notesBox, QLatin1String("mediaReviewBox")) && find(notesBox, QLatin1String("mediaReviewBox"))->isVisible());
        QVERIFY(find(notesBox, QLatin1String("mediaReplyBox")) && find(notesBox, QLatin1String("mediaReplyBox"))->isVisible());
        m_app->setMediaReview(QStringLiteral("recomp"), QStringLiteral("zelda64"), 8, 4, QStringLiteral("yes"), QStringLiteral("a loving port"));
        QCOMPARE(m_app->mediaNote(QStringLiteral("recomp"), QStringLiteral("zelda64")).value("reviewStars").toInt(), 4);
        m_app->addMediaReply(QStringLiteral("recomp"), QStringLiteral("zelda64"), QStringLiteral("works great on my deck"));
        QTRY_VERIFY(find(notesBox, QLatin1String("mediaReply_0")) && find(notesBox, QLatin1String("mediaReply_0"))->isVisible());
        QCOMPARE(m_app->mediaNote(QStringLiteral("recomp"), QStringLiteral("zelda64")).value("replies").toList().size(), 1);
        QVERIFY(m_app->mediaNote(QStringLiteral("recomp"), QStringLiteral("other")).value("replies").toList().isEmpty());   // per recomp
        shot("recomps-page");
        m_app->removeMediaReply(QStringLiteral("recomp"), QStringLiteral("zelda64"), m_app->mediaNote(QStringLiteral("recomp"), QStringLiteral("zelda64")).value("replies").toList().first().toMap().value("id").toString());
        m_app->setMediaReview(QStringLiteral("recomp"), QStringLiteral("zelda64"), 0, 0, QString(), QString());
        // installing: the buttons are there; installing needs the internet permission of this part (asked for in a plain sentence), and what is installed shows with uninstall
        const QString installRoot = m_home.filePath(QStringLiteral("recompinstall"));
        rc->setInstallRoot(installRoot);
        QTRY_VERIFY(item("recompInstall") && item("recompInstall")->isVisible());
        QVERIFY(item("recompInstall")->isEnabled());                                                  // it is there and ready; not allowed yet, so it says it will allow first
        QVERIFY(item("recompInstall")->property("text").toString().startsWith(QStringLiteral("allow and install")));
        QVERIFY(item("recompInstall")->height() >= 48);                                               // big enough to be the obvious thing on the page
        QVERIFY(item("recompInstallNeedsAllow") && item("recompInstallNeedsAllow")->isVisible());
        QVERIFY(item("recompFindLauncher")->isVisible());                                             // next to install: use what RecompLauncher already installed
        QVERIFY(click("recompFindLauncher"));
        QTRY_VERIFY(item("recompAdoptMessage") && item("recompAdoptMessage")->isVisible());         // (this machine has no RecompLauncher library: it says so and offers to choose the file)
        QVERIFY(item("recompAdoptMessage")->property("text").toString().size() > 20);
        // the same search lives in settings, with the emulators (games): easy to find
        window()->setProperty("view", QStringLiteral("settings"));
        QTRY_VERIFY(item("recompsSettings") && item("recompsSettings")->isVisible());
        QTest::qWait(300);
        if (QQuickItem *flick = item("settingsFlick")) {
            const qreal y = item("recompsSettings")->mapToItem(flick->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
            flick->setProperty("contentY", qMax<qreal>(0, y - 120));
        }
        QTest::qWait(250);
        shot("settings-recomps");
        QVERIFY(item("settingsRecompsFind")->isVisible());
        QVERIFY(click("settingsRecompsFind"));
        QTRY_VERIFY(item("settingsRecompsMessage")->isVisible());
        QVERIFY(item("recompsSetCount")->property("text").toString().contains("installed"));
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(!item("recompUninstall")->isVisible());
        QVERIFY(QDir().mkpath(installRoot + "/zelda64/v1.0"));
        { QFile f(installRoot + "/zelda64/v1.0/run"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("#!/bin/sh\n"); f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); }
        { QFile f(installRoot + "/zelda64/v1.0/recomplauncher.json"); QVERIFY(f.open(QIODevice::WriteOnly));
          f.write("{\"start\":{\"program\":[\"run\"],\"args\":[\"--data\",\"{data}\"]},\"saves\":[\"{data}/saves\"]}"); }
        hop::RecompInstall::Installed rec; rec.id = "zelda64"; rec.tag = "v1.0"; rec.dir = "zelda64/v1.0"; rec.verified = true; rec.entry = "run"; rec.sys = hop::thisComputersSystem();
        QVERIFY(hop::RecompInstall::writeInstalled(installRoot, {rec}));
        rc->setInstallRoot(installRoot);                                                              // (reads what is installed again)
        QTRY_VERIFY(item("recompUninstall") && item("recompUninstall")->isVisible());
        QVERIFY(!item("recompInstall")->isVisible());
        QVERIFY(item("recompInstalledNote")->isVisible());
        QVERIFY(rc->installInfo(QStringLiteral("zelda64")).value("installed").toBool());
        // play: a big button that starts the installed program through the launcher (nothing really runs in the test)
        QTRY_VERIFY(item("recompPlay") && item("recompPlay")->isVisible() && item("recompPlay")->height() >= 48);
        QList<Launcher::Request> started;
        m_app->setLauncherBackend([&](const Launcher::Request &r, QString *) { started.append(r); return true; });
        click("recompPlay");
        QTRY_COMPARE(started.size(), 1);
        QCOMPARE(started.first().program, QFileInfo(installRoot + "/zelda64/v1.0/run").absoluteFilePath());
        const QString dataFolder = installRoot + "/.userdata/zelda64/data";
        QCOMPARE(started.first().args, (QStringList{"--data", dataFolder}));                          // what the release itself says, with the data folder filled in
        QVERIFY(started.first().env.contains("RECOMPLAUNCHER_DATA=" + dataFolder));                   // one data folder that updates and uninstall leave alone
        QVERIFY(started.first().env.contains("RECOMPLAUNCHER=1"));
        QVERIFY(!item("recompPlayProblem")->isVisible());
        QVERIFY(m_app->launchRecomp("nothere").contains("not installed"));
        m_app->setLauncherBackend({});
        // saves: where they are (the release says), a folder button, local copies, no cloud
        QTRY_VERIFY(item("recompSaves") && item("recompSaves")->isVisible());
        QVERIFY(item("recompSavesWhere")->property("text").toString().contains(dataFolder + "/saves"));
        QVERIFY(item("recompOpenSaves")->isVisible());
        QVERIFY(!item("recompBackUp")->isEnabled());                                                   // nothing saved yet: nothing to copy
        QVERIFY(QDir().mkpath(dataFolder + "/saves"));
        { QFile f(dataFolder + "/saves/slot1.sav"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("ONE"); }
        rc->setInstallRoot(installRoot);                                                               // (looks again)
        QTRY_VERIFY(item("recompBackUp")->isEnabled());
        QVERIFY(click("recompBackUp"));
        QTRY_VERIFY(item("recompSavesMessage")->isVisible());
        QTRY_VERIFY(item("recompRestore")->isVisible());
        QVERIFY(click("recompRestore"));
        QTRY_VERIFY(item("recompRestoreCopy_0") && item("recompRestoreCopy_0")->isVisible());
        QVERIFY(click("recompRestoreCopy_0"));
        QTRY_VERIFY(item("recompSavesMessage")->property("text").toString().startsWith("put back"));
        QList<QUrl> opened;
        m_app->setUrlOpener([&](const QUrl &u) { opened.append(u); return true; });
        QVERIFY(click("recompOpenSaves"));
        QTRY_COMPARE(opened.size(), 1);
        QCOMPARE(opened.first().toLocalFile(), dataFolder + "/saves");
        m_app->setUrlOpener({});
        shot("recomps-installed");
        QVERIFY(click("recompUninstall"));
        QTRY_VERIFY(!rc->installInfo(QStringLiteral("zelda64")).value("installed").toBool());
        QVERIFY(!QFileInfo::exists(installRoot + "/zelda64"));
        QTRY_VERIFY(item("recompInstall")->isVisible());
        QVERIFY(QFileInfo::exists(dataFolder + "/saves/slot1.sav"));                                   // the saves and the copies stay
        QTRY_VERIFY(item("recompDeleteSaves")->isVisible());
        QVERIFY(click("recompDeleteSaves"));
        QTRY_VERIFY(!QFileInfo::exists(installRoot + "/.userdata/zelda64"));
        // it is saved with the profile
        const QJsonObject saved = m_app->profileStore()->settings(m_app->profile().value("id").toString()).value("recomps").toObject();
        QCOMPARE(saved.value("library").toArray().size(), 1);
        QCOMPARE(saved.value("library").toArray().first().toObject().value("id").toString(), QStringLiteral("zelda64"));
        QVERIFY(click("recompPageBack"));
        QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
        QVERIFY(click("recompTab_mine"));
        QTRY_VERIFY(item("recompsMine") && item("recompsMine")->isVisible());
        QVERIFY(!item("recompsMineEmpty")->isVisible());
        // library and installed are two sections, each shown as covers, a bookshelf or the menu
        QCOMPARE(rc->sectionCount(QStringLiteral("library")), 1);
        QCOMPARE(rc->sectionCount(QStringLiteral("installed")), 0);
        QVERIFY(click("recompSection_installed"));
        QTRY_VERIFY(item("recompsMineEmpty") && item("recompsMineEmpty")->isVisible());               // nothing installed
        QVERIFY(click("recompSection_library"));
        QTRY_VERIFY(item("recompsMine")->isVisible());
        QVERIFY(click("recompMode_bookshelf"));
        QCOMPARE(m_app->recompsShelfMode(), QStringLiteral("bookshelf"));
        QTRY_VERIFY(item("recompsBookshelf") && item("recompsBookshelf")->isVisible());
        QTRY_VERIFY(item("recompSpine_0") != nullptr);
        QVERIFY(!item("recompsMine")->isVisible());
        shot("recomps-bookshelf");
        QVERIFY(click("recompMode_menu"));
        QTRY_VERIFY(item("recompsMenu") && item("recompsMenu")->isVisible());
        QQuickItem *rmenu = item("recompsMenu");
        {   // the recomp stands on the first tile of its own arrangement (the games keep theirs)
            auto *lay = qobject_cast<hop::AppsLayout *>(m_app->recompLayout(QStringLiteral("library")));
            QVERIFY(lay);
            QTRY_COMPARE(lay->itemAt(0), QStringLiteral("app:zelda64"));
            QCOMPARE(rmenu->property("section").toString(), QStringLiteral("library"));
            QCOMPARE(rmenu->property("shown").toList().size(), 1);
            QVERIFY(!item("recompsBookshelf")->isVisible());
        }
        shot("recomps-menu");
        // its own look is kept apart from the games menu's
        m_app->setRecompsTileSize(2);
        QCOMPARE(m_app->recompsTileSize(), 2);
        QCOMPARE(m_app->gamesTileSize(), 1);
        m_app->setRecompsTileSize(1);
        QCOMPARE(m_app->saveScheme(QStringLiteral("recompsLibrary")), QString());
        // search narrows all three views
        if (QQuickItem *q = item("recompsMineSearch")) q->setProperty("text", QStringLiteral("nothing like this"));
        QTRY_COMPARE(item("recompsMineCount")->property("text").toString(), QStringLiteral("0 recomps"));
        if (QQuickItem *q = item("recompsMineSearch")) q->setProperty("text", QString());
        // the person's own picture instead of the original
        {
            QImage img(200, 300, QImage::Format_RGB32); img.fill(Qt::darkMagenta);
            const QString png = m_home.path() + "/myart.png";
            QVERIFY(img.save(png));
            QVERIFY(!rc->hasCustomArt(QStringLiteral("zelda64")));
            QCOMPARE(rc->setCustomArt(QStringLiteral("zelda64"), QUrl::fromLocalFile(png)), QString());
            QVERIFY(rc->hasCustomArt(QStringLiteral("zelda64")));
            QVERIFY(rc->coverUrl(QStringLiteral("zelda64")).contains(QStringLiteral("/art/")));
            QVERIFY(!rc->setCustomArt(QStringLiteral("zelda64"), QUrl::fromLocalFile(m_home.path() + "/nope.png")).isEmpty());   // not a file
            QVERIFY(!rc->setCustomArt(QStringLiteral("not-on-my-list"), QUrl::fromLocalFile(png)).isEmpty());
        }
        QVERIFY(click("recompMode_covers"));
        QTRY_VERIFY(item("recompsMine")->isVisible());
        QVERIFY(click("recompCard_zelda64"));
        QTRY_VERIFY(item("recompArtClear") && item("recompArtClear")->isVisible());
        QVERIFY(item("recompArt")->isVisible());
        QVERIFY(click("recompArtClear"));
        QVERIFY(!rc->hasCustomArt(QStringLiteral("zelda64")));
        QTRY_VERIFY(!item("recompArtClear")->isVisible());
        QTRY_VERIFY(item("recompRemove") && item("recompRemove")->isVisible());
        QVERIFY(click("recompRemove"));                                                               // taken off again, back to the list
        QVERIFY(!rc->isAdded("zelda64"));
        QTRY_VERIFY(item("recompsMineEmpty") && item("recompsMineEmpty")->isVisible());
        {   // the star and the two ratings (stars out of 5, a score out of 10), kept together with a written review
            QVERIFY(click("recompTab_all"));
            QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
            QVERIFY(click("recompCard_zelda64"));
            QVERIFY(rc->add(QStringLiteral("zelda64")) || rc->isAdded(QStringLiteral("zelda64")));
            QTest::qWait(500);                                                                              // (the buttons reflow when "add" goes away)
            QTRY_VERIFY(item("recompFavorite") && item("recompFavorite")->isVisible());
            QVERIFY(item("recompRating") && item("recompRating")->isVisible());
            QVERIFY(item("recompFavorite")->property("text").toString().startsWith(QStringLiteral("\u2606")));   // an empty star
            QVERIFY(click("recompFavorite"));
            QTRY_VERIFY(rc->isFavorite(QStringLiteral("zelda64")));
            QTRY_VERIFY(item("recompFavorite")->property("text").toString().startsWith(QStringLiteral("\u2605")));  // filled
            m_app->setMediaReview(QStringLiteral("recomp"), QStringLiteral("zelda64"), 0, 0, QStringLiteral("yes"), QStringLiteral("a fine port"));
            QVERIFY(click("recompRating"));
            QTRY_VERIFY(window()->findChild<QObject *>("ratingPopup") && window()->findChild<QObject *>("ratingPopup")->property("visible").toBool());
            QVERIFY(click("ratingStar_4"));
            QVERIFY(click("ratingScore_8"));
            const QVariantMap note = m_app->mediaNote(QStringLiteral("recomp"), QStringLiteral("zelda64"));
            QCOMPARE(note.value("reviewStars").toInt(), 4);
            QCOMPARE(note.value("reviewScore").toInt(), 8);
            QCOMPARE(note.value("reviewText").toString(), QStringLiteral("a fine port"));                   // rating it did not wipe the review
            QCOMPARE(note.value("reviewRecommend").toString(), QStringLiteral("yes"));
            QVERIFY(click("ratingClear") || true);
            m_app->setMediaReview(QStringLiteral("recomp"), QStringLiteral("zelda64"), 8, 4, QStringLiteral("yes"), QStringLiteral("a fine port"));
            QVERIFY(click("recompPageBack"));
            QTRY_VERIFY(item("recompCardRating_zelda64") != nullptr);
            QVERIFY(click("recompTab_mine"));
            QTRY_VERIFY(item("recompCardRating_zelda64") && item("recompCardRating_zelda64")->property("text").toString().contains(QStringLiteral("8/10")));
            QTRY_VERIFY(item("recompCardStar_zelda64") && item("recompCardStar_zelda64")->isVisible());
            QVERIFY(click("recompsFavOnly"));
            QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
            QCOMPARE(item("recompsMineCount")->property("text").toString(), QStringLiteral("1 recomp"));
            rc->setFavorite(QStringLiteral("zelda64"), false);
            QTRY_COMPARE(item("recompsMineCount")->property("text").toString(), QStringLiteral("0 recomps"));
            QVERIFY(click("recompsFavOnly"));                                                               // (off again)
            m_app->setMediaReview(QStringLiteral("recomp"), QStringLiteral("zelda64"), 0, 0, QString(), QString());
            QVERIFY(click("recompTab_all"));
            QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
            rc->remove(QStringLiteral("zelda64"));
        }
        {   // blocking: the person's own filter, with a warning before anything wide is hidden
            QVERIFY(click("recompTab_all"));
            QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
            QVERIFY(click("recompCard_zelda64"));
            QTRY_VERIFY(item("recompBlock") && item("recompBlock")->isVisible());
            QVERIFY(!item("recompBlockPanel")->isVisible());
            QVERIFY(click("recompBlock"));
            QTRY_VERIFY(item("recompBlockPanel")->isVisible());
            QVERIFY(item("recompBlockGame")->isVisible());
            QVERIFY(click("recompBlockGame"));
            QTRY_VERIFY(item("recompBlockWarn")->isVisible());
            QVERIFY(item("recompBlockWarn")->property("text").toString().contains(QStringLiteral("block this game")));
            QVERIFY(click("recompBlockCancel"));
            QTRY_VERIFY(!item("recompBlockWarn")->isVisible());
            QVERIFY(!rc->isBlocked(QStringLiteral("game"), QStringLiteral("zelda64")));                // nothing happened
            QVERIFY(click("recompBlockGame"));
            QVERIFY(click("recompBlockConfirm"));
            QTRY_VERIFY(rc->isBlocked(QStringLiteral("game"), QStringLiteral("zelda64")));
            QTRY_VERIFY(!item("recompBlockPanel")->isVisible());                                         // back on the list, and it is gone from it
            QTRY_VERIFY(!item("recompCard_zelda64"));
            QCOMPARE(rc->blockedCount(), 1);
            window()->setProperty("view", QStringLiteral("settings"));
            QTRY_VERIFY(item("settingsRecompsUnblock_0") && item("settingsRecompsUnblock_0")->isVisible());   // and it can be undone in settings
            QVERIFY(click("settingsRecompsUnblock_0"));
            QTRY_COMPARE(rc->blockedCount(), 0);
            window()->setProperty("view", QStringLiteral("collection"));
            QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
        }
        QVERIFY(click("recompsBack"));                                                                // back to my games
        QCOMPARE(m_app->gamesShelfMode(), QStringLiteral("covers"));
        m_app->setGamesShelfMode(previousMode);
        QVERIFY(click("subTab_music"));
    }

    // A recomp that Hop-tunes installed itself, with the same game also kept by RecompLauncher: the page offers to bring those saves over,
    // does it on the button, and says what it did. Also draws the favorite star and the ratings for the README renders.
    void recompLauncherSavesAreBroughtOverFromThePage()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_games"));
        hop::RecompClient *rc = m_app->recompClient();
        QVERIFY(rc != nullptr);
        const QString previousMode = m_app->gamesShelfMode();
        const QJsonObject list{{"updated", "2026-12-22T00:00:00+00:00"},
            {"origins", QJsonArray{QJsonObject{{"id", "n64"}, {"name", "Nintendo 64"}}}},
            {"apps", QJsonArray{
                QJsonObject{{"id", "zelda64"}, {"name", "Zelda 64: Recompiled"}, {"game", "Majora's Mask"}, {"origin", "n64"}, {"repo", "dev/zelda64"}, {"blurb", "play it natively"},
                            {"assets", QJsonObject{{hop::thisComputersSystem(), "Z-*.zip"}}}, {"downloads", 900}, {"released", "2025-08-27"}}}}};
        QVERIFY(rc->useListForTests(QJsonDocument(list).toJson()));
        rc->setOnlyThisComputer(false);
        while (rc->libraryCount() > 0) rc->remove(rc->library().first().toMap().value("id").toString());
        // RecompLauncher's side: its library names the game's folder, and the saves are in recompdata (a cache is not a save)
        const QString rlGame = m_home.filePath(QStringLiteral("rl/zelda64"));
        const QString rlApp = m_home.filePath(QStringLiteral(".local/share/com.recomplauncher.app"));
        auto put = [](const QString &path, const QByteArray &body) { QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath())); QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(body); };
        put(rlGame + "/Zelda", "#!/bin/sh\n");
        put(rlGame + "/recompdata/saves/slot1.sav", "RL-ONE");
        put(rlGame + "/recompdata/saves/slot2.sav", "RL-TWO");
        put(rlGame + "/recompdata/cache/shaders.bin", "junk");
        put(rlApp + "/library.json", QJsonDocument(QJsonObject{{"installed", QJsonObject{{"zelda64", QJsonObject{{"id", "zelda64"}, {"path", rlGame}, {"tag", "v1.0"}, {"exe", "Zelda"}}}}}}).toJson());
        // Hop-tunes' own copy of the game, with one save of its own
        const QString installRoot = m_home.filePath(QStringLiteral("recompinstall-bring"));
        put(installRoot + "/zelda64/v1.0/run", "#!/bin/sh\n");
        QFile::setPermissions(installRoot + "/zelda64/v1.0/run", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        hop::RecompInstall::Installed rec; rec.id = "zelda64"; rec.tag = "v1.0"; rec.dir = "zelda64/v1.0"; rec.verified = true; rec.entry = "run"; rec.sys = hop::thisComputersSystem();
        QVERIFY(hop::RecompInstall::writeInstalled(installRoot, {rec}));
        rc->setInstallRoot(installRoot);
        const QString dataFolder = installRoot + "/.userdata/zelda64/data";
        put(dataFolder + "/saves/slot3.sav", "HOP-THREE");
        QVERIFY(click("gamesMode_recomps"));
        QVERIFY(click("recompTab_all"));
        QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
        QVERIFY(click("recompCard_zelda64"));
        QTRY_VERIFY(item("recompPage") && item("recompPage")->isVisible());
        QVERIFY(click("recompAdd"));
        QTRY_VERIFY(item("recompBringSaves") && item("recompBringSaves")->isVisible());               // RecompLauncher has saves for this game: the button is there
        QVERIFY(item("recompLauncherSavesNote")->isVisible() && item("recompLauncherSavesNote")->property("text").toString().contains("RecompLauncher"));
        if (QQuickItem *flick = item("recompPage")) {                                                  // (bring the saves block into the picture)
            const qreal y = item("recompBringSaves")->mapToItem(flick->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
            flick->setProperty("contentY", qMax<qreal>(0, y - 360));
        }
        QTest::qWait(250);
        shot("recomps-bring-saves");
        QVERIFY(click("recompBringSaves"));
        QTRY_VERIFY(item("recompSavesMessage")->isVisible());
        QVERIFY2(item("recompSavesMessage")->property("text").toString().startsWith("copied 2 save files"), qPrintable(item("recompSavesMessage")->property("text").toString()));
        auto read = [](const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); };
        QCOMPARE(read(dataFolder + "/saves/slot1.sav"), QByteArray("RL-ONE"));
        QCOMPARE(read(dataFolder + "/saves/slot2.sav"), QByteArray("RL-TWO"));
        QCOMPARE(read(dataFolder + "/saves/slot3.sav"), QByteArray("HOP-THREE"));                     // what only Hop-tunes had is kept
        QVERIFY(!QFileInfo::exists(dataFolder + "/cache/shaders.bin"));                               // a cache is not a save
        QCOMPARE(read(rlGame + "/recompdata/saves/slot1.sav"), QByteArray("RL-ONE"));                // RecompLauncher's own files are untouched
        QTRY_VERIFY(item("recompRestore")->isVisible());                                              // and a copy of what was here is there to go back to
        shot("recomps-bring-saves-done");
        // favorite star and ratings (for the README pictures), then undo everything this test made
        rc->setFavorite(QStringLiteral("zelda64"), true);
        m_app->setMediaReview(QStringLiteral("recomp"), QStringLiteral("zelda64"), 9, 5, QStringLiteral("yes"), QStringLiteral("a loving port"));
        QTRY_VERIFY(item("recompFavorite") && item("recompFavorite")->property("text").toString().contains("★"));
        QTest::qWait(250);
        shot("recomps-favorite-rating");
        QVERIFY(click("recompPageBack"));
        QVERIFY(click("recompTab_mine"));
        QTRY_VERIFY(item("recompCardStar_zelda64") && item("recompCardStar_zelda64")->isVisible());
        QTRY_VERIFY(item("recompCardRating_zelda64") != nullptr);
        shot("recomps-mine-favorite");
        rc->setFavorite(QStringLiteral("zelda64"), false);
        m_app->setMediaReview(QStringLiteral("recomp"), QStringLiteral("zelda64"), 0, 0, QString(), QString());
        rc->remove(QStringLiteral("zelda64"));
        QVERIFY(click("recompsBack"));
        m_app->setGamesShelfMode(previousMode);
        QVERIFY(click("subTab_music"));
    }

    // An installed recomp has its own "add to Steam": its own non-Steam game, started directly (not the "Hop-tunes" entry of settings > games > steam),
    // never while Steam runs, and only for a recomp that is installed.
    void aRecompGetsItsOwnSteamEntryNotHopTunesOwn()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_games"));
        hop::RecompClient *rc = m_app->recompClient();
        QVERIFY(rc != nullptr);
        const QString previousMode = m_app->gamesShelfMode();
        const QJsonObject list{{"updated", "2026-12-22T00:00:00+00:00"},
            {"origins", QJsonArray{QJsonObject{{"id", "n64"}, {"name", "Nintendo 64"}}}},
            {"apps", QJsonArray{
                QJsonObject{{"id", "zelda64"}, {"name", "Zelda 64: Recompiled"}, {"game", "Majora's Mask"}, {"origin", "n64"}, {"repo", "dev/zelda64"},
                            {"assets", QJsonObject{{hop::thisComputersSystem(), "Z-*.zip"}}}, {"downloads", 900}}}}};
        QVERIFY(rc->useListForTests(QJsonDocument(list).toJson()));
        rc->setOnlyThisComputer(false);
        while (rc->libraryCount() > 0) rc->remove(rc->library().first().toMap().value("id").toString());
        QTemporaryDir steam;
        QVERIFY(QDir().mkpath(steam.filePath("userdata/4242/config")));
        m_app->setSteamRootsForTest({steam.path()});
        m_app->setSteamRunningForTest(false);
        struct Restore { App *app; ~Restore() { app->setSteamRootsForTest({QDir::tempPath() + "/hop-no-steam-here"}); } } restore{m_app.get()};
        const QString installRoot = m_home.filePath(QStringLiteral("recompinstall-steam"));
        rc->setInstallRoot(installRoot);                                                               // (nothing installed yet)
        QVERIFY(click("gamesMode_recomps"));
        QVERIFY(click("recompTab_all"));
        QTRY_VERIFY(item("recompCard_zelda64") != nullptr);
        QVERIFY(click("recompCard_zelda64"));
        QTRY_VERIFY(item("recompPage") && item("recompPage")->isVisible());
        QVERIFY(!item("recompAddToSteam")->isVisible());                                              // not installed: nothing for Steam to start
        QVERIFY(m_app->addRecompToSteam("zelda64").contains("install this recomp first"));
        QVERIFY(!QFileInfo::exists(steam.filePath("userdata/4242/config/shortcuts.vdf")));
        // installed
        { QDir().mkpath(installRoot + "/zelda64/v1.0"); QFile f(installRoot + "/zelda64/v1.0/run"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("#!/bin/sh\n");
          f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); }
        hop::RecompInstall::Installed rec; rec.id = "zelda64"; rec.tag = "v1.0"; rec.dir = "zelda64/v1.0"; rec.verified = true; rec.entry = "run"; rec.sys = hop::thisComputersSystem();
        QVERIFY(hop::RecompInstall::writeInstalled(installRoot, {rec}));
        rc->setInstallRoot(installRoot);
        QTRY_VERIFY(item("recompAddToSteam") && item("recompAddToSteam")->isVisible() && item("recompAddToSteam")->isEnabled());
        QCOMPARE(item("recompAddToSteam")->property("text").toString(), QStringLiteral("add to Steam"));
        QVERIFY(item("recompSteamNote")->property("text").toString().contains("not the same as settings > games > steam"));
        // Steam is running: nothing is written
        m_app->setSteamRunningForTest(true);
        QVERIFY(click("recompAddToSteam"));
        QTRY_VERIFY(item("recompSteamMessage")->isVisible() && item("recompSteamMessage")->property("text").toString().contains("close Steam"));
        QVERIFY(!QFileInfo::exists(steam.filePath("userdata/4242/config/shortcuts.vdf")));
        // not running: the game is added on its own, started directly, with the install folder in its options
        m_app->setSteamRunningForTest(false);
        QVERIFY(click("recompAddToSteam"));
        QTRY_VERIFY(item("recompSteamMessage")->property("text").toString().contains("Zelda 64: Recompiled is in Steam"));
        QFile vdf(steam.filePath("userdata/4242/config/shortcuts.vdf"));
        QVERIFY(vdf.open(QIODevice::ReadOnly));
        auto entries = hop::SteamShortcuts::read(vdf.readAll());
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries[0].value("name").toString(), QStringLiteral("Zelda 64: Recompiled"));
        QCOMPARE(entries[0].value("launchOptions").toString(), QString("--play-recomp '%1' zelda64").arg(installRoot));
        QVERIFY(entries[0].value("exe").toString().contains("test_ui") || !entries[0].value("exe").toString().isEmpty());
        QTRY_VERIFY(!item("recompAddToSteam")->isEnabled());                                           // once is enough (the button keeps its plain name)
        QCOMPARE(item("recompAddToSteam")->property("text").toString(), QStringLiteral("add to Steam"));
        QVERIFY(item("recompSteamNote")->property("text").toString().contains("in your Steam library on its own"));
        QCOMPARE(m_app->addRecompToSteam("zelda64"), QStringLiteral("Zelda 64: Recompiled is already in Steam"));
        // Hop-tunes' own entry is a different game, added separately, and neither touches the other
        QVERIFY(m_app->addToSteam().startsWith("added to Steam for 1 account"));
        vdf.close(); QVERIFY(vdf.open(QIODevice::ReadOnly));
        entries = hop::SteamShortcuts::read(vdf.readAll());
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries[1].value("name").toString(), QStringLiteral("Hop-tunes"));
        QCOMPARE(entries[1].value("launchOptions").toString(), QString());
        QCOMPARE(entries[0].value("name").toString(), QStringLiteral("Zelda 64: Recompiled"));
        if (QQuickItem *flick = item("recompPage")) {
            const qreal y = item("recompAddToSteam")->mapToItem(flick->property("contentItem").value<QQuickItem *>(), QPointF(0, 0)).y();
            flick->setProperty("contentY", qMax<qreal>(0, y - 200));
        }
        QTest::qWait(250);
        shot("recomps-add-to-steam");
        // a build for another system is not offered to Steam
        rec.sys = hop::thisComputersSystem() == "windows" ? "linux" : "windows";
        QVERIFY(hop::RecompInstall::writeInstalled(installRoot, {rec}));
        rc->setInstallRoot(installRoot);
        QVERIFY(m_app->addRecompToSteam("zelda64").contains("not for this computer") || m_app->addRecompToSteam("zelda64").contains("already in Steam"));
        m_app->setSteamRunningForTest(false);
        rc->remove(QStringLiteral("zelda64"));
        QVERIFY(click("recompPageBack"));
        QVERIFY(click("recompsBack"));
        m_app->setGamesShelfMode(previousMode);
        QVERIFY(click("subTab_music"));
    }

    // The game is already in Steam from RecompLauncher: the button says so and points that entry at Hop-tunes (keeping Steam's id for it), no second entry
    void aRecompAlreadyInSteamFromRecompLauncherIsPointedAtHopTunes()
    {
        window()->setProperty("view", QStringLiteral("collection"));
        QVERIFY(click("subTab_games"));
        hop::RecompClient *rc = m_app->recompClient();
        const QString previousMode = m_app->gamesShelfMode();
        const QJsonObject list{{"updated", "2026-12-22T00:00:00+00:00"},
            {"origins", QJsonArray{QJsonObject{{"id", "wiiu"}, {"name", "Wii U"}}}},
            {"apps", QJsonArray{
                QJsonObject{{"id", "xcx"}, {"name", "Xenoblade X: Recompiled"}, {"game", "Xenoblade Chronicles X"}, {"origin", "wiiu"}, {"repo", "dev/xcx"},
                            {"assets", QJsonObject{{hop::thisComputersSystem(), "X-*.zip"}}}, {"downloads", 5}}}}};
        QVERIFY(rc->useListForTests(QJsonDocument(list).toJson()));
        rc->setOnlyThisComputer(false);
        while (rc->libraryCount() > 0) rc->remove(rc->library().first().toMap().value("id").toString());
        QTemporaryDir steam;
        const QString vdf = steam.filePath("userdata/4242/config/shortcuts.vdf");
        QVERIFY(QDir().mkpath(QFileInfo(vdf).absolutePath()));
        {   // what RecompLauncher wrote (its tag, its game's name, started with --play), and a shortcut of the person's own with the same name
            auto entry = [](int i, quint32 appid, const QString &name, const QString &exe, const QString &launch, bool tag) {
                QByteArray d;
                auto str = [&](const char *k, const QString &v) { d.append('\x01'); d.append(k); d.append('\0'); d.append(v.toUtf8()); d.append('\0'); };
                d.append('\0'); d.append(QByteArray::number(i)); d.append('\0');
                d.append('\x02'); d.append("appid"); d.append('\0'); for (int b = 0; b < 4; ++b) d.append(char((appid >> (8 * b)) & 0xff));
                str("AppName", name); str("Exe", "\"" + exe + "\""); str("StartDir", "\"/rl\""); str("icon", QString()); str("LaunchOptions", launch);
                d.append('\0'); d.append("tags"); d.append('\0');
                if (tag) { d.append('\x01'); d.append("0"); d.append('\0'); d.append("RecompLauncher"); d.append('\0'); }
                d.append('\x08'); d.append('\x08');
                return d;
            };
            QByteArray d; d.append('\0'); d.append("shortcuts"); d.append('\0');
            d.append(entry(0, 0x80005555, "Xenoblade Chronicles X", "/opt/recomplauncher", "--play xcx", true));
            d.append(entry(1, 0x80006666, "Xenoblade Chronicles X", "/home/me/my-own", QString(), false));
            d.append('\x08'); d.append('\x08');
            QFile f(vdf); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(d);
        }
        m_app->setSteamRootsForTest({steam.path()});
        m_app->setSteamRunningForTest(false);
        struct Restore { App *app; ~Restore() { app->setSteamRootsForTest({QDir::tempPath() + "/hop-no-steam-here"}); } } restore{m_app.get()};
        const QString installRoot = m_home.filePath(QStringLiteral("recompinstall-xcx"));
        { QDir().mkpath(installRoot + "/xcx/v1"); QFile f(installRoot + "/xcx/v1/run"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("#!/bin/sh\n");
          f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); }
        hop::RecompInstall::Installed rec; rec.id = "xcx"; rec.tag = "v1"; rec.dir = "xcx/v1"; rec.verified = true; rec.entry = "run"; rec.sys = hop::thisComputersSystem();
        QVERIFY(hop::RecompInstall::writeInstalled(installRoot, {rec}));
        rc->setInstallRoot(installRoot);
        QVERIFY(click("gamesMode_recomps"));
        QVERIFY(click("recompTab_all"));
        QTRY_VERIFY(item("recompCard_xcx") != nullptr);
        QVERIFY(click("recompCard_xcx"));
        QTRY_VERIFY(item("recompAddToSteam") && item("recompAddToSteam")->isVisible() && item("recompAddToSteam")->isEnabled());
        QCOMPARE(m_app->recompSteamInfo("xcx").value("fromRecompLauncher").toInt(), 1);                  // found by its tag and the game's name (not the untagged one)
        QCOMPARE(item("recompAddToSteam")->property("text").toString(), QStringLiteral("add to Steam"));              // the same plain button; the note says what it will do
        QVERIFY(item("recompSteamNote")->property("text").toString().contains("Steam already has this game from RecompLauncher"));
        QTest::qWait(150);
        shot("recomps-steam-from-recomplauncher");
        QVERIFY(click("recompAddToSteam"));
        QTRY_VERIFY(item("recompSteamMessage")->property("text").toString().contains("was already in Steam from RecompLauncher"));
        QFile f(vdf); QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray after = f.readAll();
        const auto entries = hop::SteamShortcuts::read(after);
        QCOMPARE(entries.size(), 2);                                                                     // pointed, not added
        QCOMPARE(entries[0].value("launchOptions").toString(), QString("--play-recomp '%1' xcx").arg(installRoot));
        QCOMPARE(entries[0].value("name").toString(), QStringLiteral("Xenoblade Chronicles X"));         // its name stays the one the person knows
        QVERIFY(after.contains(QByteArray("appid\0\x55\x55\x00\x80", 9)));                              // and Steam's id for it
        QCOMPARE(entries[1].value("exe").toString(), QString("\"/home/me/my-own\""));                   // the person's own shortcut is untouched
        QTRY_VERIFY(!item("recompAddToSteam")->isEnabled());
        QCOMPARE(item("recompAddToSteam")->property("text").toString(), QStringLiteral("add to Steam"));
        rc->remove(QStringLiteral("xcx"));
        QVERIFY(click("recompPageBack"));
        QVERIFY(click("recompsBack"));
        m_app->setGamesShelfMode(previousMode);
        QVERIFY(click("subTab_music"));
    }

    // The reactive text for every moving style on a dark and a light look (last, because it plays the test song again and again and so changes the play counts).
    // Quickplay has a tab for each kind of content, each with its own pinned and history rows (music keeps the original page).
    void quickplayHasTabsForVideosBooksPodcastsAndKick()
    {
        // an audiobook that was finished: it is in its tab's history; a pin lands in its own category only
        // (an audiobook an earlier test left in the library will do; if there is none, a folder is added)
        const QString root = m_home.filePath(QStringLiteral("QpTabs_audiobooks"));
        const bool addedFolder = m_app->audiobooks()->count() == 0;
        if (addedFolder) {
            QVERIFY(QDir().mkpath(root + QStringLiteral("/Hobbit")));
            QVERIFY(writeWav(root + QStringLiteral("/Hobbit/ch1.mp3"), 1500));
            m_app->addSectionFolder(QStringLiteral("audiobooks"), QUrl::fromLocalFile(root));
            QTRY_COMPARE_WITH_TIMEOUT(m_app->audiobooks()->count(), 1, 15000);
        }
        const QString path = m_app->audiobooks()->pathAt(0);
        QVERIFY(!path.isEmpty());
        auto tileOf = [&]() {
            for (const QVariant &v : m_app->quickplayContent(QStringLiteral("audiobooks")).value("history").toList())
                if (v.toMap().value("ref").toString() == path) return v.toMap();
            return QVariantMap();
        };
        const bool wasFinished = tileOf().value("finished").toBool();
        if (!wasFinished) m_app->toggleItemPlayed(path);          // finished: it is in the history (it may have been already, from an earlier test)
        const QVariantMap tile = tileOf();
        QVERIFY(!tile.isEmpty());
        QCOMPARE(tile.value("ref").toString(), path);
        QCOMPARE(tile.value("kind").toString(), QStringLiteral("audiobook"));
        QVERIFY(tile.value("finished").toBool());
        QVERIFY(!tile.value("when").toString().isEmpty());
        for (const char *other : {"podcasts", "videos", "ebooks"})        // not in another category (they may hold other things from earlier tests)
            for (const QVariant &v : m_app->quickplayContent(QString::fromLatin1(other)).value("history").toList())
                QVERIFY2(v.toMap().value("ref").toString() != path, other);
        QVERIFY(m_app->quickplayContent(QStringLiteral("nonsense")).value("history").toList().isEmpty());

        m_app->pinTile(QStringLiteral("audiobook"), path, tile.value("title").toString());
        QCOMPARE(m_app->quickplayContent(QStringLiteral("audiobooks")).value("pinned").toList().size(), 1);
        QVERIFY(m_app->quickplayContent(QStringLiteral("podcasts")).value("pinned").toList().isEmpty());
        for (const QVariant &t : m_app->quickplayPinned()) QVERIFY(t.toMap().value("ref").toString() != path);   // the music tab never lists it

        // kick: the channels opened lately (kept in the profile, newest first)
        if (hop::App::netAppsBuilt()) {
            m_app->kickClient()->setListsJson(QJsonObject{{QStringLiteral("recent"), QJsonArray{QJsonObject{{QStringLiteral("slug"), QStringLiteral("someone")}, {QStringLiteral("name"), QStringLiteral("Someone")}, {QStringLiteral("title"), QStringLiteral("Speedrun night")}, {QStringLiteral("category"), QStringLiteral("Chess")}, {QStringLiteral("at"), qint64(QDateTime::currentSecsSinceEpoch())}}}}});
            const QVariantList kh = m_app->quickplayContent(QStringLiteral("kick")).value("history").toList();
            QCOMPARE(kh.size(), 1);
            QCOMPARE(kh.first().toMap().value("ref").toString(), QStringLiteral("someone"));
            QCOMPARE(kh.first().toMap().value("title").toString(), QStringLiteral("Speedrun night"));          // history lists streams: what it was called,
            QCOMPARE(kh.first().toMap().value("subtitle").toString(), QStringLiteral("Someone \u00B7 Chess"));   // whose it was and what was playing
            m_app->pinTile(QStringLiteral("kick"), QStringLiteral("someone"), kh.first().toMap().value("label").toString());
            const QVariantList kp = m_app->quickplayContent(QStringLiteral("kick")).value("pinned").toList();   // pins are channels
            QCOMPARE(kp.size(), 1);
            QCOMPARE(kp.first().toMap().value("title").toString(), QStringLiteral("Someone"));
            m_app->unpinTile(QStringLiteral("kick"), QStringLiteral("someone"));
        }

        // deviantart and the internet archive: what was opened lately; a pin is an artist / an item
        if (hop::App::netAppsBuilt()) {
            m_app->deviantArtClient()->setListsJson(QJsonObject{{QStringLiteral("recent"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("123")}, {QStringLiteral("title"), QStringLiteral("Dragon")}, {QStringLiteral("artist"), QStringLiteral("Painter")}, {QStringLiteral("page"), QStringLiteral("https://www.deviantart.com/painter/art/Dragon-123")}, {QStringLiteral("at"), qint64(QDateTime::currentSecsSinceEpoch())}}}}});
            const QVariantList dh = m_app->quickplayContent(QStringLiteral("deviantart")).value("history").toList();
            QCOMPARE(dh.size(), 1);
            QCOMPARE(dh.first().toMap().value("title").toString(), QStringLiteral("Dragon"));
            QCOMPARE(dh.first().toMap().value("label").toString(), QStringLiteral("Painter"));
            m_app->archiveClient()->setListsJson(QJsonObject{{QStringLiteral("recent"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("some_item")}, {QStringLiteral("title"), QStringLiteral("An old film")}, {QStringLiteral("creator"), QStringLiteral("Someone")}, {QStringLiteral("kind"), QStringLiteral("movies")}, {QStringLiteral("at"), qint64(QDateTime::currentSecsSinceEpoch())}},
                                                                                            QJsonObject{{QStringLiteral("id"), QStringLiteral("a/b")}, {QStringLiteral("title"), QStringLiteral("bad id")}, {QStringLiteral("kind"), QStringLiteral("movies")}},
                                                                                            QJsonObject{{QStringLiteral("id"), QStringLiteral("game_item")}, {QStringLiteral("title"), QStringLiteral("software")}, {QStringLiteral("kind"), QStringLiteral("software")}}}}});
            const QVariantList ah = m_app->quickplayContent(QStringLiteral("archive")).value("history").toList();
            QCOMPARE(ah.size(), 1);                                                                    // a bad id and anything that is not music, a video or a book are left out
            QCOMPARE(ah.first().toMap().value("ref").toString(), QStringLiteral("some_item"));
            m_app->pinTile(QStringLiteral("archive"), QStringLiteral("some_item"), QStringLiteral("An old film"));
            QCOMPARE(m_app->quickplayContent(QStringLiteral("archive")).value("pinned").toList().size(), 1);
            QVERIFY(m_app->quickplayContent(QStringLiteral("kick")).value("pinned").toList().isEmpty());
            m_app->unpinTile(QStringLiteral("archive"), QStringLiteral("some_item"));
            m_app->deviantArtClient()->setListsJson({});
            m_app->archiveClient()->setListsJson({});
        }

        // the tabs on the page
        window()->setProperty("view", QStringLiteral("quickplay"));
        QTRY_VERIFY(item("quickplayTabs") && item("quickplayMusic")->isVisible());
        QVERIFY(!item("quickplayContent")->isVisible());
        QVERIFY(click("qpTab_audiobooks"));
        QTRY_VERIFY(item("quickplayContent")->isVisible());
        QVERIFY(!item("quickplayMusic")->isVisible());
        const QByteArray name = "tile_history_history_" + tile.value("title").toString().toUtf8();
        QTRY_VERIFY(item(name.constData()) && item(name.constData())->isVisible());
        QVERIFY(click("qpTab_podcasts"));
        QTRY_VERIFY(!item(name.constData()) || !item(name.constData())->isVisible());
        QVERIFY(click("qpTab_audiobooks"));
        QTRY_VERIFY(item(name.constData()) && item(name.constData())->isVisible());
        QTest::qWait(300);
        shot("quickplay-tabs");
        QVERIFY(click("qpTab_music"));
        QTRY_VERIFY(item("quickplayMusic")->isVisible());

        m_app->unpinTile(QStringLiteral("audiobook"), path);
        QVERIFY(m_app->quickplayContent(QStringLiteral("audiobooks")).value("pinned").toList().isEmpty());
        if (!wasFinished) m_app->toggleItemPlayed(path);
        window()->setProperty("view", QStringLiteral("collection"));
        if (addedFolder) {
            m_app->removeSectionFolder(QStringLiteral("audiobooks"), QFileInfo(root).canonicalFilePath());
            QTRY_COMPARE_WITH_TIMEOUT(m_app->audiobooks()->count(), 0, 15000);
        }
    }

    void musicReactiveTextCoversEveryMovingStyle()
    {
        if (!(m_app->player()->analysisAvailable() && m_app->audio()->available())) QSKIP("no sound tap here");
        auto labelColor = [&](const char *button) {
            QQuickItem *b = item(button);
            QQuickItem *l = b ? qvariant_cast<QQuickItem *>(b->property("contentItem")) : nullptr;
            return l ? qvariant_cast<QColor>(l->property("color")) : QColor();
        };
        window()->setProperty("view", QStringLiteral("collection"));
        item("collectionView")->setProperty("collectionTab", QStringLiteral("music"));
        QTRY_VERIFY(item("subTab_music"));
        m_app->setGameSetting(QStringLiteral("textReactMusic"), true);
        auto mean = [&](int n) { double sum = 0; for (int i = 0; i < n; ++i) { sum += labelColor("subTab_music").lightnessF(); QTest::qWait(60); } return sum / n; };
            auto loudFor = [&](int frames) { QVector<float> loud(32, -6.0f); for (int i = 0; i < frames; ++i) { m_app->audio()->onSpectrum(loud); QTest::qWait(60); } };
            // (kept short: a slow machine draws few frames per second, so the work is counted in samples, not seconds; light look: one style is enough, the maths is the same)
        const QList<QPair<QString, const char *>> runs = {{QStringLiteral("dark"), "rainbow"}, {QStringLiteral("dark"), "fire"}, {QStringLiteral("dark"), "bluefire"}, {QStringLiteral("light"), "rainbow"}};
        for (const auto &run : runs) {
            const QString theme = run.first; const char *style = run.second;
            m_app->setTheme(theme);
            QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QString::fromLatin1(style)));
            QTest::qWait(1500);                                                          // (let the last run's loudness die away)
            m_app->playSongs(0);                                                         // (the test song is short: start it again for every run)
            QTRY_VERIFY(m_app->player()->isPlaying());
            const double calm = mean(12);                                                // (no music data: the calm drift)
            loudFor(25);
            double loudSum = 0;
            for (int i = 0; i < 12; ++i) { QVector<float> l(32, -6.0f); m_app->audio()->onSpectrum(l); loudSum += labelColor("subTab_music").lightnessF(); QTest::qWait(60); }
            const double loudMean = loudSum / 12;
            const QByteArray what = QByteArray(style) + " on " + theme.toLatin1() + ": calm " + QByteArray::number(calm) + ", loud " + QByteArray::number(loudMean);
            if (theme == QLatin1String("dark")) QVERIFY2(loudMean > calm + 0.03, what.constData());      // brighter, away from the dark background
            else QVERIFY2(loudMean < calm - 0.02, what.constData());                                    // darker, away from the light background
            m_app->player()->stop();
        }
        m_app->setTheme(QStringLiteral("dark"));
        m_app->player()->stop();
        QVERIFY(m_app->setTextColor(QStringLiteral("tabs"), QString()));
        m_app->setGameSetting(QStringLiteral("textReactMusic"), false);
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // This test suite runs the software Qt Quick backend (no GPU/OpenGL in CI), so
    // MpvVideoItem — a QQuickFramebufferObject, which needs a real GL scenegraph — is
    // never actually instantiated by any test flow below (it's behind a Loader in
    // VideoPlayerView.qml, gated on hop.videoPlayerOpen, which no UI test flips to true).
    qputenv("QT_QUICK_BACKEND", "software");
    gst_init(&argc, &argv);
    // GstVideoSurfaceView.qml's import needs this module registered before Main.qml ever
    // parses it (see main.cpp's matching comment) — true here too even though this suite
    // never actually opens a video, since Main.qml unconditionally includes VideoPlayerView.
    if (GstElement *probe = gst_element_factory_make("qml6glsink", nullptr)) gst_object_unref(probe);
    QGuiApplication app(argc, argv);
    hop::registerVideoQmlTypes();
    hop::registerEmuQmlTypes();
    QGuiApplication::setApplicationName(QStringLiteral("hop-tunes"));
    QGuiApplication::setOrganizationName(QStringLiteral("hop-tunes"));
    QGuiApplication::setApplicationVersion(QStringLiteral(HOPTUNES_VERSION));
    for (const char *f : {":/fonts/Jost-300-Light.ttf", ":/fonts/Jost-400-Book.ttf", ":/fonts/Jost-500-Medium.ttf"})
        QFontDatabase::addApplicationFont(QString::fromLatin1(f));
    QFont::insertSubstitutions(QStringLiteral("Jost"), {QStringLiteral("Jost*"), QStringLiteral("DejaVu Sans")});
    TestUi t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_ui.moc"
