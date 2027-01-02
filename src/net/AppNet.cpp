// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "net/AppNet.h"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QTimer>

namespace hop {

namespace {

// A cookie jar that keeps nothing: nothing a site sets is remembered, and nothing is sent back.
class NoCookies : public QNetworkCookieJar {
public:
    using QNetworkCookieJar::QNetworkCookieJar;
    bool insertCookie(const QNetworkCookie &) override { return false; }
    bool updateCookie(const QNetworkCookie &) override { return false; }
    bool setCookiesFromUrl(const QList<QNetworkCookie> &, const QUrl &) override { return false; }
    QList<QNetworkCookie> cookiesForUrl(const QUrl &) const override { return {}; }
};

class QtTransport : public NetTransport {
public:
    QtTransport()
    {
        m_nam.setCookieJar(new NoCookies);
        m_nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);   // AppNet decides where redirects may go
    }
    void get(const QUrl &url, const QByteArray &ua, const QByteArray &accept, NetLimits limits, Done done) override
    {
        QNetworkRequest req(url);
        req.setRawHeader("User-Agent", ua);
        req.setRawHeader("Accept", accept);
        req.setRawHeader("Accept-Language", "en");
        // Accept-Encoding is left to Qt on purpose: it asks for compression itself and unpacks the answer (setting it by hand would
        // switch the unpacking off). DeviantArt wants a User-Agent and compression, and gets both.
        req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
        req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        req.setTransferTimeout(limits.timeoutMs);
        if (!limits.authorization.isEmpty()) req.setRawHeader("Authorization", limits.authorization);
        if (limits.rangeStart >= 0 && limits.rangeLength > 0)
            req.setRawHeader("Range", "bytes=" + QByteArray::number(limits.rangeStart) + "-" + QByteArray::number(limits.rangeStart + limits.rangeLength - 1));
        QNetworkReply *rep = m_nam.get(req);
        m_live.insert(rep);
        QObject::connect(rep, &QNetworkReply::readyRead, rep, [rep, limits] {
            if (rep->bytesAvailable() > limits.maxBody) rep->abort();           // too much: stop
        });
        QObject::connect(rep, &QNetworkReply::finished, rep, [this, rep, done, limits] {
            m_live.remove(rep);
            NetReply r;
            r.status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            r.location = rep->header(QNetworkRequest::LocationHeader).toUrl();
            const QByteArray cr = rep->rawHeader("Content-Range");              // "bytes 0-15/2000"
            if (cr.contains('/')) { bool ok = false; const qint64 t = cr.mid(cr.lastIndexOf('/') + 1).trimmed().toLongLong(&ok); if (ok) r.total = t; }
            if (rep->error() == QNetworkReply::OperationCanceledError) r.error = QStringLiteral("stopped");
            else if (rep->error() == QNetworkReply::TimeoutError) r.error = QStringLiteral("kick did not answer in time");
            else if (rep->error() != QNetworkReply::NoError && r.status == 0) r.error = QStringLiteral("could not connect: ") + rep->errorString();
            else r.body = rep->readAll().left(limits.maxBody);
            if (r.error.isEmpty() && (r.status < 200 || r.status >= 400)) r.error = QStringLiteral("the site answered %1").arg(r.status);
            rep->deleteLater();
            done(std::move(r));
        });
    }
    void abortAll() override
    {
        const auto live = m_live.values();
        m_live.clear();
        for (QNetworkReply *r : live) { r->disconnect(); r->abort(); r->deleteLater(); }
    }
private:
    QNetworkAccessManager m_nam;
    QSet<QNetworkReply *> m_live;
};

} // namespace

AppNet::AppNet(QObject *parent) : QObject(parent) {}
AppNet::~AppNet() = default;

QByteArray AppNet::userAgentFor(const QString &app)
{
    if (app == QLatin1String("deviantart") || app == QLatin1String("recomps") || app == QLatin1String("lunduke")) {
        QString v = QCoreApplication::applicationVersion();
        if (v.isEmpty()) v = QStringLiteral("1");
        return "Mozilla/5.0 (compatible; Hop-tunes/" + v.toLatin1() + "; +https://github.com/theStyleWithin/Hop-tunes)";
    }
    return userAgent();
}

