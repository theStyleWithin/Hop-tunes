// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/RecompCatalog.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>

namespace hop {

namespace {

// One line of text: control characters out, white space tidied, cut to a sensible length.
QString line(const QJsonValue &v, int limit = 200)
{
    QString s = v.isString() ? v.toString() : QString();
    for (QChar &c : s) if (c.unicode() < 0x20 || c.unicode() == 0x7f) c = QLatin1Char(' ');
    return s.simplified().left(limit);
}

// A few paragraphs: only the control characters other than new lines go.
QString para(const QJsonValue &v, int limit = 6000)
{
    QString s = v.isString() ? v.toString() : QString();
    s.remove(QRegularExpression(QStringLiteral("[\\x00-\\x08\\x0b\\x0c\\x0e-\\x1f\\x7f]")));
    s.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    return s.trimmed().left(limit);
}

QStringList lines(const QJsonValue &v, int maxItems, int limit = 80)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray()) {
        const QString s = line(x, limit);
        if (!s.isEmpty() && out.size() < maxItems && !out.contains(s)) out << s;
    }
    return out;
}

qint64 count(const QJsonValue &v) { return v.isDouble() ? qBound<qint64>(0, qint64(v.toDouble()), 100'000'000'000LL) : 0; }

QString mediaUrl(const QJsonValue &v) { const QString s = v.isString() ? v.toString().trimmed() : QString(); return safeRecompMediaUrl(s) ? s : QString(); }

QStringList systemList(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray()) {
        const QString s = x.toString().toLower();
        if ((s == QLatin1String("windows") || s == QLatin1String("linux") || s == QLatin1String("macos")) && !out.contains(s)) out << s;
    }
    return out;
}

RecompEntry entryFrom(const QJsonObject &o)
{
    RecompEntry e;
    e.id = o.value(QStringLiteral("id")).toString();
    if (!validRecompId(e.id)) return {};
    e.name = line(o.value(QStringLiteral("name")), 120);
    e.game = line(o.value(QStringLiteral("game")), 160);
    e.origin = line(o.value(QStringLiteral("origin")), 24).toLower();
    const QString repo = o.value(QStringLiteral("repo")).toString().trimmed();
    e.repo = validRecompRepo(repo) ? repo : QString();
    e.version = line(o.value(QStringLiteral("version")), 40);
    e.released = line(o.value(QStringLiteral("released")), 12);
    e.size = line(o.value(QStringLiteral("size")), 24);
    e.blurb = line(o.value(QStringLiteral("blurb")), 400);
    e.description = para(o.value(QStringLiteral("description")));
    e.needs = line(o.value(QStringLiteral("needs")), 600);
    e.credits = para(o.value(QStringLiteral("credits")), 1500);
    e.author = line(o.value(QStringLiteral("author")), 80);
    e.license = line(o.value(QStringLiteral("license")), 40);
    e.genre = line(o.value(QStringLiteral("genre")), 40);
    e.cover = mediaUrl(o.value(QStringLiteral("cover")));
    e.hero = mediaUrl(o.value(QStringLiteral("hero")));
    e.icon = mediaUrl(o.value(QStringLiteral("icon")));
    e.systems = systemList(o.value(QStringLiteral("systems")));
    e.tags = lines(o.value(QStringLiteral("tags")), 12, 40);
    e.features = lines(o.value(QStringLiteral("features")), 16, 120);
    e.downloads = count(o.value(QStringLiteral("downloads")));
    e.stars = count(o.value(QStringLiteral("stars")));
    e.players = count(o.value(QStringLiteral("players")));
    for (const char *sys : {"windows", "linux", "macos"}) {
        const QString k = QLatin1String(sys);
        const QString pat = line(o.value(QStringLiteral("assets")).toObject().value(k), 200);
        if (!pat.isEmpty() && !pat.contains(QLatin1Char('/')) && !pat.contains(QLatin1Char('\\'))) e.assets.insert(k, pat);
        const QJsonObject f = o.value(QStringLiteral("files")).toObject().value(k).toObject();
        const QString fname = line(f.value(QStringLiteral("name")), 200), sha = f.value(QStringLiteral("sha256")).toString().toLower();
        static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
        if (!fname.isEmpty() && !fname.contains(QLatin1Char('/')) && !fname.contains(QLatin1Char('\\'))) e.fileName.insert(k, fname);
        if (hex.match(sha).hasMatch()) e.fileSha.insert(k, sha);
    }
    const QJsonObject about = o.value(QStringLiteral("about")).toObject();
    e.aboutDeveloper = line(about.value(QStringLiteral("developer")), 160);
    e.aboutPublisher = line(about.value(QStringLiteral("publisher")), 160);
    e.aboutSummary = para(about.value(QStringLiteral("summary")), 3000);
    e.aboutReleased = line(about.value(QStringLiteral("released")), 12);
    e.aboutSeries = line(about.value(QStringLiteral("series")), 120);
    e.aboutGenres = lines(about.value(QStringLiteral("genres")), 8, 40);
    e.aboutRating = qBound(0, int(about.value(QStringLiteral("rating")).toDouble()), 100);
    return e;
}

QString lower(const QString &s) { return s.toLower(); }

} // namespace

