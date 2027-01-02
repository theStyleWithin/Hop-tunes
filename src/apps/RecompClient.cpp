// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/RecompClient.h"
#include "apps/RecompSaves.h"
#include "apps/RecompAdopt.h"
#include "core/Launcher.h"

#include <QDateTime>
#include <QFileDevice>
#include <memory>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QColor>
#include <QJsonArray>
#include <QPointer>
#include <QSaveFile>
#include <QUrl>
#include <QRegularExpression>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

namespace hop {

namespace {
// Where an installed recomp is: under the root for one Hop-tunes installed, or where RecompLauncher put it (never touched by an uninstall or update)
QString dirOfRecord(const QString &root, const RecompInstall::Installed &i) { return i.ext.isEmpty() ? root + QLatin1Char('/') + i.dir : i.ext; }
QString dataOfRecord(const QString &root, const RecompInstall::Installed &i) { return i.ext.isEmpty() ? RecompSaves::dataDir(root, i.id) : i.ext + QStringLiteral("/recompdata"); }
} // namespace

namespace {
const char *const kListUrl = "https://recomplauncher.com/pc-catalog.json";

// The work after a download, away from the screen's thread: unpack a zip (or keep a single program file) into a folder of its own, then swap it in.
QString placeFiles(const QString &root, const QString &id, const QString &tag, const QString &fileName, const QByteArray &data, QString *entry, bool *appImage)
{
    const QString dir = RecompInstall::versionDir(root, id, tag);
    if (dir.isEmpty()) return QStringLiteral("that release name cannot be used as a folder name");
    const QString part = dir + QStringLiteral(".part");
    QDir(part).removeRecursively();
    QDir().mkpath(QFileInfo(part).absolutePath());
    const bool zip = fileName.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive);
    *appImage = fileName.endsWith(QStringLiteral(".appimage"), Qt::CaseInsensitive);
    if (zip) {
        const QString why = RecompInstall::extractZip(data, part);
        if (!why.isEmpty()) { QDir(part).removeRecursively(); return why; }
    } else {
        QDir().mkpath(part);
        QFile f(part + QLatin1Char('/') + fileName);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) { QDir(part).removeRecursively(); return QStringLiteral("could not write the file (is there room on the disk?)"); }
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | (*appImage ? QFileDevice::ExeOwner : QFileDevice::Permissions()));
        f.close();
    }
    *entry = *appImage && !zip ? fileName : RecompInstall::findEntry(part);
    QDir(dir).removeRecursively();
    if (!QDir().rename(part, dir)) { QDir(part).removeRecursively(); return QStringLiteral("could not put the recomp in its folder"); }
    return {};
}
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
    if (blockedCount() > 0) m_matches.removeIf([this](int i) { return blockedEntry(m_list.entries.at(i)); });      // what the person blocked is not listed
    m_shown = qMin(int(m_matches.size()), qMax(kPage, m_shown));
    m_results.clear();
    for (int i = 0; i < m_shown; ++i) {
        const RecompEntry &e = m_list.entries.at(m_matches.at(i));
        QVariantMap m = e.toMap();
        m.insert("added", isAdded(e.id));
        m.insert("originName", m_list.originName(e.origin));
        m.insert("coverShow", coverUrl(e.id));
        m.insert("favorite", m_favorites.contains(e.id));
        m.insert("installed", m_installedIds.contains(e.id));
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
    m_working.clear();
    m_checkQueue.clear();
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
    m.insert("favorite", m_favorites.contains(id));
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
        if (blockedEntry(a.entry) && !m_installedIds.contains(a.entry.id)) continue;
        QVariantMap m = a.entry.toMap();
        m.insert("added", true);
        m.insert("addedAt", a.at);
        m.insert("originName", m_list.originName(a.entry.origin));
        m.insert("coverShow", coverUrl(a.entry.id));
        m.insert("favorite", m_favorites.contains(a.entry.id));
        m.insert("installed", m_installedIds.contains(a.entry.id));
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
        const QString mine = customArtFile(id);
        if (!mine.isEmpty()) QFile::remove(mine);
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
    if (which != QLatin1String("hero")) { const QString mine = customArtFile(id); if (!mine.isEmpty()) return QUrl::fromLocalFile(mine).toString(); }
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
    auto arr = [](const QStringList &l) { QJsonArray a; for (const QString &x : l) a.append(x); return a; };
    return {{QStringLiteral("library"), lib}, {QStringLiteral("favorites"), arr(QStringList(m_favorites.cbegin(), m_favorites.cend()))},
            {QStringLiteral("blocks"), QJsonObject{{QStringLiteral("games"), arr(QStringList(m_bGames.cbegin(), m_bGames.cend()))},
                                                   {QStringLiteral("developers"), arr(m_bDevs.values())}, {QStringLiteral("series"), arr(m_bSeries.values())},
                                                   {QStringLiteral("tags"), arr(m_bTags.values())}}}};
}

void RecompClient::setListsJson(const QJsonObject &o)
{
    m_library.clear();
    m_bGames.clear(); m_bDevs.clear(); m_bSeries.clear(); m_bTags.clear();
    m_favorites.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("favorites")).toArray()) { const QString id = v.toString(); if (validRecompId(id) && m_favorites.size() < 2000) m_favorites.insert(id); }
    emit favoritesChanged();
    {
        const QJsonObject b = o.value(QStringLiteral("blocks")).toObject();
        auto words = [&](const char *key, QMap<QString, QString> &into) {
            for (const QJsonValue &v : b.value(QString::fromLatin1(key)).toArray()) {
                const QString w = v.toString().simplified().left(80);
                if (!w.isEmpty() && into.size() < 500) into.insert(w.toLower(), w);
            }
        };
        for (const QJsonValue &v : b.value(QStringLiteral("games")).toArray()) { const QString id = v.toString(); if (validRecompId(id) && m_bGames.size() < 500) m_bGames.insert(id); }
        words("developers", m_bDevs); words("series", m_bSeries); words("tags", m_bTags);
        emit blocksChanged();
    }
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

