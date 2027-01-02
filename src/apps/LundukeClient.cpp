// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/LundukeClient.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QXmlStreamReader>

namespace hop {

namespace {
constexpr const char *kFeed = "https://news.lunduke.com/rss.xml";

}

// "Fri, 01 Jan 2027 18:01:00 GMT" (or with a numeric zone); Qt's own RFC 2822 reader does not take the zone names, so they are turned into +0000 first
qint64 LundukeClient::parseDate(const QString &text)
{
    static const QRegularExpression zone(QStringLiteral("\\s+(GMT|UT|UTC|Z)\\s*$"), QRegularExpression::CaseInsensitiveOption);
    QString t = text.trimmed();
    t.replace(zone, QStringLiteral(" +0000"));
    const QDateTime d = QDateTime::fromString(t, Qt::RFC2822Date);
    return d.isValid() ? d.toSecsSinceEpoch() : 0;
}

QString LundukeClient::clean(const QString &s, int max) { return s.simplified().left(max); }

bool LundukeClient::validLink(const QString &link)
{
    const QUrl u(link);
    return u.isValid() && u.scheme() == QLatin1String("https") && u.userInfo().isEmpty() && (u.port() == -1 || u.port() == 443)
        && u.host().toLower() == QLatin1String("news.lunduke.com") && link.size() <= 400;
}

QString LundukeClient::plainText(const QString &html)
{
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    static const QRegularExpression numeric(QStringLiteral("&#(x[0-9a-fA-F]+|[0-9]+);"));
    QString t = html;
    t.replace(QStringLiteral("<br"), QStringLiteral(" <br"));        // a line break is a space between words, not nothing
    t.remove(tags);
    QString out;
    int last = 0;
    auto it = numeric.globalMatch(t);
    while (it.hasNext()) {
        const auto m = it.next();
        out += t.mid(last, m.capturedStart() - last);
        const QString n = m.captured(1);
        bool ok = false;
        const uint cp = n.startsWith(QLatin1Char('x')) ? n.mid(1).toUInt(&ok, 16) : n.toUInt(&ok, 10);
        if (ok && cp > 0 && cp < 0x110000 && !(cp >= 0xD800 && cp < 0xE000)) out += QString::fromUcs4(reinterpret_cast<const char32_t *>(&cp), 1);
        last = m.capturedEnd();
    }
    out += t.mid(last);
    out.replace(QStringLiteral("&lt;"), QStringLiteral("<")).replace(QStringLiteral("&gt;"), QStringLiteral(">")).replace(QStringLiteral("&quot;"), QStringLiteral("\""))
       .replace(QStringLiteral("&apos;"), QStringLiteral("'")).replace(QStringLiteral("&nbsp;"), QStringLiteral(" ")).replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return out.simplified();
}

QVector<LundukeClient::Article> LundukeClient::parseFeed(const QByteArray &xml)
{
    QVector<Article> out;
    QXmlStreamReader r(xml);
    bool inItem = false;
    Article a;
    QString guid;
    QSet<QString> seen;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            const QString n = r.qualifiedName().toString();
            if (!inItem) { if (n == QLatin1String("item")) { inItem = true; a = Article(); guid.clear(); } continue; }
            if (n == QLatin1String("title")) a.title = clean(plainText(r.readElementText()));
            else if (n == QLatin1String("link")) a.link = r.readElementText().trimmed();
            else if (n == QLatin1String("guid")) guid = r.readElementText().trimmed();
            else if (n == QLatin1String("description")) a.summary = clean(plainText(r.readElementText()), 600);
            else if (n == QLatin1String("category")) { const QString c = clean(plainText(r.readElementText()), 60); if (!c.isEmpty() && !a.categories.contains(c)) a.categories.append(c); }
            else if (n == QLatin1String("pubDate")) { a.published = parseDate(r.readElementText()); }
        } else if (r.isEndElement() && inItem && r.qualifiedName() == QLatin1String("item")) {
            inItem = false;
            if (a.link.isEmpty() && validLink(guid)) a.link = guid;
            if (!validLink(a.link) || a.title.isEmpty()) continue;            // only real stories of the site itself
            a.id = a.link;
            if (seen.contains(a.id)) continue;
            seen.insert(a.id);
            out.append(a);
            if (out.size() >= kMaxFeed) break;
        }
    }
    return out;
}