bool validRecompId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,79}$"));
    return re.match(id).hasMatch();
}

bool validRecompRepo(const QString &repo)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.-]{1,100}/[A-Za-z0-9_.-]{1,100}$"));
    return re.match(repo).hasMatch() && !repo.contains(QStringLiteral(".."));
}

bool safeRecompMediaUrl(const QString &url)
{
    const QUrl u(url, QUrl::StrictMode);
    return u.isValid() && u.scheme() == QLatin1String("https") && u.host().toLower() == QLatin1String("recompstore.com")
        && u.userInfo().isEmpty() && (u.port() == -1 || u.port() == 443) && url.size() <= 300 && u.path().startsWith(QLatin1String("/media/"));
}

QString recompRepoUrl(const QString &repo) { return validRecompRepo(repo) ? QStringLiteral("https://github.com/") + repo : QString(); }

QString thisComputersSystem()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#else
    return QStringLiteral("linux");
#endif
}

QString RecompList::originName(const QString &id) const
{
    for (const auto &o : origins) if (o.first == id) return o.second;
    return id.toUpper();
}

QVariantMap RecompEntry::toMap() const
{
    return {{"id", id}, {"name", name}, {"game", game}, {"origin", origin}, {"repo", repo}, {"repoUrl", recompRepoUrl(repo)}, {"version", version},
            {"released", released}, {"size", size}, {"blurb", blurb}, {"description", description}, {"needs", needs}, {"credits", credits},
            {"author", author}, {"license", license}, {"genre", genre}, {"cover", cover}, {"hero", hero}, {"icon", icon},
            {"systems", systems}, {"tags", tags}, {"features", features}, {"downloads", downloads}, {"stars", stars}, {"players", players},
            {"aboutDeveloper", aboutDeveloper}, {"aboutPublisher", aboutPublisher}, {"aboutSummary", aboutSummary}, {"aboutReleased", aboutReleased},
            {"aboutSeries", aboutSeries}, {"aboutGenres", aboutGenres}, {"aboutRating", aboutRating},
            {"installable", assets.contains(thisComputersSystem())}};
}

QJsonObject RecompEntry::toJson() const
{
    auto mapObj = [](const QMap<QString, QString> &m) { QJsonObject o; for (auto it = m.begin(); it != m.end(); ++it) o.insert(it.key(), it.value()); return o; };
    auto filesObj = [&] {
        QJsonObject o;
        for (auto it = fileName.begin(); it != fileName.end(); ++it) o.insert(it.key(), QJsonObject{{"name", it.value()}, {"sha256", fileSha.value(it.key())}});
        return o;
    };
    auto arr = [](const QStringList &l) { return QJsonArray::fromStringList(l); };
    return {{"id", id}, {"name", name}, {"game", game}, {"origin", origin}, {"repo", repo}, {"version", version}, {"released", released}, {"size", size},
            {"blurb", blurb}, {"description", description}, {"needs", needs}, {"credits", credits}, {"author", author}, {"license", license},
            {"genre", genre}, {"cover", cover}, {"hero", hero}, {"icon", icon}, {"systems", arr(systems)}, {"tags", arr(tags)}, {"features", arr(features)},
            {"downloads", double(downloads)}, {"stars", double(stars)}, {"players", double(players)},
            {"about", QJsonObject{{"developer", aboutDeveloper}, {"publisher", aboutPublisher}, {"summary", aboutSummary}, {"released", aboutReleased},
                                  {"series", aboutSeries}, {"genres", arr(aboutGenres)}, {"rating", aboutRating}}},
            {"assets", mapObj(assets)}, {"files", filesObj()}};
}