// ======================================================================================================================================
// installing and updating
// ======================================================================================================================================
namespace hop {

void RecompClient::refreshInstalled()
{
    QSet<QString> ids;
    if (!m_root.isEmpty()) for (const auto &i : RecompInstall::readInstalled(m_root)) ids.insert(i.id);
    if (ids == m_installedIds) return;
    m_installedIds = ids;
    rebuildResults();
    emit libraryChanged();
}

void RecompClient::setInstallRoot(const QString &dir)
{
    m_root = dir;
    refreshInstalled();
    m_latest.clear();
    m_step.clear();
    emit installChanged();
}

const RecompEntry *RecompClient::findEntry(const QString &id) const
{
    for (const RecompEntry &x : m_list.entries) if (x.id == id) return &x;
    for (const Added &a : m_library) if (a.entry.id == id) return &a.entry;
    return nullptr;
}

namespace {
// before a version folder is deleted: a copy of the saves its release names, so nothing the person played is lost by an update or an uninstall
void saveCopyBeforeRemoving(const QString &root, const QString &id, const QString &versionDir)
{
    const QString data = RecompSaves::dataDir(root, id);
    const auto places = RecompSaves::placesFor(RecompSaves::readManifest(versionDir, data), versionDir, data);
    bool any = false;
    for (const auto &p : places) if (p.exists && p.files > 0) any = true;
    if (any) RecompSaves::backUp(root, id, places);
}
} // namespace

QVariantMap RecompClient::savesInfo(const QString &id) const
{
    QVariantMap m;
    if (m_root.isEmpty() || !RecompInstall::safeSegment(id)) return m;
    const QString dir = folderOf(id);
    const QString data = dataFolderOf(id);
    const bool installed = !dir.isEmpty();
    m["installed"] = installed;
    m["dataFolder"] = data;
    QVariantList places;
    bool anyFiles = false, known = false;
    if (installed) {
        const auto man = RecompSaves::readManifest(dir, data);
        m["hasManifest"] = man.found;
        for (const auto &p : RecompSaves::placesFor(man, dir, data)) {
            known = true;
            if (p.exists && p.files > 0) anyFiles = true;
            places.append(QVariantMap{{"template", p.tmpl}, {"path", p.path}, {"exists", p.exists}, {"files", p.files}, {"bytes", p.bytes},
                                      {"text", p.exists ? QStringLiteral("%1 file%2").arg(p.files).arg(p.files == 1 ? "" : "s") : QStringLiteral("nothing there yet")}});
        }
    }
    m["known"] = known;
    m["places"] = places;
    m["canBackUp"] = installed && anyFiles;
    const auto copies = RecompSaves::listBackups(m_root, id);
    QVariantList list;
    for (const auto &c : copies) list.append(c);
    m["backups"] = list;
    m["hasData"] = QDir(RecompSaves::userRoot(m_root, id)).exists();
    return m;
}

namespace {
// the folder RecompLauncher put the game in (its library.json says where; RecompLauncher's saves are in "recompdata" inside it)
QString recompLauncherGameFolder(const QStringList &files, const QString &id, const QString &mine)
{
    for (const QString &f : files) {
        const QString folder = RecompAdopt::folderOfGame(f, id);
        if (folder.isEmpty()) continue;
        const QString m = QDir::cleanPath(mine);
        if (!m.isEmpty() && (folder == m || folder.startsWith(m + QLatin1Char('/')))) continue;     // one of ours, not RecompLauncher's
        return folder;
    }
    return {};
}
}

QVariantMap RecompClient::recompLauncherSaves(const QString &id, const QString &file) const
{
    QVariantMap m{{"available", false}, {"shared", false}, {"folder", QString()}, {"files", 0}, {"bytes", 0.0}, {"text", QString()}};
    if (m_root.isEmpty() || !RecompInstall::safeSegment(id)) return m;
    QStringList files;
    if (!file.isEmpty()) files << (file.startsWith(QLatin1String("file:")) ? QUrl(file).toLocalFile() : file); else files = RecompAdopt::libraryFiles();
    if (files.isEmpty()) return m;
    const QString game = recompLauncherGameFolder(files, id, m_root);
    if (game.isEmpty()) return m;
    const QString theirs = game + QStringLiteral("/recompdata");
    m["folder"] = theirs;
    for (const auto &i : RecompInstall::readInstalled(m_root))
        if (i.id == id && !i.ext.isEmpty() && QDir::cleanPath(i.ext) == game) {
            m["shared"] = true;
            m["text"] = QStringLiteral("this recomp is used right where RecompLauncher keeps it, so it already uses the very same saves (%1). nothing to copy.").arg(theirs);
            return m;
        }
    const auto f = RecompSaves::inspectForeignData(theirs);
    m["files"] = f.files; m["bytes"] = double(f.bytes);
    if (!f.found || f.files == 0) return m;
    m["available"] = !folderOf(id).isEmpty();
    m["text"] = QStringLiteral("RecompLauncher has %1 save file%2 for this recomp in %3. \"bring my RecompLauncher saves\" copies them here (nothing newer is overwritten, and a copy of what is here now is made first).")
                    .arg(f.files).arg(f.files == 1 ? QString() : QStringLiteral("s"), theirs);
    return m;
}

QString RecompClient::importRecompLauncherSaves(const QString &id, const QString &file)
{
    if (m_root.isEmpty() || !RecompInstall::safeSegment(id)) return QStringLiteral("nothing is installed");
    if (folderOf(id).isEmpty()) return QStringLiteral("install the recomp first: its saves go into the folder hop-tunes keeps for it");
    const QVariantMap info = recompLauncherSaves(id, file);
    if (info.value(QStringLiteral("shared")).toBool()) return QStringLiteral("this recomp already uses RecompLauncher's own saves folder: nothing to copy");
    if (!info.value(QStringLiteral("available")).toBool()) return QStringLiteral("RecompLauncher has no saves for this recomp on this computer");
    int copied = 0, kept = 0;
    const QString why = RecompSaves::importForeignData(m_root, id, info.value(QStringLiteral("folder")).toString(), dataFolderOf(id), &copied, &kept);
    emit installChanged();
    if (!why.isEmpty()) return why;
    return QStringLiteral("copied %1 save file%2 from RecompLauncher%3. the saves that were here are in \"restore a copy\".")
        .arg(copied).arg(copied == 1 ? QString() : QStringLiteral("s"), kept > 0 ? QStringLiteral(" (%1 left alone: what is here is as new or newer)").arg(kept) : QString());
}

QString RecompClient::dataFolderOf(const QString &id) const
{
    if (m_root.isEmpty()) return {};
    for (const auto &i : RecompInstall::readInstalled(m_root)) if (i.id == id) return dataOfRecord(m_root, i);
    return RecompSaves::dataDir(m_root, id);
}

int RecompClient::installedCount() const { return m_root.isEmpty() ? 0 : int(RecompInstall::readInstalled(m_root).size()); }

QStringList RecompClient::recompLauncherLibraries() const { return RecompAdopt::libraryFiles(); }

QVariantMap RecompClient::adoptFromRecompLauncher(const QString &id, const QString &file)
{
    QVariantMap out{{"libraryFound", false}, {"adopted", 0}, {"alreadyHere", 0}, {"notInList", 0}, {"message", QString()}};
    if (m_root.isEmpty()) { out["message"] = QStringLiteral("a guest keeps nothing: open your profile first"); return out; }
    QStringList files;
    if (!file.isEmpty()) files << (file.startsWith(QLatin1String("file:")) ? QUrl(file).toLocalFile() : file); else files = RecompAdopt::libraryFiles();
    if (files.isEmpty()) {
        out["message"] = QStringLiteral("could not find RecompLauncher's library on this computer. if you keep it somewhere else, choose its library.json yourself.");
        return out;
    }
    auto have = RecompInstall::readInstalled(m_root);
    QSet<QString> hasId;
    for (const auto &i : have) hasId.insert(i.id);
    int adopted = 0, already = 0, notListed = 0, looked = 0;
    QString lastWhy;
    QStringList adoptedIds;
    for (const QString &f : files) {
        QString why;
        const auto found = RecompAdopt::readLibrary(f, &why);
        if (!why.isEmpty()) { lastWhy = why; continue; }
        out["libraryFound"] = true;
        for (const auto &x : found) {
            if (!id.isEmpty() && x.id != id) continue;
            ++looked;
            if (hasId.contains(x.id)) { ++already; continue; }
            if (x.folder == QDir::cleanPath(m_root) || x.folder.startsWith(QDir::cleanPath(m_root) + QLatin1Char('/'))) { ++already; continue; }     // one of ours
            if (!findEntry(x.id)) { ++notListed; continue; }
            RecompInstall::Installed rec;
            rec.id = x.id; rec.tag = x.tag; rec.version = x.tag; rec.file = x.asset; rec.sha256 = x.sha256; rec.verified = x.verified;
            rec.ext = x.folder; rec.entry = x.exe;
            rec.isAppImage = x.exe.endsWith(QStringLiteral(".AppImage"), Qt::CaseInsensitive);
            rec.sys = RecompInstall::guessSystem(x.asset);
            if (rec.sys.isEmpty()) rec.sys = x.exe.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive) ? QStringLiteral("windows") : thisComputersSystem();
            rec.at = QDateTime::currentSecsSinceEpoch();
            have.append(rec);
            hasId.insert(x.id);
            adoptedIds << x.id;
            ++adopted;
        }
    }
    if (adopted > 0) {
        RecompInstall::writeInstalled(m_root, have);
        for (const QString &a : adoptedIds) if (!isAdded(a)) add(a);
        refreshInstalled();
        rebuildResults();
        emit libraryChanged();
        emit installChanged();
    }
    out["adopted"] = adopted; out["alreadyHere"] = already; out["notInList"] = notListed;
    QString msg;
    if (!out["libraryFound"].toBool()) msg = lastWhy.isEmpty() ? QStringLiteral("could not read RecompLauncher's library") : lastWhy;
    else if (adopted > 0) msg = QStringLiteral("found %1 installed by RecompLauncher: %2. they stay where they are; hop-tunes starts them from there.").arg(adopted).arg(adoptedIds.join(QStringLiteral(", ")));
    else if (already > 0) msg = id.isEmpty() ? QStringLiteral("everything RecompLauncher installed is already here") : QStringLiteral("this recomp is already here");
    else if (notListed > 0) msg = QStringLiteral("RecompLauncher has %1 installed that is not in the list you have: get the list first (all recomps > get the list)").arg(notListed);
    else msg = id.isEmpty() ? QStringLiteral("RecompLauncher has no recomps installed that Hop-tunes can use") : QStringLiteral("RecompLauncher has not installed this recomp");
    out["message"] = msg;
    return out;
}

