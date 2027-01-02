// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/RecompSaves.h"
#include "apps/RecompInstall.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <zlib.h>

namespace hop {
namespace RecompSaves {

namespace {

constexpr qint64 kMaxFile = 64 * 1024 * 1024;
constexpr qint64 kMaxTotal = 256 * 1024 * 1024;
constexpr int kMaxFiles = 5000;

const QStringList &notSaveSuffixes()
{
    static const QStringList s{QStringLiteral(".iso"), QStringLiteral(".cue"), QStringLiteral(".chd"), QStringLiteral(".z64"), QStringLiteral(".n64"),
        QStringLiteral(".v64"), QStringLiteral(".sfc"), QStringLiteral(".smc"), QStringLiteral(".gba"), QStringLiteral(".nds"), QStringLiteral(".3ds"),
        QStringLiteral(".elf"), QStringLiteral(".exe"), QStringLiteral(".dll"), QStringLiteral(".so"), QStringLiteral(".pdb"), QStringLiteral(".msi"),
        QStringLiteral(".zip"), QStringLiteral(".7z"), QStringLiteral(".rar"), QStringLiteral(".appimage"), QStringLiteral(".log"), QStringLiteral(".tmp"),
        QStringLiteral(".dmp"), QStringLiteral(".mp4"), QStringLiteral(".mkv")};
    return s;
}
const QStringList &notSaveDirs()
{
    static const QStringList s{QStringLiteral("cache"), QStringLiteral("caches"), QStringLiteral("shadercache"), QStringLiteral("shader_cache"),
        QStringLiteral("shaders"), QStringLiteral("logs"), QStringLiteral("log"), QStringLiteral("crashdumps"), QStringLiteral("dumps"),
        QStringLiteral("screenshots"), QStringLiteral("mods"), QStringLiteral("temp"), QStringLiteral("tmp"), QStringLiteral("backups")};
    return s;
}

bool saveFileName(const QString &name)
{
    const QString low = name.toLower();
    for (const QString &s : notSaveSuffixes()) if (low.endsWith(s)) return false;
    return true;
}

bool plainParts(const QString &rel)
{
    if (rel.isEmpty() || rel.startsWith(QLatin1Char('/')) || rel.contains(QLatin1Char('\0')) || rel.contains(QLatin1Char('\\')) || rel.contains(QLatin1Char(':'))) return false;
    for (const QString &part : rel.split(QLatin1Char('/'))) if (part == QLatin1String("..") || part == QLatin1String(".") ) return false;
    return true;
}

struct Item { QString name; QString path; qint64 size; };

// the files of one place, by name under data/ or install/
void collect(const QString &prefix, const QString &base, const Place &pl, QList<Item> *out, qint64 *total, bool *tooBig)
{
    auto add = [&](const QFileInfo &fi, const QString &rel) {
        if (fi.isSymLink() || !fi.isFile() || !saveFileName(fi.fileName())) return;
        if (fi.size() > kMaxFile) return;
        if (out->size() >= kMaxFiles || *total + fi.size() > kMaxTotal) { *tooBig = true; return; }
        *total += fi.size();
        out->append({prefix + QLatin1Char('/') + rel, fi.absoluteFilePath(), fi.size()});
    };
    const QFileInfo top(pl.path);
    const QDir baseDir(base);
    if (!pl.pattern.isEmpty()) {
        for (const QFileInfo &fi : QDir(pl.path).entryInfoList(QStringList{pl.pattern}, QDir::Files | QDir::NoSymLinks, QDir::Name)) add(fi, baseDir.relativeFilePath(fi.absoluteFilePath()));
        return;
    }
    if (top.isSymLink()) return;
    if (top.isFile()) { add(top, baseDir.relativeFilePath(top.absoluteFilePath())); return; }
    if (!top.isDir()) return;
    QDirIterator it(pl.path, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDirIterator::Subdirectories);
    int seen = 0;
    while (it.hasNext()) {
        it.next();
        if (++seen > 100000) { *tooBig = true; return; }              // (a folder of that size is not a saves folder: stop looking)
        const QFileInfo fi = it.fileInfo();
        if (fi.isDir()) continue;
        bool skip = false;
        QStringList parts = QDir(pl.path).relativeFilePath(fi.absoluteFilePath()).split(QLatin1Char('/'));
        parts.removeLast();
        for (const QString &part : parts) if (notSaveDirs().contains(part.toLower())) skip = true;     // inside a cache, log or temp folder
        if (!skip) add(fi, baseDir.relativeFilePath(fi.absoluteFilePath()));
    }
}

QByteArray zipOf(const QList<QPair<QString, QByteArray>> &files)
{
    auto le16 = [](QByteArray &b, quint16 v) { b.append(char(v & 0xFF)); b.append(char(v >> 8)); };
    auto le32 = [&](QByteArray &b, quint32 v) { le16(b, quint16(v & 0xFFFF)); le16(b, quint16(v >> 16)); };
    QByteArray z, cd;
    for (const auto &f : files) {
        const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(f.second.constData()), uInt(f.second.size())));
        const QByteArray n = f.first.toUtf8();
        const quint32 at = quint32(z.size());
        le32(z, 0x04034b50); le16(z, 20); le16(z, 0); le16(z, 0); le16(z, 0); le16(z, 0);
        le32(z, crc); le32(z, quint32(f.second.size())); le32(z, quint32(f.second.size())); le16(z, quint16(n.size())); le16(z, 0);
        z.append(n); z.append(f.second);
        le32(cd, 0x02014b50); le16(cd, 0x031E); le16(cd, 20); le16(cd, 0); le16(cd, 0); le16(cd, 0); le16(cd, 0);
        le32(cd, crc); le32(cd, quint32(f.second.size())); le32(cd, quint32(f.second.size())); le16(cd, quint16(n.size())); le16(cd, 0); le16(cd, 0);
        le16(cd, 0); le16(cd, 0); le32(cd, 0100644u << 16); le32(cd, at);
        cd.append(n);
    }
    const quint32 cdAt = quint32(z.size());
    z.append(cd);
    le32(z, 0x06054b50); le16(z, 0); le16(z, 0); le16(z, quint16(files.size())); le16(z, quint16(files.size())); le32(z, quint32(cd.size())); le32(z, cdAt); le16(z, 0);
    return z;
}

bool insideDir(const QString &dir, const QString &path)
{
    const QString d = QDir::cleanPath(dir), p = QDir::cleanPath(path);
    return p == d || p.startsWith(d + QLatin1Char('/'));
}

} // namespace

