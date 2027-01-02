// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

namespace hop {

// The only way an app inside Hop-tunes reaches the internet. Nothing else in Hop-tunes opens a network connection, and a test
// checks that (tests/test_net.cpp scans the sources). The gateway enforces, for every request, whatever the app asks for:
//  * the person has allowed that app to use the internet (settings > apps, or the first-open card)
//  * https only, the standard port, no user name in the address, and only the hosts that app has declared
//  * redirects are followed only to another declared host
//  * no cookies, no disk cache, no referrer, a generic user agent, a size limit, a timeout (and, for the SteamGridDB app only, the person's own key to
//    that app's API host and nowhere else)
//  * connections belong to the app being open: closing it drops everything still on the way
// The actual transfer is a NetTransport, so tests can answer from fixtures without a network.

struct NetReply {
    int status = 0;            // HTTP status, 0 when nothing came back
    QByteArray body;
    QString error;             // empty when the reply is usable (2xx); otherwise a short plain sentence
    QUrl location;             // for a redirect
    qint64 total = -1;         // the whole file's size, from Content-Range of a ranged answer (-1 when not said)
};

// How much one answer may hold and how long it may take. The defaults suit pages and pictures; a download asks for more, for one video
// segment at a time (the person chose to download, and the storage limit still applies).
struct NetLimits {
    qint64 maxBody = 8 * 1024 * 1024;
    int timeoutMs = 15000;
    qint64 rangeStart = -1;      // with rangeLength: ask only for this slice of the file (HTTP Range)
    qint64 rangeLength = -1;
    // The one request header an app may add: "Authorization" (for a key the person typed in themselves). Only the SteamGridDB app may use it, it
    // is sent only to that app's API host (never to a picture host, and never on to a redirect target), and it is never logged or listed.
    QByteArray authorization;
};

class NetTransport : public QObject {
public:
    using Done = std::function<void(NetReply)>;
    explicit NetTransport(QObject *parent = nullptr) : QObject(parent) {}
    virtual void get(const QUrl &url, const QByteArray &userAgent, const QByteArray &accept, NetLimits limits, Done done) = 0;
    virtual void abortAll() = 0;
};

class AppNet : public QObject {
    Q_OBJECT
public:
    explicit AppNet(QObject *parent = nullptr);
    ~AppNet() override;

    static constexpr qint64 kMaxBody = 8 * 1024 * 1024;
    static constexpr int kTimeoutMs = 15000;
    static constexpr int kMaxRedirects = 3;

    // the sites an app may contact, by app id ("kick"); empty for an unknown app
    static QStringList hostsFor(const QString &app);
    // the rules above for one address (without the permission): https, port, user info, host
    static bool urlAllowed(const QString &app, const QUrl &url, QString *why = nullptr);
    // The video itself is fetched by the video engine (libmpv or GStreamer), not by this gateway: it may only be given an address of
    // the video host the app declared (https, standard port, no user name). Inside the engine the host cannot be enforced any further.
    static QStringList streamSuffixesFor(const QString &app);
    static bool streamUrlAllowed(const QString &app, const QUrl &url, QString *why = nullptr);
    static QByteArray userAgent() { return "Mozilla/5.0"; }   // the video engines keep this one
    // What the gateway says about itself to an app's own sites: an honest, descriptive name in the usual browser-compatible shape
    // ("Mozilla/5.0 (compatible; name/version; +url)"), which is what bot filters expect from a well-behaved client. A bare
    // "Mozilla/5.0" looks like a script pretending to be a browser, and DeviantArt's CDN may answer it with a 403.
    static QByteArray userAgentFor(const QString &app);
    static QByteArray acceptFor(const QString &app);
    static bool mayAuthorize(const QString &app) { return app == QLatin1String("steamgriddb"); }   // which apps may send a key at all

    // permission: set from the profile (and per session for guests)
    void setAllowed(const QString &app, bool on);
    bool allowed(const QString &app) const { return m_allowed.contains(app); }

    // the app is open / closed: closing drops everything in flight and forgets who was contacted
    void open(const QString &app);
    void close(const QString &app);
    bool isOpen(const QString &app) const { return m_open.contains(app); }
    QStringList contacted(const QString &app) const { QStringList l = m_contacted.value(app).values(); l.sort(); return l; }

    // GET one address for an app; `done` is called once, on the main thread, and never after close()
    void get(const QString &app, const QUrl &url, std::function<void(NetReply)> done, NetLimits limits = {});

    // tests: answer from fixtures instead of the network
    void setTransport(std::unique_ptr<NetTransport> t);

    // One quick question to an app's own site, for the health lights on the apps screen. It is the same gateway (same rules, same
    // permission: an app that is not allowed is never asked), but it needs no open session, is not listed as "contacted", does not
    // follow redirects (any answer at all means the site is up) and carries no key.
    void probe(const QString &app, const QUrl &url, std::function<void(NetReply)> done, NetLimits limits = {});

signals:
    void allowedChanged(const QString &app);
    void contactedChanged(const QString &app);
    void opened(const QString &app);
    void closed(const QString &app);

private:
    void fetch(const QString &app, const QUrl &url, int hops, quint64 epoch, NetLimits limits, std::function<void(NetReply)> done);

    std::unique_ptr<NetTransport> m_transport;
    QSet<QString> m_allowed, m_open;
    QHash<QString, QSet<QString>> m_contacted;
    QHash<QString, quint64> m_epoch;
};

} // namespace hop