QString RecompClient::savesFolderOf(const QString &id) const
{
    if (m_root.isEmpty()) return {};
    const QString dir = folderOf(id);
    if (dir.isEmpty()) return {};
    const QString data = dataFolderOf(id);
    for (const auto &p : RecompSaves::placesFor(RecompSaves::readManifest(dir, data), dir, data))
        if (p.exists) return QFileInfo(p.path).isDir() ? p.path : QFileInfo(p.path).absolutePath();
    QDir().mkpath(data);
    return data;
}

QString RecompClient::backUpSaves(const QString &id)
{
    if (m_root.isEmpty() || !RecompInstall::safeSegment(id)) return QStringLiteral("nothing is installed");
    const QString dir = folderOf(id);
    if (dir.isEmpty()) return QStringLiteral("this recomp is not installed");
    const QString data = dataFolderOf(id);
    const auto places = RecompSaves::placesFor(RecompSaves::readManifest(dir, data), dir, data);
    if (places.isEmpty()) return QStringLiteral("this recomp does not say where it saves, so Hop-tunes does not know what to copy");
    const QString why = RecompSaves::backUp(m_root, id, places);
    emit installChanged();
    return why;
}

QString RecompClient::restoreSaves(const QString &id, const QString &copy)
{
    if (m_root.isEmpty() || !RecompInstall::safeSegment(id)) return QStringLiteral("nothing is installed");
    const QString dir = folderOf(id);
    if (dir.isEmpty()) return QStringLiteral("install the recomp first: the copy goes back into its folders");
    const QString data = dataFolderOf(id);
    const auto places = RecompSaves::placesFor(RecompSaves::readManifest(dir, data), dir, data);
    const QString why = RecompSaves::restore(m_root, id, copy, dir, data, places);
    emit installChanged();
    return why;
}

QString RecompClient::deleteSaveData(const QString &id)
{
    if (m_root.isEmpty() || !RecompInstall::safeSegment(id)) return QStringLiteral("nothing to delete");
    if (!folderOf(id).isEmpty()) return QStringLiteral("uninstall it first");
    RecompSaves::removeUserData(m_root, id);
    emit installChanged();
    return {};
}

QVariantMap RecompClient::launchSpec(const QString &id) const { return launchSpecFor(m_root, id); }

// One function for "how to start this installed recomp", used by the play button and by the windowless `--play-recomp` that a Steam shortcut starts,
// so both always do exactly the same thing. It needs only where recomps are installed and the recomp's id.
QVariantMap RecompClient::launchSpecFor(const QString &root, const QString &id)
{
    QVariantMap out;
    if (root.isEmpty() || !RecompInstall::safeSegment(id)) { out["problem"] = QStringLiteral("this recomp is not installed"); return out; }
    const RecompInstall::Installed *rec = nullptr;
    const auto records = RecompInstall::readInstalled(root);
    for (const auto &i : records) if (i.id == id) { rec = &i; break; }
    if (!rec) { out["problem"] = QStringLiteral("this recomp is not installed"); return out; }
    const QString dir = dirOfRecord(root, *rec);
    const QString data = dataOfRecord(root, *rec);
    QDir().mkpath(data);
    const auto man = RecompSaves::readManifest(dir, data);
    QString program;
    QStringList args;
    if (!man.program.isEmpty()) { program = QDir(dir).absoluteFilePath(man.program); args = man.args; }      // how its developer says to start it
    else if (!rec->entry.isEmpty() && !rec->entry.contains(QLatin1String(".."))) { const QString p = QDir(dir).absoluteFilePath(rec->entry); if (QFileInfo::exists(p)) program = p; }
    if (program.isEmpty()) { out["problem"] = QStringLiteral("hop-tunes could not tell which file starts this recomp: open its folder and start it from there"); return out; }
    out["program"] = program;
    out["args"] = args;
    out["workDir"] = QFileInfo(program).absolutePath();
    out["env"] = QStringList{QStringLiteral("RECOMPLAUNCHER=1"), QStringLiteral("RECOMPLAUNCHER_DATA=") + data};        // the convention recomps already follow: one data folder, never self-updating
    out["system"] = rec->sys.isEmpty() ? thisComputersSystem() : rec->sys;
    return out;
}