QString userRoot(const QString &root, const QString &id) { return root + QStringLiteral("/.userdata/") + id; }
QString dataDir(const QString &root, const QString &id) { return userRoot(root, id) + QStringLiteral("/data"); }
QString backupDir(const QString &root, const QString &id) { return userRoot(root, id) + QStringLiteral("/backups"); }

QString expandPlace(const QString &tmpl, const QString &versionDir, const QString &dataFolder)
{
    QString base, rest;
    if (tmpl == QLatin1String("{data}") || tmpl.startsWith(QLatin1String("{data}/"))) { base = dataFolder; rest = tmpl.mid(6); }
    else if (tmpl == QLatin1String("{install}") || tmpl.startsWith(QLatin1String("{install}/"))) { base = versionDir; rest = tmpl.mid(9); }
    else return {};
    if (rest.startsWith(QLatin1Char('/'))) rest.remove(0, 1);
    if (rest.contains(QLatin1Char('{')) || rest.contains(QLatin1Char('}')) || rest.contains(QLatin1Char('*')) && rest.section(QLatin1Char('/'), 0, -2).contains(QLatin1Char('*'))) return {};
    if (rest.contains(QLatin1Char('?')) && rest.section(QLatin1Char('/'), 0, -2).contains(QLatin1Char('?'))) return {};
    if (!rest.isEmpty() && !plainParts(rest)) return {};
    if (rest.size() > 300 || base.isEmpty()) return {};
    const QString out = rest.isEmpty() ? QDir::cleanPath(base) : QDir::cleanPath(base + QLatin1Char('/') + rest);
    return insideDir(base, out) ? out : QString();
}