QByteArray AppNet::acceptFor(const QString &app)
{
    if (app == QLatin1String("deviantart")) return "application/rss+xml, application/xml;q=0.9, image/*;q=0.8, */*;q=0.5";
    if (app == QLatin1String("lunduke")) return "application/rss+xml, application/xml;q=0.9, text/html;q=0.8, */*;q=0.5";
    return "application/json, image/*;q=0.8, */*;q=0.5";
}

QStringList AppNet::hostsFor(const QString &app)
{
    if (app == QLatin1String("kick"))
        return {QStringLiteral("kick.com"), QStringLiteral("web.kick.com"), QStringLiteral("images.kick.com"), QStringLiteral("stream.kick.com"), QStringLiteral("files.kick.com"), QStringLiteral("clips.kick.com")};
    if (app == QLatin1String("archive"))      // the Internet Archive: search, details, covers, and the files themselves (they come from servers under archive.org: see below)
        return {QStringLiteral("archive.org")};
    if (app == QLatin1String("recomps"))      // the recomp list (RecompLauncher's public catalog file) and its covers; and, only when the person installs or checks a recomp,
                                              // GitHub's release information and downloads for the developer's project (the files come from GitHub's file servers, below)
        return {QStringLiteral("recomplauncher.com"), QStringLiteral("recompstore.com"), QStringLiteral("api.github.com"), QStringLiteral("github.com")};
    if (app == QLatin1String("deviantart"))   // the public RSS feeds (the pictures come from the media host below)
        return {QStringLiteral("backend.deviantart.com")};
    if (app == QLatin1String("lunduke"))      // the headlines (the public RSS feed) and the articles, all on the news site itself: no pictures, no other site
        return {QStringLiteral("news.lunduke.com")};
    if (app == QLatin1String("steamgriddb"))  // the cover search (the person's own key goes only here); the pictures come from its image servers, below
        return {QStringLiteral("www.steamgriddb.com")};
    if (app == QLatin1String("updates"))      // checking for a new Hop-tunes: GitHub's release information and downloads (the files come from GitHub's file servers, below)
        return {QStringLiteral("api.github.com"), QStringLiteral("github.com")};
    if (app == QLatin1String("ai"))           // Notesy's model downloads: Hugging Face and the Internet Archive (their file servers are below)
        return {QStringLiteral("huggingface.co"), QStringLiteral("archive.org")};
    if (app == QLatin1String("cores"))        // emulator cores (libretro's build server): the person asks for one, one file comes
        return {QStringLiteral("buildbot.libretro.com")};
    return {};
}

QStringList AppNet::streamSuffixesFor(const QString &app)
{
    if (app == QLatin1String("archive")) return {QStringLiteral("archive.org")};            // the file servers (ia800000.us.archive.org and the like): the domain and its subdomains
    if (app == QLatin1String("deviantart")) return {QStringLiteral("wixmp.com")};   // the artwork pictures (not video: the name is older than this app)
    if (app == QLatin1String("steamgriddb")) return {QStringLiteral("steamgriddb.com")};
    if (app == QLatin1String("updates") || app == QLatin1String("recomps")) return {QStringLiteral("githubusercontent.com")};   // release files are sent from objects.githubusercontent.com and the like
    if (app == QLatin1String("ai")) return {QStringLiteral("huggingface.co"), QStringLiteral("hf.co"), QStringLiteral("archive.org")};   // the file servers (cdn-lfs.hf.co, cas-bridge.xethub.hf.co, ia80….archive.org): model files, not video   // the cover pictures (cdn2.steamgriddb.com and the like): not video either
    return app == QLatin1String("kick") ? QStringList{QStringLiteral("live-video.net")} : QStringList{};
}

bool AppNet::streamUrlAllowed(const QString &app, const QUrl &url, QString *why)
{
    auto no = [&](const QString &m) { if (why) *why = m; return false; };
    if (!url.isValid() || url.scheme() != QLatin1String("https")) return no(QStringLiteral("only secure (https) streams are allowed"));
    if (!url.userInfo().isEmpty() || (url.port() != -1 && url.port() != 443)) return no(QStringLiteral("that stream address is not allowed"));
    const QString host = url.host().toLower();
    for (const QString &suffix : streamSuffixesFor(app))
        if (host == suffix || host.endsWith(QLatin1Char('.') + suffix)) return true;
    return no(QStringLiteral("%1 is not a video site this app uses").arg(host));
}