// What `hop-tunes --play-recomp <install folder> <id>` does (a Steam shortcut starts it): start the recomp the way the play button does, with no window, wait for
// it to end and give its exit code. Returns the exit code; `why` is filled when it could not start (a plain sentence).
int RecompClient::playAndWait(const QString &root, const QString &id, QString *why)
{
    auto fail = [&](const QString &m) { if (why) *why = m; return 1; };
    if (!QDir::isAbsolutePath(root) || !QFileInfo(root).isDir()) return fail(QStringLiteral("the folder the recomps are installed in is not there"));
    const QVariantMap spec = launchSpecFor(root, id);
    if (!spec.value(QStringLiteral("problem")).toString().isEmpty()) return fail(spec.value(QStringLiteral("problem")).toString());
    const QString sys = spec.value(QStringLiteral("system")).toString();
    if (sys != thisComputersSystem())
        return fail(QStringLiteral("this is the %1 build: it cannot start on %2. install the %2 build in hop-tunes first").arg(sys, thisComputersSystem()));
    Launcher::Request r;
    r.program = spec.value(QStringLiteral("program")).toString();
    r.args = spec.value(QStringLiteral("args")).toStringList();
    r.env = spec.value(QStringLiteral("env")).toStringList();
    r.workDir = spec.value(QStringLiteral("workDir")).toString();
    int code = 1;
    const QString err = Launcher::runAndWait(r, &code);
    if (!err.isEmpty()) return fail(err);
    return code;
}

QString RecompClient::entryOf(const QString &id) const
{
    if (m_root.isEmpty()) return {};
    for (const auto &i : RecompInstall::readInstalled(m_root))
        if (i.id == id) {
            if (i.entry.isEmpty() || i.entry.contains(QLatin1String(".."))) return {};
            const QString p = QDir(dirOfRecord(m_root, i)).absoluteFilePath(i.entry);
            return QFileInfo::exists(p) ? p : QString();
        }
    return {};
}

QString RecompClient::installedSystem(const QString &id) const
{
    if (m_root.isEmpty()) return {};
    for (const auto &i : RecompInstall::readInstalled(m_root))
        if (i.id == id) return i.sys.isEmpty() ? thisComputersSystem() : i.sys;
    return {};
}

QString RecompClient::folderOf(const QString &id) const
{
    if (m_root.isEmpty()) return {};
    for (const auto &i : RecompInstall::readInstalled(m_root))
        if (i.id == id) return dirOfRecord(m_root, i);
    return {};
}

int RecompClient::updatesAvailable() const
{
    int n = 0;
    if (m_root.isEmpty()) return 0;
    for (const auto &i : RecompInstall::readInstalled(m_root)) {
        const auto it = m_latest.constFind(i.id);
        if (it != m_latest.constEnd() && !RecompInstall::sameRelease(i.tag, it->tag)) ++n;
    }
    return n;
}

QVariantMap RecompClient::installInfo(const QString &id) const
{
    QVariantMap m{{"installed", false}, {"tag", QString()}, {"verified", false}, {"folder", QString()}, {"update", false}, {"latest", QString()},
                  {"busy", m_working == id}, {"status", QString()}, {"message", QString()}, {"canInstall", canInstall()}, {"needsConfirm", false}, {"unsupported", false}};
    if (!m_root.isEmpty())
        for (const auto &i : RecompInstall::readInstalled(m_root))
            if (i.id == id) { m["installed"] = true; m["tag"] = i.tag; m["verified"] = i.verified; m["folder"] = dirOfRecord(m_root, i); m["adopted"] = !i.ext.isEmpty(); m["entry"] = i.entry; m["at"] = i.at; break; }
    const auto l = m_latest.constFind(id);
    if (l != m_latest.constEnd()) {
        m["latest"] = l->tag;
        m["latestDate"] = l->published;
        m["update"] = m.value("installed").toBool() && !RecompInstall::sameRelease(m.value("tag").toString(), l->tag);
    }
    m["choices"] = m_choices.value(id);
    const auto st = m_step.constFind(id);
    if (st != m_step.constEnd()) { m["status"] = st->status; m["message"] = st->message; m["needsConfirm"] = st->needsConfirm; m["unsupported"] = st->unsupported; }
    return m;
}

void RecompClient::finishStep(const QString &id, const QString &status, const QString &message, bool needsConfirm, bool unsupported)
{
    m_step.insert(id, Step{status, message, needsConfirm, unsupported});
    if (status != QLatin1String("choose") && status != QLatin1String("working")) m_choices.remove(id);
    if (status == QLatin1String("installed")) refreshInstalled();
    if (m_working == id && status != QLatin1String("working")) m_working.clear();
    emit installChanged();
}

// the newest release of the recomp's own GitHub project: the "latest" one, else the newest of the list (a project that only publishes pre-releases)
void RecompClient::getRelease(const QString &id, std::function<void(RecompInstall::Release, QString)> done)
{
    const RecompEntry *e = findEntry(id);
    if (!e || !validRecompRepo(e->repo)) { done({}, QStringLiteral("that recomp has no developer project to look at")); return; }
    const QString repo = e->repo;
    NetLimits lim;
    lim.maxBody = 6LL * 1024 * 1024;
    lim.timeoutMs = 25000;
    const quint64 epoch = m_epoch;
    QPointer<RecompClient> self(this);
    auto explain = [](const NetReply &r) {
        if (r.status == 403 || r.status == 429) return QStringLiteral("GitHub is asking to slow down (too many questions from this internet address): try again in a while");
        return r.error.isEmpty() ? QStringLiteral("could not ask GitHub") : QStringLiteral("could not ask GitHub: ") + r.error;
    };
    m_net->get(QLatin1String(kApp), QUrl(QStringLiteral("https://api.github.com/repos/") + repo + QStringLiteral("/releases/latest")),
        [self, epoch, repo, done, lim, explain](NetReply r) {
            if (!self || self->m_epoch != epoch) return;
            if (r.error.isEmpty()) {
                const auto rel = RecompInstall::parseRelease(r.body, repo);
                if (rel.ok) { done(rel, QString()); return; }
                done({}, QStringLiteral("GitHub's answer about this project was not understood"));
                return;
            }
            if (r.status != 404) { done({}, explain(r)); return; }
            self->m_net->get(QLatin1String(kApp), QUrl(QStringLiteral("https://api.github.com/repos/") + repo + QStringLiteral("/releases?per_page=15")),
                [self, epoch, repo, done, explain](NetReply r2) {
                    if (!self || self->m_epoch != epoch) return;
                    if (!r2.error.isEmpty()) { done({}, r2.status == 404 ? QStringLiteral("the developer has not published a release yet") : explain(r2)); return; }
                    const auto rel = RecompInstall::newestFromList(r2.body, repo);
                    if (!rel.ok) { done({}, QStringLiteral("the developer has not published a release yet")); return; }
                    done(rel, QString());
                }, lim);
        }, lim);
}