Manifest readManifest(const QString &versionDir, const QString &data)
{
    Manifest m;
    QFile f(versionDir + QStringLiteral("/recomplauncher.json"));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024) return m;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return m;
    m.found = true;
    const QJsonObject o = doc.object();
    for (const QJsonValue &v : o.value(QStringLiteral("saves")).toArray()) {
        const QString t = v.toString().trimmed();
        if (m.saves.size() < 20 && !expandPlace(t, QStringLiteral("/x"), QStringLiteral("/y")).isEmpty() && !m.saves.contains(t)) m.saves << t;
    }
    const QJsonObject start = o.value(QStringLiteral("start")).toObject();
    QString prog;
    const QJsonValue pv = start.value(QStringLiteral("program"));
    if (pv.isArray() && !pv.toArray().isEmpty()) prog = pv.toArray().first().toString();
    else prog = pv.toString();
    if (prog.isEmpty() || !plainParts(prog) || prog.size() > 200) return m;
    const QString abs = QDir(versionDir).absoluteFilePath(prog);
    if (!QFileInfo(abs).isFile() || QFileInfo(abs).isSymLink()) return m;
    QStringList args;
    for (const QJsonValue &a : start.value(QStringLiteral("args")).toArray()) {
        QString s = a.toString();
        if (s.size() > 500 || args.size() >= 20) return m;
        s.replace(QLatin1String("{data}"), data);
        s.replace(QLatin1String("{install}"), versionDir);
        if (s.contains(QLatin1Char('{')) && !s.contains(data) && !s.contains(versionDir)) return m;      // another placeholder (a game file, ...): not for Hop-tunes
        QString probe = a.toString();
        probe.remove(QLatin1String("{data}")); probe.remove(QLatin1String("{install}"));
        if (probe.contains(QLatin1Char('{')) || probe.contains(QLatin1Char('}'))) return m;
        args << s;
    }
    m.program = prog;
    m.args = args;
    return m;
}

