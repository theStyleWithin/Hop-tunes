// SPDX-License-Identifier: GPL-3.0-or-later
#include "apps/RecompClient.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QPointer>
#include <QSaveFile>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

namespace hop {

namespace {
const char *const kListUrl = "https://recomplauncher.com/pc-catalog.json";
}

RecompClient::RecompClient(AppNet *net, QObject *parent) : QObject(parent), m_net(net)
{
    m_query.system = thisComputersSystem();   // a list of what runs here is what people want first; the switch widens it
    connect(&m_parse, &QFutureWatcher<RecompList>::finished, this, [this] {
        m_parsing = false;
        RecompList list = m_parse.result();
        if (!list.ok) { setState(m_list.entries.isEmpty() ? QStringLiteral("error") : QStringLiteral("ready")); setMessage(QStringLiteral("the list the site sent is not in a form this version understands")); emit changed(); return; }
        setMessage(QString());
        applyList(std::move(list), true);
    });
}

void RecompClient::setMessage(const QString &m)
{
    if (m == m_message) return;
    m_message = m;
    emit changed();
}

void RecompClient::setState(const QString &s)
{
    if (s == m_state) return;
    m_state = s;
    emit changed();
}

QString RecompClient::listCopyPath() const { return m_dir.isEmpty() ? QString() : m_dir + QStringLiteral("/catalog.json"); }
QString RecompClient::coverFile(const QString &id) const { return m_dir.isEmpty() || !validRecompId(id) ? QString() : m_dir + QStringLiteral("/covers/") + id + QStringLiteral(".cover"); }

void RecompClient::setDataDir(const QString &dir)
{
    m_dir = dir;
    m_list = {};
    m_state = QStringLiteral("none");
    if (!m_dir.isEmpty()) {
        QFile f(listCopyPath());
        if (f.open(QIODevice::ReadOnly)) {
            RecompList list = recompListFromDisk(f.read(kMaxListBytes));
            if (list.ok) { applyList(std::move(list), false); return; }
        }
    }
    applyList({}, false);
    m_state = QStringLiteral("none");
    emit changed();
}

void RecompClient::applyList(RecompList list, bool fromSite)
{
    m_list = std::move(list);
    m_state = m_list.ok ? QStringLiteral("ready") : QStringLiteral("none");
    bool libraryTouched = false;
    if (m_list.ok)   // what is on the person's list is brought up to date (a new version, a new picture); when it was added stays
        for (Added &a : m_library)
            for (const RecompEntry &e : m_list.entries)
                if (e.id == a.entry.id) { if (e.version != a.entry.version || e.blurb != a.entry.blurb || e.cover != a.entry.cover) libraryTouched = true; a.entry = e; break; }
    rebuildOrigins();
    rebuildResults();
    if (fromSite) saveListCopy();
    emit changed();
    emit listChanged();
    if (libraryTouched) { emit libraryChanged(); emit listsEdited(); }
}

void RecompClient::saveListCopy()
{
    const QString path = listCopyPath();
    if (path.isEmpty() || !m_list.ok) return;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(recompListToDisk(m_list));
    f.commit();
}

void RecompClient::rebuildOrigins()
{
    QHash<QString, int> counts;
    for (const RecompEntry &e : m_list.entries) ++counts[e.origin];
    QList<QPair<int, QString>> order;
    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) order.append({it.value(), it.key()});
    std::sort(order.begin(), order.end(), [&](const auto &a, const auto &b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    m_origins.clear();
    for (const auto &o : order) m_origins.append(QVariantMap{{"id", o.second}, {"name", m_list.originName(o.second)}, {"count", o.first}});
}

void RecompClient::rebuildResults()
{
    m_matches = searchRecomps(m_list, m_query);
    m_shown = qMin(int(m_matches.size()), qMax(kPage, m_shown));
    m_results.clear();
    for (int i = 0; i < m_shown; ++i) {
        const RecompEntry &e = m_list.entries.at(m_matches.at(i));
        QVariantMap m = e.toMap();
        m.insert("added", isAdded(e.id));
        m.insert("originName", m_list.originName(e.origin));
        m.insert("coverShow", coverUrl(e.id));
        m_results.append(m);
    }
    emit resultsChanged();
}

void RecompClient::open()
{
    if (m_open) return;
    if (!m_net->allowed(QLatin1String(kApp))) { setMessage(QStringLiteral("this part is not allowed to use the internet yet: your own list and the list kept on this computer work without it")); return; }
    m_open = true;
    m_net->open(QLatin1String(kApp));
    setMessage(QString());
    rebuildResults();   // the pictures can come now
    emit changed();
}

void RecompClient::close()
{
    ++m_epoch;
    m_busy = 0;
    const bool was = m_open;
    m_open = false;
    if (was) m_net->close(QLatin1String(kApp));
    if (m_state == QLatin1String("loading")) m_state = m_list.ok ? QStringLiteral("ready") : QStringLiteral("none");
    m_message.clear();
    rebuildResults();
    emit changed();
}

void RecompClient::refresh()
{
    if (!m_open) { setMessage(QStringLiteral("this part is not allowed to use the internet yet")); return; }
    if (m_state == QLatin1String("loading")) return;
    setState(QStringLiteral("loading"));
    setMessage(QString());
    NetLimits lim;
    lim.maxBody = kMaxListBytes;
    lim.timeoutMs = 120000;
    const quint64 epoch = m_epoch;
    QPointer<RecompClient> self(this);
    ++m_busy;
    emit changed();
    m_net->get(QLatin1String(kApp), QUrl(QString::fromLatin1(kListUrl)), [self, epoch](NetReply r) {
        if (!self || self->m_epoch != epoch) return;
        if (self->m_busy > 0) --self->m_busy;
        if (!r.error.isEmpty()) {
            self->m_state = self->m_list.ok ? QStringLiteral("ready") : QStringLiteral("error");
            self->setMessage(QStringLiteral("could not get the list: ") + r.error + (self->m_list.ok ? QStringLiteral(" (the list kept on this computer is still here)") : QString()));
            emit self->changed();
            return;
        }
        self->m_parsing = true;
        self->m_parse.setFuture(QtConcurrent::run(parseRecompCatalog, r.body));   // ~18 MB of JSON: read off the screen's thread
        emit self->changed();
    }, lim);
}

bool RecompClient::useListForTests(const QByteArray &json)
{
    RecompList list = parseRecompCatalog(json);
    if (!list.ok) return false;
    applyList(std::move(list), false);
    return true;
}

void RecompClient::search(const QString &text)
{
    const QString t = text.simplified().left(100);
    if (t == m_query.text) return;
    m_query.text = t;
    m_shown = 0;
    rebuildResults();
    emit queryChanged();
}

void RecompClient::setOrigin(const QString &origin)
{
    const QString o = origin.toLower().left(24);
    if (o == m_query.origin) return;
    m_query.origin = o;
    m_shown = 0;
    rebuildResults();
    emit queryChanged();
}

void RecompClient::setSort(const QString &sort)
{
    const QString s = (sort == QLatin1String("new") || sort == QLatin1String("name")) ? sort : QStringLiteral("popular");
    if (s == m_query.sort) return;
    m_query.sort = s;
    m_shown = 0;
    rebuildResults();
    emit queryChanged();
}

void RecompClient::setOnlyThisComputer(bool on)
{
    const QString s = on ? thisComputersSystem() : QString();
    if (s == m_query.system) return;
    m_query.system = s;
    m_shown = 0;
    rebuildResults();
    emit queryChanged();
}

void RecompClient::loadMore()
{
    if (!hasMore()) return;
    m_shown += kPage;
    rebuildResults();
}

QVariantMap RecompClient::detail(const QString &id) const
{
    const RecompEntry *e = nullptr;
    for (const RecompEntry &x : m_list.entries) if (x.id == id) { e = &x; break; }
    if (!e) for (const Added &a : m_library) if (a.entry.id == id) { e = &a.entry; break; }
    if (!e) return {};
    QVariantMap m = e->toMap();
    m.insert("added", isAdded(id));
    m.insert("originName", m_list.originName(e->origin));
    m.insert("coverShow", coverUrl(id));
    m.insert("heroShow", coverUrl(id, QStringLiteral("hero")));
    for (const Added &a : m_library) if (a.entry.id == id) m.insert("addedAt", a.at);
    return m;
}

bool RecompClient::isAdded(const QString &id) const
{
    for (const Added &a : m_library) if (a.entry.id == id) return true;
    return false;
}

QVariantList RecompClient::library() const
{
    QVariantList out;
    for (const Added &a : m_library) {
        QVariantMap m = a.entry.toMap();
        m.insert("added", true);
        m.insert("addedAt", a.at);
        m.insert("originName", m_list.originName(a.entry.origin));
        m.insert("coverShow", coverUrl(a.entry.id));
        out.append(m);
    }
    return out;
}

bool RecompClient::add(const QString &id)
{
    if (isAdded(id) || m_library.size() >= kMaxLibrary) return false;
    for (const RecompEntry &e : m_list.entries) {
        if (e.id != id) continue;
        m_library.prepend({e, QDateTime::currentSecsSinceEpoch()});
        keepCover(e.id, e.cover);
        rebuildResults();
        emit libraryChanged();
        emit listsEdited();
        return true;
    }
    return false;
}

void RecompClient::remove(const QString &id)
{
    for (int i = 0; i < m_library.size(); ++i) {
        if (m_library[i].entry.id != id) continue;
        m_library.removeAt(i);
        const QString f = coverFile(id);
        if (!f.isEmpty()) QFile::remove(f);
        rebuildResults();
        emit libraryChanged();
        emit listsEdited();
        return;
    }
}

// The cover of a recomp on the person's list is kept in the profile, so it shows with no connection.
void RecompClient::keepCover(const QString &id, const QString &url)
{
    const QString file = coverFile(id);
    if (file.isEmpty() || !m_open || !safeRecompMediaUrl(url) || QFile::exists(file)) return;
    NetLimits lim;
    lim.maxBody = kMaxImageBytes;
    lim.timeoutMs = 30000;
    const quint64 epoch = m_epoch;
    QPointer<RecompClient> self(this);
    m_net->get(QLatin1String(kApp), QUrl(url), [self, epoch, id, file](NetReply r) {
        if (!self || self->m_epoch != epoch || !r.error.isEmpty() || !self->isAdded(id)) return;
        if (QImage::fromData(r.body).isNull()) return;                 // only a picture is kept
        QDir().mkpath(QFileInfo(file).absolutePath());
        QSaveFile f(file);
        if (f.open(QIODevice::WriteOnly)) { f.write(r.body); f.commit(); }
        self->rebuildResults();
        emit self->libraryChanged();
    }, lim);
}

QString RecompClient::coverUrl(const QString &id, const QString &which) const
{
    const QString kept = coverFile(id);
    if (which != QLatin1String("hero") && !kept.isEmpty() && QFile::exists(kept)) return QUrl::fromLocalFile(kept).toString();
    if (!m_open) return {};
    const RecompEntry *e = nullptr;
    for (const RecompEntry &x : m_list.entries) if (x.id == id) { e = &x; break; }
    if (!e) for (const Added &a : m_library) if (a.entry.id == id) { e = &a.entry; break; }
    if (!e) return {};
    const QString url = which == QLatin1String("hero") && !e->hero.isEmpty() ? e->hero : e->cover;
    return url.isEmpty() ? QString() : QStringLiteral("image://recomps/") + QString::fromLatin1(QUrl::toPercentEncoding(url));
}

QJsonObject RecompClient::listsJson() const
{
    QJsonArray lib;
    for (const Added &a : m_library) { QJsonObject o = a.entry.toJson(); o.insert(QStringLiteral("addedAt"), double(a.at)); lib.append(o); }
    return {{QStringLiteral("library"), lib}};
}

void RecompClient::setListsJson(const QJsonObject &o)
{
    m_library.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("library")).toArray()) {
        if (m_library.size() >= kMaxLibrary) break;
        const QJsonObject eo = v.toObject();
        const RecompEntry e = RecompEntry::fromJson(eo);
        if (!e.valid() || e.repo.isEmpty()) continue;
        bool dup = false;
        for (const Added &a : m_library) if (a.entry.id == e.id) dup = true;
        if (dup) continue;
        m_library.append({e, qint64(eo.value(QStringLiteral("addedAt")).toDouble())});
    }
    std::stable_sort(m_library.begin(), m_library.end(), [](const Added &a, const Added &b) { return a.at > b.at; });
    rebuildResults();
    emit libraryChanged();
}

} // namespace hop