void RecompClient::checkForUpdate(const QString &id)
{
    if (!m_open || !findEntry(id) || !m_working.isEmpty()) return;
    m_working = id;
    finishStep(id, QStringLiteral("working"), QStringLiteral("asking GitHub for the newest release…"));
    QPointer<RecompClient> self(this);
    getRelease(id, [self, id](RecompInstall::Release r, QString why) {
        if (!self) return;
        if (!why.isEmpty()) { self->finishStep(id, QStringLiteral("error"), why); self->checkNext(); return; }
        self->m_latest.insert(id, r);
        const QVariantMap info = self->installInfo(id);
        self->finishStep(id, QStringLiteral("checked"),
            info.value("update").toBool() ? QStringLiteral("a newer version is out: %1 (you have %2)").arg(r.tag, info.value("tag").toString())
                                          : (info.value("installed").toBool() ? QStringLiteral("up to date (%1)").arg(r.tag) : QStringLiteral("the newest release is %1").arg(r.tag)));
        self->checkNext();
    });
}

void RecompClient::checkAllForUpdates()
{
    if (!m_open || m_root.isEmpty()) return;
    m_checkQueue.clear();
    for (const auto &i : RecompInstall::readInstalled(m_root)) if (findEntry(i.id) && m_checkQueue.size() < 30) m_checkQueue << i.id;
    checkNext();
}

void RecompClient::checkNext()
{
    if (!m_working.isEmpty() || m_checkQueue.isEmpty() || !m_open) return;
    const QString id = m_checkQueue.takeFirst();
    checkForUpdate(id);
    if (m_working != id) checkNext();
}

void RecompClient::install(const QString &id)
{
    QString sys, derived;     // an update installs the same kind of build as before
    if (!m_root.isEmpty())
        for (const auto &i : RecompInstall::readInstalled(m_root))
            if (i.id == id) {
                sys = i.sys;
                derived = i.file;      // "Game-v1.3.0-Win64.zip" -> "Game-*-Win64.zip": the same file of a newer release
                QString bare = i.tag; if (bare.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) bare.remove(0, 1);
                if (derived.contains(i.tag)) derived.replace(i.tag, QStringLiteral("*"));
                else if (!bare.isEmpty() && derived.contains(bare)) derived.replace(bare, QStringLiteral("*"));
                else derived.clear();
            }
    const RecompEntry *e = findEntry(id);
    const bool listed = e && !sys.isEmpty() && e->assets.contains(sys);
    startInstall(id, false, QString(), sys, listed ? QString() : derived);
}
void RecompClient::installBuild(const QString &id, const QString &fileName) { startInstall(id, false, fileName); }
void RecompClient::installAnyway(const QString &id)
{
    const QStringList p = m_pending.value(id);
    startInstall(id, true, p.value(0), p.value(1), p.value(2));
}

// Look the release up and list what can be picked: the person decides (an AppImage, a zip for Windows ...); the right one for this computer comes first.
void RecompClient::showBuilds(const QString &id)
{
    const RecompEntry *e = findEntry(id);
    if (!e) return;
    if (m_root.isEmpty()) { finishStep(id, QStringLiteral("error"), QStringLiteral("a guest session keeps nothing, so nothing can be installed")); return; }
    if (!m_open) { finishStep(id, QStringLiteral("error"), QStringLiteral("this part is not allowed to use the internet yet (settings > apps > recomps)")); return; }
    if (!m_working.isEmpty()) { finishStep(id, QStringLiteral("error"), QStringLiteral("one install at a time: wait for the one that is running")); return; }
    m_working = id;
    m_choices.remove(id);
    finishStep(id, QStringLiteral("working"), QStringLiteral("looking at what the developer released…"));
    QPointer<RecompClient> self(this);
    const RecompEntry entry = *e;
    getRelease(id, [self, id, entry](RecompInstall::Release rel, QString why) {
        if (!self) return;
        if (!why.isEmpty()) { self->finishStep(id, QStringLiteral("error"), why); return; }
        self->m_latest.insert(id, rel);
        const QString mine = thisComputersSystem();
        const QString pattern = entry.assets.value(mine);
        QVariantList list;
        bool markedOne = false;
        for (const auto &a : rel.assets) {
            const QString lower = a.name.toLower();
            const bool unpackable = lower.endsWith(QStringLiteral(".zip")) || lower.endsWith(QStringLiteral(".appimage"));
            const QString sys = RecompInstall::guessSystem(a.name);
            const bool fits = (!pattern.isEmpty() && RecompInstall::globMatches(pattern, a.name)) || (pattern.isEmpty() && sys == mine);
            const bool big = a.size > RecompInstall::kMaxDownload;
            QString note;
            if (!unpackable) note = QStringLiteral("not a .zip or .AppImage: Hop-tunes cannot unpack it (use the developer's page)");
            else if (big) note = QStringLiteral("bigger than 700 MB: use the developer's page");
            else if (!sys.isEmpty() && sys != mine) note = QStringLiteral("a %1 build: Hop-tunes keeps it, but it will not run on %2 by itself").arg(sys, mine);
            const bool rec = fits && unpackable && !big && !markedOne;
            if (rec) markedOne = true;
            list.append(QVariantMap{{"name", a.name}, {"size", a.size}, {"sizeText", a.size >= 1024 * 1024 ? QStringLiteral("%1 MB").arg(a.size / (1024 * 1024)) : QStringLiteral("%1 KB").arg(a.size / 1024)},
                                    {"system", sys}, {"recommended", rec}, {"installable", unpackable && !big}, {"note", note},
                                    {"checksum", !a.sha256.isEmpty() || entry.fileName.value(sys.isEmpty() ? mine : sys) == a.name}});
        }
        std::stable_sort(list.begin(), list.end(), [](const QVariant &x, const QVariant &y) {
            const auto a = x.toMap(), b = y.toMap();
            if (a.value("recommended").toBool() != b.value("recommended").toBool()) return a.value("recommended").toBool();
            if (a.value("installable").toBool() != b.value("installable").toBool()) return a.value("installable").toBool();
            return false;
        });
        self->m_choices.insert(id, list);
        if (list.isEmpty()) { self->finishStep(id, QStringLiteral("error"), QStringLiteral("release %1 has no files to pick from: see the developer's page").arg(rel.tag), false, true); return; }
        self->finishStep(id, QStringLiteral("choose"), QStringLiteral("pick the file to install (release %1)").arg(rel.tag));
    });
}