QList<Place> placesFor(const Manifest &m, const QString &versionDir, const QString &dataFolder)
{
    QList<Place> out;
    for (const QString &t : m.saves) {
        QString p = expandPlace(t, versionDir, dataFolder);
        if (p.isEmpty()) continue;
        Place pl;
        pl.tmpl = t;
        if (t.startsWith(QLatin1String("{data}"))) { pl.prefix = QStringLiteral("data"); pl.base = dataFolder; }
        else { pl.prefix = QStringLiteral("install"); pl.base = versionDir; }
        const QString last = QFileInfo(p).fileName();
        if (last.contains(QLatin1Char('*')) || last.contains(QLatin1Char('?'))) { pl.pattern = last; p = QFileInfo(p).absolutePath(); }
        pl.path = p;
        const QFileInfo fi(p);
        pl.exists = fi.exists();
        if (pl.exists) {
            if (!pl.pattern.isEmpty()) {
                for (const QFileInfo &x : QDir(p).entryInfoList(QStringList{pl.pattern}, QDir::Files | QDir::NoSymLinks)) { ++pl.files; pl.bytes += x.size(); }
            } else if (fi.isFile()) { pl.files = 1; pl.bytes = fi.size(); }
            else {
                QDirIterator it(p, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
                while (it.hasNext() && pl.files < 100000) { it.next(); ++pl.files; pl.bytes += it.fileInfo().size(); }
            }
        }
        out.append(pl);
    }
    return out;
}

QString backUp(const QString &root, const QString &id, const QList<Place> &places, QString *nameOut)
{
    if (root.isEmpty() || !RecompInstall::safeSegment(id)) return QStringLiteral("nothing to back up");
    // the two bases the names are relative to: data/ is the data folder, install/ is the recomp's folder
    QList<Item> items;
    qint64 total = 0;
    bool tooBig = false;
    for (const Place &pl : places) {
        if (!pl.exists) continue;
        collect(pl.prefix, pl.base, pl, &items, &total, &tooBig);
    }
    if (tooBig) return QStringLiteral("the saves are bigger than 256 MB (or have over 5000 files): Hop-tunes does not copy that much");
    if (items.isEmpty()) return QStringLiteral("there are no save files to copy yet");
    QList<QPair<QString, QByteArray>> files;
    for (const Item &it : items) {
        QFile f(it.path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        files.append({it.name, f.readAll()});
    }
    if (files.isEmpty()) return QStringLiteral("could not read the save files");
    if (!QDir().mkpath(backupDir(root, id))) return QStringLiteral("could not make the folder for the copies");
    QString name = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    QString file = backupDir(root, id) + QLatin1Char('/') + name + QStringLiteral(".zip");
    for (int n = 2; QFileInfo::exists(file); ++n) file = backupDir(root, id) + QLatin1Char('/') + name + QLatin1Char('-') + QString::number(n) + QStringLiteral(".zip");
    QFile out(file + QStringLiteral(".part"));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(zipOf(files)) < 0) { out.remove(); return QStringLiteral("could not write the copy (is there room on the disk?)"); }
    out.close();
    if (!QFile::rename(file + QStringLiteral(".part"), file)) { QFile::remove(file + QStringLiteral(".part")); return QStringLiteral("could not write the copy"); }
    if (nameOut) *nameOut = QFileInfo(file).fileName();
    // only the newest ten stay
    QStringList all = QDir(backupDir(root, id)).entryList(QStringList{QStringLiteral("*.zip")}, QDir::Files, QDir::Name);
    while (all.size() > kKeepBackups) QFile::remove(backupDir(root, id) + QLatin1Char('/') + all.takeFirst());
    return {};
}

QList<QVariantMap> listBackups(const QString &root, const QString &id)
{
    QList<QVariantMap> out;
    if (root.isEmpty() || !RecompInstall::safeSegment(id)) return out;
    QStringList all = QDir(backupDir(root, id)).entryList(QStringList{QStringLiteral("*.zip")}, QDir::Files, QDir::Name);
    static const QRegularExpression re(QStringLiteral("^(\\d{4})(\\d{2})(\\d{2})-(\\d{2})(\\d{2})(\\d{2})"));
    for (int i = all.size() - 1; i >= 0; --i) {
        const auto mt = re.match(all[i]);
        const qint64 size = QFileInfo(backupDir(root, id) + QLatin1Char('/') + all[i]).size();
        out.append({{"name", all[i]}, {"when", mt.hasMatch() ? QStringLiteral("%1-%2-%3 %4:%5").arg(mt.captured(1), mt.captured(2), mt.captured(3), mt.captured(4), mt.captured(5)) : all[i]},
                    {"size", size}, {"sizeText", size >= 1024 * 1024 ? QStringLiteral("%1 MB").arg(size / (1024 * 1024)) : QStringLiteral("%1 KB").arg(qMax<qint64>(1, size / 1024))}});
    }
    return out;
}

QString restore(const QString &root, const QString &id, const QString &name, const QString &versionDir, const QString &data, const QList<Place> &places)
{
    static const QRegularExpression okName(QStringLiteral("^[0-9-]{10,40}\\.zip$"));
    if (root.isEmpty() || !RecompInstall::safeSegment(id) || !okName.match(name).hasMatch()) return QStringLiteral("that is not one of the copies");
    QFile f(backupDir(root, id) + QLatin1Char('/') + name);
    if (!f.open(QIODevice::ReadOnly) || f.size() > kMaxTotal + 16 * 1024 * 1024) return QStringLiteral("could not read that copy");
    const QByteArray zip = f.readAll();
    const QString tmp = userRoot(root, id) + QStringLiteral("/restore.tmp");
    QDir(tmp).removeRecursively();
    const QString why = RecompInstall::extractZip(zip, tmp);
    if (!why.isEmpty()) { QDir(tmp).removeRecursively(); return QStringLiteral("that copy is damaged: %1").arg(why); }
    // what is there now is kept first, so a restore can be undone
    QString ignored;
    if (!places.isEmpty()) backUp(root, id, places, &ignored);
    int put = 0;
    QDirIterator it(tmp, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    QString error;
    while (it.hasNext() && error.isEmpty()) {
        it.next();
        const QString rel = QDir(tmp).relativeFilePath(it.filePath());
        const QString top = rel.section(QLatin1Char('/'), 0, 0), rest = rel.section(QLatin1Char('/'), 1);
        if (!plainParts(rest)) { error = QStringLiteral("that copy holds a path Hop-tunes will not use"); break; }
        const QString base = top == QLatin1String("data") ? data : (top == QLatin1String("install") ? versionDir : QString());
        if (base.isEmpty() || versionDir.isEmpty()) { error = QStringLiteral("that copy has files for a place this recomp does not have now"); break; }
        const QString dest = QDir::cleanPath(base + QLatin1Char('/') + rest);
        if (!insideDir(base, dest)) { error = QStringLiteral("that copy holds a path Hop-tunes will not use"); break; }
        if (!QDir().mkpath(QFileInfo(dest).absolutePath())) { error = QStringLiteral("could not make the folder for %1").arg(rest); break; }
        QFile::remove(dest);
        if (!QFile::copy(it.filePath(), dest)) { error = QStringLiteral("could not put %1 back").arg(rest); break; }
        ++put;
    }
    QDir(tmp).removeRecursively();
    if (!error.isEmpty()) return error;
    return put > 0 ? QString() : QStringLiteral("that copy holds no files");
}

bool removeUserData(const QString &root, const QString &id)
{
    if (root.isEmpty() || !RecompInstall::safeSegment(id)) return false;
    return QDir(userRoot(root, id)).removeRecursively();
}

Foreign inspectForeignData(const QString &source)
{
    Foreign f;
    const QFileInfo fi(source);
    if (source.isEmpty() || !fi.isDir() || fi.isSymLink()) return f;
    f.found = true;
    Place pl;
    pl.path = fi.absoluteFilePath();
    QList<Item> items;
    qint64 total = 0;
    bool tooBig = false;
    collect(QStringLiteral("data"), pl.path, pl, &items, &total, &tooBig);
    f.files = int(items.size());
    f.bytes = total;
    return f;
}

QString importForeignData(const QString &root, const QString &id, const QString &source, const QString &target, int *copied, int *kept)
{
    if (copied) *copied = 0;
    if (kept) *kept = 0;
    if (root.isEmpty() || !RecompInstall::safeSegment(id) || target.isEmpty()) return QStringLiteral("nothing to copy into");
    const QFileInfo sfi(source);
    if (source.isEmpty() || !sfi.isDir() || sfi.isSymLink()) return QStringLiteral("RecompLauncher has no saves folder for this recomp");
    if (insideDir(source, target) || insideDir(target, source)) return QStringLiteral("those are the same folder: nothing to copy");
    Place pl;
    pl.path = sfi.absoluteFilePath();
    QList<Item> items;
    qint64 total = 0;
    bool tooBig = false;
    collect(QStringLiteral("data"), pl.path, pl, &items, &total, &tooBig);
    if (items.isEmpty()) return QStringLiteral("RecompLauncher has no save files for this recomp");
    if (tooBig) return QStringLiteral("there is too much there to copy safely (more than 256 MB or 5000 files): copy the folder yourself");
    // a copy of what is here now first, so the import can be undone with "restore a copy"
    {
        Place mine;
        mine.tmpl = QStringLiteral("{data}");
        mine.path = target;
        mine.prefix = QStringLiteral("data");
        mine.base = target;
        mine.exists = QFileInfo(target).isDir();
        if (mine.exists) {
            QDirIterator it(target, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext() && mine.files < 100000) { it.next(); ++mine.files; mine.bytes += it.fileInfo().size(); }
            if (mine.files > 0) {
                const QString why = backUp(root, id, {mine});
                if (!why.isEmpty()) return QStringLiteral("could not make a copy of the saves here first (%1), so nothing was imported").arg(why);
            }
        }
    }
    if (!QDir().mkpath(target)) return QStringLiteral("could not make the folder for them");
    const QString canonTarget = QFileInfo(target).canonicalFilePath();
    int done = 0, left = 0;
    const QDir baseDir(pl.path);
    for (const Item &it : items) {
        const QString rel = baseDir.relativeFilePath(it.path);
        if (!plainParts(rel)) continue;
        const QString dest = canonTarget + QLatin1Char('/') + rel;
        const QFileInfo dfi(dest);
        if (!QDir().mkpath(dfi.absolutePath())) return QStringLiteral("could not make a folder for them");
        if (!insideDir(canonTarget, QFileInfo(dfi.absolutePath()).canonicalFilePath())) return QStringLiteral("a name would leave the folder, so the rest was not copied");
        if (dfi.isSymLink()) { ++left; continue; }
        if (dfi.exists() && dfi.lastModified() >= QFileInfo(it.path).lastModified()) { ++left; continue; }          // what is here is as new or newer: kept
        QSaveFile out(dest);
        QFile in(it.path);
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) return QStringLiteral("could not copy a file (is there room on the disk?)");
        while (!in.atEnd()) if (out.write(in.read(1 << 20)) < 0) return QStringLiteral("could not copy a file (is there room on the disk?)");
        if (!out.commit()) return QStringLiteral("could not copy a file (is there room on the disk?)");
        QFile::setPermissions(dest, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        ++done;
    }
    if (copied) *copied = done;
    if (kept) *kept = left;
    return {};
}

} // namespace RecompSaves
} // namespace hop