QVariantList LundukeClient::parseArticle(const QByteArray &html)
{
    QVariantList out;
    static const QRegularExpression scripts(QStringLiteral("<(script|style)\\b.*?</\\1>"), QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    QString page = QString::fromUtf8(html);
    page.remove(scripts);                                                    // (a page's own script can hold text that looks like markup)
    int a = page.indexOf(QStringLiteral("<article class=\"story\""));
    if (a < 0) a = page.indexOf(QStringLiteral("<article"));
    if (a < 0) return out;
    const int b = page.indexOf(QStringLiteral("</article>"), a);
    QString body = page.mid(a, b < 0 ? -1 : b - a);
    const int copy = body.indexOf(QStringLiteral("class=\"copy\""));         // the story itself (the side column with dates and topics comes before it)
    if (copy >= 0) body = body.mid(copy);
    static const QRegularExpression blocks(QStringLiteral("<(h2|h3|p|li)\\b[^>]*>(.*?)</\\1>"), QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    auto it = blocks.globalMatch(body);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString text = plainText(m.captured(2));
        if (text.isEmpty()) continue;
        const QString tag = m.captured(1).toLower();
        out.append(QVariantMap{{QStringLiteral("kind"), tag == QLatin1String("p") ? QStringLiteral("p") : tag == QLatin1String("li") ? QStringLiteral("li") : QStringLiteral("h")},
                               {QStringLiteral("text"), text.left(4000)}});
        if (out.size() >= 400) break;
    }
    return out;
}

LundukeClient::LundukeClient(AppNet *net, QObject *parent) : QObject(parent), m_net(net) {}

void LundukeClient::setMessage(const QString &m)
{
    if (m == m_message) return;
    m_message = m;
    emit changed();
}

int LundukeClient::unreadCount() const
{
    int n = 0;
    for (const Article &a : m_feed) if (!m_read.contains(a.id) && !hiddenByCategory(a)) ++n;
    return n;
}

bool LundukeClient::hiddenByCategory(const Article &a) const
{
    for (const QString &c : a.categories) if (m_hiddenCategories.contains(c, Qt::CaseInsensitive)) return true;
    return false;
}

bool LundukeClient::isSaved(const QString &id) const { for (const QVariant &v : m_saved) if (v.toMap().value(QStringLiteral("id")).toString() == id) return true; return false; }
bool LundukeClient::isFavourite(const QString &id) const { for (const QVariant &v : m_favs) if (v.toMap().value(QStringLiteral("id")).toString() == id) return true; return false; }

const LundukeClient::Article *LundukeClient::find(const QString &id) const
{
    for (const Article &a : m_feed) if (a.id == id) return &a;
    return nullptr;
}

QVariantMap LundukeClient::stored(const QString &id) const
{
    for (const QVariant &v : m_saved) if (v.toMap().value(QStringLiteral("id")).toString() == id) return v.toMap();
    for (const QVariant &v : m_favs) if (v.toMap().value(QStringLiteral("id")).toString() == id) return v.toMap();
    return {};
}

QVariantMap LundukeClient::entry(const Article &a) const
{
    return QVariantMap{{QStringLiteral("id"), a.id}, {QStringLiteral("title"), a.title}, {QStringLiteral("link"), a.link}, {QStringLiteral("summary"), a.summary}, {QStringLiteral("categories"), a.categories},
                       {QStringLiteral("published"), a.published > 0 ? QDateTime::fromSecsSinceEpoch(a.published).toLocalTime().toString(QStringLiteral("yyyy-MM-dd")) : QString()},
                       {QStringLiteral("publishedAt"), qint64(a.published)},
                       {QStringLiteral("saved"), isSaved(a.id)}, {QStringLiteral("favourite"), isFavourite(a.id)}, {QStringLiteral("read"), m_read.contains(a.id)}};
}

// what is kept of an article in the lists: text only, bounded, and only a real address of the site
QVariantMap LundukeClient::keep(const QVariantMap &m)
{
    QStringList cats;
    for (const QString &c : m.value(QStringLiteral("categories")).toStringList()) if (cats.size() < 12 && !clean(c, 60).isEmpty()) cats.append(clean(c, 60));
    return QVariantMap{{QStringLiteral("id"), m.value(QStringLiteral("id")).toString()}, {QStringLiteral("title"), clean(m.value(QStringLiteral("title")).toString())}, {QStringLiteral("link"), m.value(QStringLiteral("link")).toString()},
                       {QStringLiteral("summary"), clean(m.value(QStringLiteral("summary")).toString(), 600)}, {QStringLiteral("categories"), cats},
                       {QStringLiteral("publishedAt"), m.value(QStringLiteral("publishedAt")).toLongLong()}};
}

bool LundukeClient::toggleIn(QVariantList &list, const QVariantMap &item)
{
    const QString id = item.value(QStringLiteral("id")).toString();
    for (int i = 0; i < list.size(); ++i)
        if (list.at(i).toMap().value(QStringLiteral("id")).toString() == id) { list.removeAt(i); return true; }
    if (list.size() >= kMaxKept) return false;
    list.prepend(keep(item));
    return true;
}

void LundukeClient::rebuild()
{
    m_shown.clear();
    m_hiddenCount = 0;
    const bool feedView = m_view == QLatin1String("all") || m_view == QLatin1String("unread");
    if (feedView) {
        for (const Article &a : std::as_const(m_feed)) {
            if (m_view == QLatin1String("unread") && m_read.contains(a.id)) continue;
            if (hiddenByCategory(a)) { ++m_hiddenCount; continue; }
            m_shown.append(entry(a));
        }
    } else {
        // saved and favourite articles are what you picked: your hidden categories do not hide them, and they show without the internet
        for (const QVariant &v : m_view == QLatin1String("saved") ? m_saved : m_favs) {
            const QVariantMap m = v.toMap();
            Article a;
            a.id = m.value(QStringLiteral("id")).toString(); a.title = m.value(QStringLiteral("title")).toString(); a.link = m.value(QStringLiteral("link")).toString();
            a.summary = m.value(QStringLiteral("summary")).toString(); a.categories = m.value(QStringLiteral("categories")).toStringList(); a.published = m.value(QStringLiteral("publishedAt")).toLongLong();
            m_shown.append(entry(a));
        }
    }
    QVariantList cats;
    QHash<QString, int> counts;
    QStringList order;
    for (const Article &a : std::as_const(m_feed))
        for (const QString &c : a.categories) { if (!counts.contains(c)) order.append(c); ++counts[c]; }
    for (const QString &h : std::as_const(m_hiddenCategories)) if (!counts.contains(h)) { order.append(h); counts[h] = 0; }
    std::stable_sort(order.begin(), order.end(), [&](const QString &x, const QString &y) { return counts.value(x) > counts.value(y); });
    for (const QString &c : std::as_const(order))
        cats.append(QVariantMap{{QStringLiteral("name"), c}, {QStringLiteral("count"), counts.value(c)}, {QStringLiteral("hidden"), m_hiddenCategories.contains(c, Qt::CaseInsensitive)}});
    m_categoryList = cats;
    emit articlesChanged();
}

void LundukeClient::setView(const QString &v)
{
    static const QStringList known = {QStringLiteral("all"), QStringLiteral("unread"), QStringLiteral("saved"), QStringLiteral("favourites")};
    if (!known.contains(v) || v == m_view) return;
    m_view = v;
    emit viewChanged();
    rebuild();
}

void LundukeClient::open()
{
    if (m_open) return;
    m_open = true;
    m_net->open(kApp);
    emit openChanged();
    if (!m_net->allowed(kApp)) { setMessage(QStringLiteral("this app is not allowed to use the internet (settings > apps)")); rebuild(); return; }
    refresh();
}

void LundukeClient::close()
{
    if (!m_open) return;
    m_open = false;
    ++m_gen; ++m_articleGen;
    m_net->close(kApp);
    m_loading = false; m_articleLoading = false; m_feed.clear(); m_article.clear(); m_articleError.clear(); m_message.clear(); m_view = QStringLiteral("all");
    emit openChanged(); emit changed(); emit articleChanged(); emit viewChanged();
    rebuild();
}

void LundukeClient::refresh()
{
    if (!m_open || !m_net->allowed(kApp)) return;
    const quint64 gen = ++m_gen;
    m_loading = true;
    setMessage(QString());
    emit changed();
    QPointer<LundukeClient> self(this);
    NetLimits lim;
    lim.maxBody = 2 * 1024 * 1024;
    m_net->get(kApp, QUrl(QString::fromLatin1(kFeed)), [self, gen](NetReply r) {
        if (!self || self->m_gen != gen || !self->m_open) return;
        self->m_loading = false;
        if (!r.error.isEmpty()) { self->setMessage(QStringLiteral("could not load the headlines: ") + r.error); emit self->changed(); self->rebuild(); return; }
        self->m_feed = parseFeed(r.body);
        self->rebuild();
        if (self->m_feed.isEmpty()) self->setMessage(QStringLiteral("the site's feed had no stories in it (its format may have changed)"));
        emit self->changed();
    }, lim);
}

void LundukeClient::openArticle(const QString &id)
{
    if (!m_open) return;
    QVariantMap base;
    if (const Article *a = find(id)) base = entry(*a);
    else { base = stored(id); if (base.isEmpty()) return; base.insert(QStringLiteral("saved"), isSaved(id)); base.insert(QStringLiteral("favourite"), isFavourite(id)); base.insert(QStringLiteral("read"), m_read.contains(id)); }
    const QString link = base.value(QStringLiteral("link")).toString();
    if (!validLink(link)) return;
    if (!m_read.contains(id)) setRead(id, true);
    base.insert(QStringLiteral("read"), true);
    const quint64 gen = ++m_articleGen;
    m_article = base;
    m_article.insert(QStringLiteral("paragraphs"), QVariantList());
    m_articleError.clear();
    m_articleLoading = true;
    emit articleChanged();
    if (!m_net->allowed(kApp)) { m_articleLoading = false; m_articleError = QStringLiteral("this app is not allowed to use the internet (settings > apps)"); emit articleChanged(); return; }
    QPointer<LundukeClient> self(this);
    NetLimits lim;
    lim.maxBody = 2 * 1024 * 1024;
    m_net->get(kApp, QUrl(link), [self, gen](NetReply r) {
        if (!self || self->m_articleGen != gen || !self->m_open) return;
        self->m_articleLoading = false;
        if (!r.error.isEmpty()) { self->m_articleError = QStringLiteral("could not load this article: ") + r.error; emit self->articleChanged(); return; }
        const QVariantList paras = parseArticle(r.body);
        if (paras.isEmpty()) self->m_articleError = QStringLiteral("this page could not be read here (the site's layout may have changed): open it on the website instead");
        self->m_article.insert(QStringLiteral("paragraphs"), paras);
        emit self->articleChanged();
    }, lim);
}

void LundukeClient::closeArticle()
{
    ++m_articleGen;
    m_articleLoading = false; m_article.clear(); m_articleError.clear();
    emit articleChanged();
}

QString LundukeClient::articleText() const
{
    if (m_article.isEmpty()) return QString();
    QStringList parts{m_article.value(QStringLiteral("title")).toString()};
    for (const QVariant &v : m_article.value(QStringLiteral("paragraphs")).toList()) parts.append(v.toMap().value(QStringLiteral("text")).toString());
    return parts.join(QStringLiteral("\n\n"));
}

void LundukeClient::toggleSaved(const QString &id)
{
    QVariantMap item;
    if (const Article *a = find(id)) item = entry(*a); else item = stored(id);
    if (item.isEmpty() || !validLink(item.value(QStringLiteral("link")).toString())) return;
    if (!toggleIn(m_saved, item)) { setMessage(QStringLiteral("you have %1 saved articles, the most there is room for: remove some first").arg(kMaxKept)); return; }
    if (!m_article.isEmpty() && m_article.value(QStringLiteral("id")).toString() == id) { m_article.insert(QStringLiteral("saved"), isSaved(id)); emit articleChanged(); }
    rebuild(); emit listsChanged(); emit listsEdited();
}

void LundukeClient::toggleFavourite(const QString &id)
{
    QVariantMap item;
    if (const Article *a = find(id)) item = entry(*a); else item = stored(id);
    if (item.isEmpty() || !validLink(item.value(QStringLiteral("link")).toString())) return;
    if (!toggleIn(m_favs, item)) { setMessage(QStringLiteral("you have %1 favourite articles, the most there is room for: remove some first").arg(kMaxKept)); return; }
    if (!m_article.isEmpty() && m_article.value(QStringLiteral("id")).toString() == id) { m_article.insert(QStringLiteral("favourite"), isFavourite(id)); emit articleChanged(); }
    rebuild(); emit listsChanged(); emit listsEdited();
}

void LundukeClient::setRead(const QString &id, bool read)
{
    if (id.isEmpty() || id.size() > 400) return;
    if (read) {
        if (m_read.contains(id)) return;
        m_read.append(id);
        while (m_read.size() > kMaxRead) m_read.removeFirst();
    } else if (!m_read.removeOne(id)) return;
    if (!m_article.isEmpty() && m_article.value(QStringLiteral("id")).toString() == id) { m_article.insert(QStringLiteral("read"), read); emit articleChanged(); }
    rebuild(); emit listsChanged(); emit listsEdited();
}

void LundukeClient::markAllRead()
{
    bool any = false;
    for (const QVariant &v : m_shown) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        if (!m_read.contains(id)) { m_read.append(id); any = true; }
    }
    if (!any) return;
    while (m_read.size() > kMaxRead) m_read.removeFirst();
    rebuild(); emit listsChanged(); emit listsEdited();
}