bool AppNet::urlAllowed(const QString &app, const QUrl &url, QString *why)
{
    auto no = [&](const QString &m) { if (why) *why = m; return false; };
    if (!url.isValid() || url.scheme() != QLatin1String("https")) return no(QStringLiteral("only secure (https) addresses are allowed"));
    if (!url.userInfo().isEmpty()) return no(QStringLiteral("addresses with a user name are not allowed"));
    if (url.port() != -1 && url.port() != 443) return no(QStringLiteral("only the standard port is allowed"));
    const QString host = url.host().toLower();
    if (hostsFor(app).contains(host)) return true;
    // the app's video host (a live stream's playlist and pieces): the declared domain and its subdomains, nothing that merely ends alike
    for (const QString &suffix : streamSuffixesFor(app))
        if (host == suffix || host.endsWith(QLatin1Char('.') + suffix)) return true;
    return no(QStringLiteral("%1 is not one of the sites this app uses").arg(url.host()));
}

void AppNet::setAllowed(const QString &app, bool on)
{
    const bool was = m_allowed.contains(app);
    if (on) m_allowed.insert(app); else { m_allowed.remove(app); close(app); }
    if (was != on) emit allowedChanged(app);
}

void AppNet::probe(const QString &app, const QUrl &url, std::function<void(NetReply)> done, NetLimits limits)
{
    QString why;
    if (!m_allowed.contains(app)) { NetReply r; r.error = QStringLiteral("this app is not allowed to use the internet (settings > apps)"); done(r); return; }
    if (!urlAllowed(app, url, &why)) { NetReply r; r.error = why; done(r); return; }
    limits.authorization.clear();
    if (!m_transport) m_transport = std::make_unique<QtTransport>();
    m_transport->get(url, userAgentFor(app), acceptFor(app), limits, std::move(done));
}

void AppNet::open(const QString &app)
{
    m_open.insert(app);
    m_contacted[app].clear();
    emit contactedChanged(app);
    emit opened(app);
}

void AppNet::close(const QString &app)
{
    ++m_epoch[app];                       // answers that are still on the way are dropped
    m_open.remove(app);
    m_contacted[app].clear();
    if (m_transport) m_transport->abortAll();
    emit contactedChanged(app);
    emit closed(app);
}

void AppNet::setTransport(std::unique_ptr<NetTransport> t) { m_transport = std::move(t); }

void AppNet::get(const QString &app, const QUrl &url, std::function<void(NetReply)> done, NetLimits limits)
{
    QString why;
    if (!m_allowed.contains(app)) { NetReply r; r.error = QStringLiteral("this app is not allowed to use the internet (settings > apps)"); done(r); return; }
    if (!m_open.contains(app)) { NetReply r; r.error = QStringLiteral("the app is not open"); done(r); return; }
    if (!urlAllowed(app, url, &why)) { NetReply r; r.error = why; done(r); return; }
    if (!limits.authorization.isEmpty() && !mayAuthorize(app)) { NetReply r; r.error = QStringLiteral("this app may not send a key"); done(r); return; }
    if (!m_transport) m_transport = std::make_unique<QtTransport>();
    fetch(app, url, 0, m_epoch.value(app), limits, std::move(done));
}

void AppNet::fetch(const QString &app, const QUrl &url, int hops, quint64 epoch, NetLimits limits, std::function<void(NetReply)> done)
{
    m_contacted[app].insert(url.host().toLower());
    emit contactedChanged(app);
    QPointer<AppNet> self(this);
    // a key goes to the app's API host only: not to a picture server, and not to wherever a redirect points
    NetLimits send = limits;
    if (!hostsFor(app).contains(url.host().toLower())) send.authorization.clear();
    m_transport->get(url, userAgentFor(app), acceptFor(app), send,
        [self, app, url, hops, epoch, limits, done = std::move(done)](NetReply r) mutable {
            if (!self || self->m_epoch.value(app) != epoch) return;                 // the app was closed meanwhile: nothing is delivered
            if (r.status >= 300 && r.status < 400 && r.location.isValid()) {
                const QUrl next = url.resolved(r.location);
                QString why;
                if (hops >= kMaxRedirects) { NetReply e; e.error = QStringLiteral("too many redirects"); done(e); return; }
                if (!urlAllowed(app, next, &why)) { NetReply e; e.error = QStringLiteral("redirect refused: ") + why; done(e); return; }
                self->fetch(app, next, hops + 1, epoch, limits, std::move(done));
                return;
            }
            done(std::move(r));
        });
}

} // namespace hop