void RecompClient::startInstall(const QString &id, bool anyway, const QString &exactAsset, const QString &sysChoice, const QString &patternOverride)
{
    const RecompEntry *e = findEntry(id);
    if (!e) return;
    if (m_root.isEmpty()) { finishStep(id, QStringLiteral("error"), QStringLiteral("a guest session keeps nothing, so nothing can be installed")); return; }
    if (!m_open) { finishStep(id, QStringLiteral("error"), QStringLiteral("this part is not allowed to use the internet yet (settings > apps > recomps)")); return; }
    if (!m_working.isEmpty()) { finishStep(id, QStringLiteral("error"), QStringLiteral("one install at a time: wait for the one that is running")); return; }
    const QString system = sysChoice.isEmpty() ? thisComputersSystem() : sysChoice;
    const QString pattern = !patternOverride.isEmpty() ? patternOverride : e->assets.value(system);
    if (pattern.isEmpty() && exactAsset.isEmpty()) { finishStep(id, QStringLiteral("error"), QStringLiteral("no build for %1 is listed for this recomp: see the developer's page").arg(system), false, true); return; }
    m_choices.remove(id);
    m_working = id;
    finishStep(id, QStringLiteral("working"), QStringLiteral("asking GitHub for the newest release…"));
    QPointer<RecompClient> self(this);
    const RecompEntry entry = *e;
    getRelease(id, [self, id, entry, system, pattern, anyway, exactAsset](RecompInstall::Release rel, QString why) {
        if (!self) return;
        auto fail = [&](const QString &m, bool unsupported = false) { self->finishStep(id, QStringLiteral("error"), m, false, unsupported); };
        if (!why.isEmpty()) { fail(why); return; }
        self->m_latest.insert(id, rel);
        RecompInstall::Asset asset;
        if (!exactAsset.isEmpty()) { for (const auto &a : rel.assets) if (a.name == exactAsset) asset = a; }
        else asset = RecompInstall::pickAsset(rel, pattern, entry.fileName.value(system));
        if (asset.url.isEmpty() && !exactAsset.isEmpty()) { fail(QStringLiteral("%1 is not in release %2 any more: look again").arg(exactAsset, rel.tag)); return; }
        if (asset.url.isEmpty()) { fail(QStringLiteral("release %1 has no file for %2 (%3): see the developer's page").arg(rel.tag, system, pattern), true); return; }
        const QString lower = asset.name.toLower();
        if (!lower.endsWith(QStringLiteral(".zip")) && !lower.endsWith(QStringLiteral(".appimage"))) {
            fail(QStringLiteral("%1 is not a kind of file Hop-tunes can unpack yet (only .zip and .AppImage): get it from the developer's page").arg(asset.name), true);
            return;
        }
        if (asset.size > RecompInstall::kMaxDownload) { fail(QStringLiteral("%1 is bigger than Hop-tunes will download here (700 MB): get it from the developer's page").arg(asset.name), true); return; }
        // a checksum: the list's, when it is for this very file, and GitHub's own for the file
        const QString pickedSys = exactAsset.isEmpty() ? system : (RecompInstall::guessSystem(asset.name).isEmpty() ? system : RecompInstall::guessSystem(asset.name));
        const QString fromList = entry.fileName.value(pickedSys) == asset.name ? entry.fileSha.value(pickedSys) : QString();
        if (fromList.isEmpty() && asset.sha256.isEmpty() && !anyway) {
            self->m_pending.insert(id, {exactAsset, system, pattern});
            self->finishStep(id, QStringLiteral("confirm"), QStringLiteral("nobody has published a checksum for %1, so Hop-tunes cannot check it is the file the developer made. install it anyway?").arg(asset.name), true);
            return;
        }
        self->finishStep(id, QStringLiteral("working"), QStringLiteral("downloading %1 (%2 MB)…").arg(asset.name).arg(asset.size / (1024 * 1024)));
        self->m_working = id;
        NetLimits lim;
        lim.maxBody = RecompInstall::kMaxDownload + 2 * 1024 * 1024;
        lim.timeoutMs = 20 * 60 * 1000;
        const quint64 epoch = self->m_epoch;
        self->m_net->get(QLatin1String(kApp), QUrl(asset.url), [self, id, rel, asset, fromList, epoch, pickedSys](NetReply r) {
            if (!self || self->m_epoch != epoch) return;
            if (!r.error.isEmpty()) { self->finishStep(id, QStringLiteral("error"), QStringLiteral("the download failed: ") + r.error); return; }
            bool verified = false;
            const QString got = RecompInstall::sha256Hex(r.body);
            const QString bad = RecompInstall::checkDownload(r.body, fromList, asset.sha256, &verified);
            if (!bad.isEmpty()) { self->finishStep(id, QStringLiteral("error"), bad); return; }
            self->finishStep(id, QStringLiteral("working"), QStringLiteral("unpacking…"));
            self->m_working = id;
            const QString root = self->m_root;
            const QByteArray body = r.body;
            auto *w = new QFutureWatcher<QString>(self);
            auto entryOut = std::make_shared<QString>();
            auto appOut = std::make_shared<bool>(false);
            connect(w, &QFutureWatcher<QString>::finished, self, [self, w, id, rel, asset, verified, got, entryOut, appOut, root, pickedSys, epoch] {
                const QString why = w->result();
                w->deleteLater();
                if (self->m_epoch != epoch) {                       // (another profile was opened while it unpacked: its files are recorded where they went, nothing else)
                    if (why.isEmpty()) {
                        auto all = RecompInstall::readInstalled(root);
                        all.erase(std::remove_if(all.begin(), all.end(), [&](const RecompInstall::Installed &i) { return i.id == id; }), all.end());
                        RecompInstall::Installed rec;
                        rec.id = id; rec.tag = rel.tag; rec.version = rel.tag; rec.file = asset.name; rec.sha256 = got;
                        rec.dir = id + QLatin1Char('/') + rel.tag; rec.verified = verified; rec.at = QDateTime::currentSecsSinceEpoch();
                        rec.isAppImage = *appOut; rec.entry = *entryOut; rec.sys = pickedSys;
                        all.append(rec);
                        RecompInstall::writeInstalled(root, all);
                    }
                    return;
                }
                if (!why.isEmpty()) { self->finishStep(id, QStringLiteral("error"), why); return; }
                auto all = RecompInstall::readInstalled(root);
                const QString oldDirName = [&] { for (const auto &i : all) if (i.id == id) return i.dir; return QString(); }();     // ("" for one RecompLauncher made: that folder is never deleted)
                all.erase(std::remove_if(all.begin(), all.end(), [&](const RecompInstall::Installed &i) { return i.id == id; }), all.end());
                RecompInstall::Installed rec;
                rec.id = id; rec.tag = rel.tag; rec.version = rel.tag; rec.file = asset.name; rec.sha256 = got;
                rec.dir = id + QLatin1Char('/') + rel.tag; rec.verified = verified; rec.at = QDateTime::currentSecsSinceEpoch();
                rec.isAppImage = *appOut; rec.entry = *entryOut; rec.sys = pickedSys;
                all.append(rec);
                RecompInstall::writeInstalled(root, all);
                // the version that worked until now goes only after the new one is in place and recorded
                if (!oldDirName.isEmpty() && oldDirName != rec.dir) {
                    saveCopyBeforeRemoving(root, id, root + QLatin1Char('/') + oldDirName);        // saves kept inside the old folder are copied first
                    QDir(root + QLatin1Char('/') + oldDirName).removeRecursively();
                }
                if (!self->isAdded(id)) self->add(id);
                self->finishStep(id, QStringLiteral("installed"), QStringLiteral("installed %1%2").arg(rel.tag, verified ? QStringLiteral(" (checked against its checksum)") : QStringLiteral(" (no checksum to check it against)")));
                self->rebuildResults();
                emit self->libraryChanged();
            });
            const QString tag = rel.tag, fileName = asset.name;
            w->setFuture(QtConcurrent::run([root, id, tag, fileName, body, entryOut, appOut] { return placeFiles(root, id, tag, fileName, body, entryOut.get(), appOut.get()); }));
        }, lim);
    });
}