RecompEntry RecompEntry::fromJson(const QJsonObject &o) { return entryFrom(o); }   // the disk copy has the site's own shape, so it is read the same way

RecompList parseRecompCatalog(const QByteArray &json)
{
    RecompList out;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return out;
    const QJsonObject root = doc.object();
    const QJsonValue apps = root.value(QStringLiteral("apps"));
    if (!apps.isArray()) return out;
    out.updated = line(root.value(QStringLiteral("updated")), 40);
    for (const QJsonValue &v : root.value(QStringLiteral("origins")).toArray()) {
        const QJsonObject o = v.toObject();
        const QString id = line(o.value(QStringLiteral("id")), 24).toLower(), name = line(o.value(QStringLiteral("name")), 60);
        if (!id.isEmpty() && !name.isEmpty() && out.origins.size() < 80) out.origins.append({id, name});
    }
    QSet<QString> seen;
    for (const QJsonValue &v : apps.toArray()) {
        if (out.entries.size() >= kRecompMaxEntries) break;
        const RecompEntry e = entryFrom(v.toObject());
        if (!e.valid() || e.repo.isEmpty() || seen.contains(e.id)) continue;   // a recomp with no developer project to point at is not listed
        seen.insert(e.id);
        out.entries.append(e);
    }
    out.ok = true;
    return out;
}

RecompList recompListFromDisk(const QByteArray &json) { return parseRecompCatalog(json); }

QByteArray recompListToDisk(const RecompList &list)
{
    QJsonArray apps, origins;
    for (const RecompEntry &e : list.entries) apps.append(e.toJson());
    for (const auto &o : list.origins) origins.append(QJsonObject{{"id", o.first}, {"name", o.second}});
    return QJsonDocument(QJsonObject{{"updated", list.updated}, {"origins", origins}, {"apps", apps}}).toJson(QJsonDocument::Compact);
}

QList<int> searchRecomps(const RecompList &list, const RecompQuery &q)
{
    QStringList words;
    for (const QString &w : lower(q.text).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts)) words << w;
    QList<int> out;
    for (int i = 0; i < list.entries.size(); ++i) {
        const RecompEntry &e = list.entries.at(i);
        if (!q.origin.isEmpty() && e.origin != q.origin) continue;
        if (!q.system.isEmpty() && !e.runsOn(q.system)) continue;
        if (!words.isEmpty()) {
            const QString hay = lower(e.name + QLatin1Char(' ') + e.game + QLatin1Char(' ') + e.author + QLatin1Char(' ') + e.tags.join(QLatin1Char(' ')) + QLatin1Char(' ')
                                      + e.genre + QLatin1Char(' ') + list.originName(e.origin));
            bool all = true;
            for (const QString &w : words) if (!hay.contains(w)) { all = false; break; }
            if (!all) continue;
        }
        out.append(i);
    }
    const auto &en = list.entries;
    if (q.sort == QLatin1String("name"))
        std::stable_sort(out.begin(), out.end(), [&](int a, int b) { return en[a].name.compare(en[b].name, Qt::CaseInsensitive) < 0; });
    else if (q.sort == QLatin1String("new"))
        std::stable_sort(out.begin(), out.end(), [&](int a, int b) { return en[a].released != en[b].released ? en[a].released > en[b].released : en[a].name.compare(en[b].name, Qt::CaseInsensitive) < 0; });
    else
        std::stable_sort(out.begin(), out.end(), [&](int a, int b) { return en[a].downloads != en[b].downloads ? en[a].downloads > en[b].downloads : en[a].stars > en[b].stars; });
    return out;
}

} // namespace hop