void LundukeClient::hideCategory(const QString &name)
{
    const QString n = clean(name, 60);
    if (n.isEmpty() || m_hiddenCategories.contains(n, Qt::CaseInsensitive) || m_hiddenCategories.size() >= kMaxHiddenCategories) return;
    m_hiddenCategories.append(n);
    rebuild(); emit listsChanged(); emit listsEdited();
}

void LundukeClient::showCategory(const QString &name)
{
    for (int i = 0; i < m_hiddenCategories.size(); ++i)
        if (m_hiddenCategories.at(i).compare(name.trimmed(), Qt::CaseInsensitive) == 0) {
            m_hiddenCategories.removeAt(i);
            rebuild(); emit listsChanged(); emit listsEdited();
            return;
        }
}

void LundukeClient::setReadAloud(bool on)
{
    if (on == m_readAloud) return;
    m_readAloud = on;
    emit listsChanged(); emit listsEdited();
}

QJsonObject LundukeClient::listsJson() const
{
    auto arr = [](const QVariantList &l) { QJsonArray a; for (const QVariant &v : l) a.append(QJsonObject::fromVariantMap(v.toMap())); return a; };
    return QJsonObject{{QStringLiteral("saved"), arr(m_saved)}, {QStringLiteral("favourites"), arr(m_favs)}, {QStringLiteral("read"), QJsonArray::fromStringList(m_read)},
                       {QStringLiteral("hiddenCategories"), QJsonArray::fromStringList(m_hiddenCategories)}, {QStringLiteral("readAloud"), m_readAloud}};
}