void RecompClient::uninstall(const QString &id)
{
    if (m_root.isEmpty() || !RecompInstall::safeSegment(id) || m_working == id) return;
    auto all = RecompInstall::readInstalled(m_root);
    bool had = false;
    for (const auto &i : all) if (i.id == id) had = true;
    if (!had) return;
    all.erase(std::remove_if(all.begin(), all.end(), [&](const RecompInstall::Installed &i) { return i.id == id; }), all.end());
    for (const auto &i : RecompInstall::readInstalled(m_root)) if (i.id == id && i.ext.isEmpty()) saveCopyBeforeRemoving(m_root, id, m_root + QLatin1Char('/') + i.dir);
    RecompInstall::writeInstalled(m_root, all);
    QDir(m_root + QLatin1Char('/') + id).removeRecursively();                           // (the data folder and the copies live elsewhere and stay)
    m_step.remove(id);
    refreshInstalled();
    emit installChanged();
}

} // namespace hop

namespace hop {

// ---- the person's own shelf: library (on the list, not installed) and installed -----------------------------------------------------------------

bool RecompClient::inSection(const QString &id, const QString &section) const
{
    const bool inst = m_installedIds.contains(id);
    if (section == QLatin1String("installed")) return inst;
    if (section == QLatin1String("library")) {      // everything the person added, installed or not (a blocked one stays out of sight unless it is installed)
        for (const Added &a : m_library) if (a.entry.id == id) return inst || !blockedEntry(a.entry);
        return false;
    }
    return false;
}

int RecompClient::sectionCount(const QString &section) const
{
    int n = 0;
    for (const Added &a : m_library) if (inSection(a.entry.id, section)) ++n;
    return n;
}

QVariantList RecompClient::shelfItems(const QString &section, const QString &filter, bool onlyFavorites) const
{
    const QString f = filter.trimmed().toLower();
    QVariantList out;
    for (const Added &a : m_library) {
        if (!inSection(a.entry.id, section)) continue;
        if (onlyFavorites && !m_favorites.contains(a.entry.id)) continue;
        const QString origin = m_list.originName(a.entry.origin);
        if (!f.isEmpty()) {
            const QString hay = (a.entry.name + QLatin1Char(' ') + a.entry.game + QLatin1Char(' ') + origin + QLatin1Char(' ') + a.entry.author).toLower();
            if (!hay.contains(f)) continue;
        }
        const quint32 h = qHash(a.entry.origin, 7);
        const QString cover = coverUrl(a.entry.id);
        out.append(QVariantMap{{QStringLiteral("id"), a.entry.id}, {QStringLiteral("path"), a.entry.id}, {QStringLiteral("title"), a.entry.name},
                               {QStringLiteral("systemName"), origin},
                               {QStringLiteral("systemColor"), QColor::fromHsl(int(h % 360), 120, 110).name()},
                               {QStringLiteral("cover"), cover}, {QStringLiteral("icon"), cover}, {QStringLiteral("tile"), QString()},
                               {QStringLiteral("favorite"), m_favorites.contains(a.entry.id)}, {QStringLiteral("zoom"), 1.0}, {QStringLiteral("panX"), 0.0}, {QStringLiteral("panY"), 0.0}});
    }
    return out;
}

// ---- custom art ----------------------------------------------------------------------------------------------------------------------------------

QString RecompClient::customArtFile(const QString &id) const
{
    if (m_dir.isEmpty() || !validRecompId(id)) return {};
    const QDir d(m_dir + QStringLiteral("/art"));
    const QStringList l = d.entryList({id + QStringLiteral(".*.jpg")}, QDir::Files, QDir::Name);
    return l.isEmpty() ? QString() : d.absoluteFilePath(l.last());
}

bool RecompClient::hasCustomArt(const QString &id) const { return !customArtFile(id).isEmpty(); }

QString RecompClient::setCustomArt(const QString &id, const QUrl &image)
{
    if (m_dir.isEmpty()) return QStringLiteral("a guest keeps nothing: open your profile to add your own pictures");
    if (!validRecompId(id) || !isAdded(id)) return QStringLiteral("put it in your library first");
    const QString path = image.isLocalFile() ? image.toLocalFile() : image.toString();
    const QFileInfo fi(path);
    if (!fi.isFile()) return QStringLiteral("that file could not be found");
    if (fi.size() > 40LL * 1024 * 1024) return QStringLiteral("that picture is too big (over 40 MB)");
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (sz.isValid() && qint64(sz.width()) * sz.height() > 120LL * 1000 * 1000) return QStringLiteral("that picture is too big (over 120 megapixels)");
    QImage img = reader.read();
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (img.width() > 1200 || img.height() > 1800) img = img.scaled(1200, 1800, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QString dir = m_dir + QStringLiteral("/art");
    QDir().mkpath(dir);
    const QString file = dir + QLatin1Char('/') + id + QLatin1Char('.') + QString::number(QDateTime::currentMSecsSinceEpoch()) + QStringLiteral(".jpg");   // (a new name each time: a shown picture is never served stale)
    if (!img.convertToFormat(QImage::Format_RGB32).save(file, "JPG", 90)) return QStringLiteral("could not save the picture");
    QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    for (const QString &old : QDir(dir).entryList({id + QStringLiteral(".*.jpg")}, QDir::Files)) if (dir + QLatin1Char('/') + old != file) QFile::remove(dir + QLatin1Char('/') + old);
    rebuildResults();
    emit libraryChanged();
    return {};
}

void RecompClient::clearCustomArt(const QString &id)
{
    const QString f = customArtFile(id);
    if (f.isEmpty()) return;
    QFile::remove(f);
    rebuildResults();
    emit libraryChanged();
}

} // namespace hop

namespace hop {

// ---- blocks --------------------------------------------------------------------------------------------------------------------------------------

static QString developerOfEntry(const RecompEntry &e) { return (e.aboutDeveloper.isEmpty() ? e.author : e.aboutDeveloper).simplified(); }

bool RecompClient::blockedEntry(const RecompEntry &e) const
{
    if (m_bGames.contains(e.id)) return true;
    const QString dev = developerOfEntry(e).toLower();
    if (!dev.isEmpty() && m_bDevs.contains(dev)) return true;
    const QString ser = e.aboutSeries.simplified().toLower();
    if (!ser.isEmpty() && m_bSeries.contains(ser)) return true;
    for (const QString &t : e.tags) if (m_bTags.contains(t.simplified().toLower())) return true;
    return false;
}

bool RecompClient::isBlocked(const QString &kind, const QString &value) const
{
    const QString v = value.simplified();
    if (kind == QLatin1String("game")) return m_bGames.contains(v);
    if (kind == QLatin1String("developer")) return m_bDevs.contains(v.toLower());
    if (kind == QLatin1String("series")) return m_bSeries.contains(v.toLower());
    if (kind == QLatin1String("tag")) return m_bTags.contains(v.toLower());
    return false;
}

int RecompClient::wouldHide(const QString &kind, const QString &value) const
{
    const QString v = value.simplified(), lv = v.toLower();
    QSet<QString> seen;
    auto hit = [&](const RecompEntry &e) {
        if (kind == QLatin1String("game")) return e.id == v;
        if (kind == QLatin1String("developer")) return developerOfEntry(e).toLower() == lv;
        if (kind == QLatin1String("series")) return e.aboutSeries.simplified().toLower() == lv;
        if (kind == QLatin1String("tag")) { for (const QString &t : e.tags) if (t.simplified().toLower() == lv) return true; }
        return false;
    };
    for (const RecompEntry &e : m_list.entries) if (hit(e)) seen.insert(e.id);
    for (const Added &a : m_library) if (hit(a.entry)) seen.insert(a.entry.id);
    return int(seen.size());
}

bool RecompClient::block(const QString &kind, const QString &value)
{
    const QString v = value.simplified().left(80);
    if (v.isEmpty() || isBlocked(kind, v)) return false;
    if (kind == QLatin1String("game")) { if (!validRecompId(v) || m_bGames.size() >= 500) return false; m_bGames.insert(v); }
    else if (kind == QLatin1String("developer")) { if (m_bDevs.size() >= 500) return false; m_bDevs.insert(v.toLower(), v); }
    else if (kind == QLatin1String("series")) { if (m_bSeries.size() >= 500) return false; m_bSeries.insert(v.toLower(), v); }
    else if (kind == QLatin1String("tag")) { if (m_bTags.size() >= 500) return false; m_bTags.insert(v.toLower(), v); }
    else return false;
    rebuildResults();
    emit blocksChanged();
    emit libraryChanged();
    emit listsEdited();
    return true;
}

void RecompClient::unblock(const QString &kind, const QString &value)
{
    const QString v = value.simplified();
    bool done = false;
    if (kind == QLatin1String("game")) done = m_bGames.remove(v);
    else if (kind == QLatin1String("developer")) done = m_bDevs.remove(v.toLower()) > 0;
    else if (kind == QLatin1String("series")) done = m_bSeries.remove(v.toLower()) > 0;
    else if (kind == QLatin1String("tag")) done = m_bTags.remove(v.toLower()) > 0;
    if (!done) return;
    rebuildResults();
    emit blocksChanged();
    emit libraryChanged();
    emit listsEdited();
}

QVariantList RecompClient::blocked() const
{
    QVariantList out;
    auto add = [&](const char *kind, const QString &value, const QString &label) {
        out.append(QVariantMap{{QStringLiteral("kind"), QString::fromLatin1(kind)}, {QStringLiteral("value"), value}, {QStringLiteral("label"), label},
                               {QStringLiteral("hides"), wouldHide(QString::fromLatin1(kind), value)}});
    };
    for (const QString &id : m_bGames) {
        QString name = id;
        for (const RecompEntry &e : m_list.entries) if (e.id == id) { name = e.name; break; }
        if (name == id) for (const Added &a : m_library) if (a.entry.id == id) { name = a.entry.name; break; }
        add("game", id, name);
    }
    for (const QString &d : m_bDevs) add("developer", d, d);
    for (const QString &d : m_bSeries) add("series", d, d);
    for (const QString &d : m_bTags) add("tag", d, d);
    return out;
}

QVariantMap RecompClient::blockChoices(const QString &id) const
{
    const RecompEntry *e = findEntry(id);
    if (!e) return {};
    QVariantList tags;
    for (const QString &t : e->tags) tags.append(QVariantMap{{QStringLiteral("value"), t}, {QStringLiteral("hides"), wouldHide(QStringLiteral("tag"), t)}, {QStringLiteral("blocked"), isBlocked(QStringLiteral("tag"), t)}});
    const QString dev = developerOfEntry(*e), ser = e->aboutSeries.simplified();
    return {{QStringLiteral("name"), e->name}, {QStringLiteral("gameBlocked"), isBlocked(QStringLiteral("game"), id)},
            {QStringLiteral("developer"), dev}, {QStringLiteral("developerHides"), dev.isEmpty() ? 0 : wouldHide(QStringLiteral("developer"), dev)}, {QStringLiteral("developerBlocked"), !dev.isEmpty() && isBlocked(QStringLiteral("developer"), dev)},
            {QStringLiteral("series"), ser}, {QStringLiteral("seriesHides"), ser.isEmpty() ? 0 : wouldHide(QStringLiteral("series"), ser)}, {QStringLiteral("seriesBlocked"), !ser.isEmpty() && isBlocked(QStringLiteral("series"), ser)},
            {QStringLiteral("tags"), tags}};
}

} // namespace hop

namespace hop {

void RecompClient::setFavorite(const QString &id, bool on)
{
    if (!validRecompId(id)) return;
    if (on) { if (m_favorites.contains(id) || m_favorites.size() >= 2000) return; m_favorites.insert(id); }
    else if (!m_favorites.remove(id)) return;
    rebuildResults();
    emit favoritesChanged();
    emit libraryChanged();
    emit listsEdited();
}

} // namespace hop
