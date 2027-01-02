// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/AppHealth.h"

#include <QPointer>
#include <algorithm>
#include <memory>

namespace hop {

AppHealth::AppHealth(AppNet *net, QObject *parent) : QObject(parent), m_net(net)
{
    // the public pages the apps themselves use; one small question each
    m_entries = {
        {QStringLiteral("archive"), QStringLiteral("internet archive"),
         QStringLiteral("https://archive.org/advancedsearch.php?q=mediatype%3Aaudio&fl%5B%5D=identifier&rows=1&output=json"), {}, false, 0},
        {QStringLiteral("kick"), QStringLiteral("kick"), QStringLiteral("https://web.kick.com/api/v1/livestreams?limit=1"), {}, false, 0},
        {QStringLiteral("deviantart"), QStringLiteral("deviantart"),
         QStringLiteral("https://backend.deviantart.com/rss.xml?type=deviation&q=boost%3Apopular"), {}, false, 0},
    };
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &AppHealth::tick);
    if (m_net) connect(m_net, &AppNet::allowedChanged, this, [this](const QString &app) {
        if (Entry *e = entry(app)) { ++e->gen; e->last.clear(); e->pending = false; }
        emit changed();
        m_lastAsk.invalidate();
        if (m_watching) refresh();
    });
}

AppHealth::Entry *AppHealth::entry(const QString &app)
{
    for (Entry &e : m_entries) if (e.id == app) return &e;
    return nullptr;
}

int AppHealth::classify(const NetReply &r, qint64 ms)
{
    if (r.status == 0 || r.status >= 500) return 2;
    if (r.status == 429 || r.status == 403 || ms > 5000) return 1;
    return 0;                                                       // (a 404 or a redirect means the site answered)
}

QString AppHealth::stateFrom(const QList<int> &last)
{
    if (last.isEmpty()) return QString();
    if (last.size() >= 3 && std::all_of(last.begin(), last.end(), [](int o) { return o == 2; })) return QStringLiteral("down");
    return std::any_of(last.begin(), last.end(), [](int o) { return o != 0; }) ? QStringLiteral("slow") : QStringLiteral("good");
}

QString AppHealth::stateOf(const QString &app) const
{
    for (const Entry &e : m_entries) {
        if (e.id != app) continue;
        if (!m_net || !m_net->allowed(app)) return QStringLiteral("off");
        const QString s = stateFrom(e.last);
        return s.isEmpty() ? QStringLiteral("unknown") : s;
    }
    return QStringLiteral("unknown");
}

QVariantList AppHealth::items() const
{
    QVariantList out;
    for (const Entry &e : m_entries) {
        const QString s = stateOf(e.id);
        QString text;
        if (s == QLatin1String("good")) text = e.name + QStringLiteral(" is up");
        else if (s == QLatin1String("slow")) text = e.name + QStringLiteral(" is slow or partly down");
        else if (s == QLatin1String("down")) text = e.name + QStringLiteral(" looks down");
        else if (s == QLatin1String("off")) text = e.name + QStringLiteral(" is not allowed to use the internet, so it is not checked (settings > apps)");
        else text = QStringLiteral("checking ") + e.name;
        out.append(QVariantMap{{QStringLiteral("id"), e.id}, {QStringLiteral("name"), e.name}, {QStringLiteral("state"), s}, {QStringLiteral("text"), text}});
    }
    return out;
}

void AppHealth::setWatching(bool on)
{
    if (on == m_watching) return;
    m_watching = on;
    if (on) { m_lastAsk.invalidate(); refresh(); }
    else {
        m_timer.stop();
        for (Entry &e : m_entries) { ++e.gen; e.pending = false; }     // whatever is on its way is not used
    }
    emit watchingChanged();
}

void AppHealth::refresh()
{
    if (!m_watching) return;
    if (m_lastAsk.isValid() && m_lastAsk.elapsed() < 3000) return;
    m_lastAsk.start();
    bool any = false;
    for (Entry &e : m_entries) {
        if (m_net && m_net->allowed(e.id)) { if (!e.pending) probe(e); any = true; }
    }
    emit changed();                                              // (an app that is not allowed shows as "off" at once)
    if (any || m_watching) schedule();
}

void AppHealth::probe(Entry &e)
{
    e.pending = true;
    const quint64 gen = ++e.gen;
    const QString id = e.id;
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    NetLimits lim; lim.maxBody = 64 * 1024; lim.timeoutMs = 8000;
    QPointer<AppHealth> self(this);
    m_net->probe(id, QUrl(e.url), [self, id, gen, timer](NetReply r) {
        if (!self) return;
        Entry *en = self->entry(id);
        if (!en || en->gen != gen) return;
        en->pending = false;
        if (r.error == QLatin1String("stopped")) return;         // cut short because an app closed: not the site's fault, asked again next time
        if (r.error.startsWith(QLatin1String("this app is not allowed"))) { emit self->changed(); return; }
        en->last.append(classify(r, timer->elapsed()));
        while (en->last.size() > 3) en->last.removeFirst();
        emit self->changed();
        self->schedule();
    }, lim);
}

void AppHealth::schedule()
{
    if (!m_watching) return;
    // sooner while something looks wrong, so a site that comes back is noticed
    bool trouble = false;
    for (const Entry &e : m_entries) { const QString s = stateFrom(e.last); if (s == QLatin1String("slow") || s == QLatin1String("down")) trouble = true; }
    m_timer.start(qMax(25, trouble ? m_intervalMs / 3 : m_intervalMs));
}

void AppHealth::tick()
{
    m_lastAsk.invalidate();
    refresh();
}

}  // namespace hop