void LundukeClient::setListsJson(const QJsonObject &o)
{
    auto articles = [](const QJsonValue &v) {
        QVariantList l;
        QSet<QString> seen;
        for (const QJsonValue &x : v.toArray()) {
            const QVariantMap m = x.toObject().toVariantMap();
            const QString id = m.value(QStringLiteral("id")).toString();
            if (l.size() >= kMaxKept || !validLink(id) || !validLink(m.value(QStringLiteral("link")).toString()) || seen.contains(id)) continue;
            seen.insert(id);
            l.append(keep(m));
        }
        return l;
    };
    m_saved = articles(o.value(QStringLiteral("saved")));
    m_favs = articles(o.value(QStringLiteral("favourites")));
    m_read.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("read")).toArray()) { const QString s = v.toString(); if (validLink(s) && m_read.size() < kMaxRead && !m_read.contains(s)) m_read.append(s); }
    m_hiddenCategories.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("hiddenCategories")).toArray()) {
        const QString s = clean(v.toString(), 60);
        if (!s.isEmpty() && m_hiddenCategories.size() < kMaxHiddenCategories && !m_hiddenCategories.contains(s, Qt::CaseInsensitive)) m_hiddenCategories.append(s);
    }
    m_readAloud = o.value(QStringLiteral("readAloud")).toBool(false);
    rebuild(); emit listsChanged();
}

} // namespace hop
