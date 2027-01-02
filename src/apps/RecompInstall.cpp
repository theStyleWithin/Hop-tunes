// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/RecompInstall.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

#include <zlib.h>

namespace hop {
namespace RecompInstall {

namespace {
quint16 u16(const QByteArray &b, qint64 o) { return quint16(uchar(b[o])) | quint16(uchar(b[o + 1])) << 8; }
quint32 u32(const QByteArray &b, qint64 o) { return quint32(u16(b, o)) | quint32(u16(b, o + 2)) << 16; }

QString oneLine(const QJsonValue &v, int limit) { return v.toString().simplified().left(limit); }

bool repoMatches(const QString &repo, const QString &urlPath)
{
    // "/owner/name/releases/download/<tag>/<file>" for the repo asked about (GitHub treats the names without regard to case)
    const QString want = QLatin1Char('/') + repo + QStringLiteral("/releases/download/");
    return urlPath.startsWith(want, Qt::CaseInsensitive);
}

Release releaseFrom(const QJsonObject &o, const QString &repo)
{
    Release r;
    r.tag = oneLine(o.value(QStringLiteral("tag_name")), 80);
    if (r.tag.isEmpty() || !safeSegment(r.tag)) return r;
    r.name = oneLine(o.value(QStringLiteral("name")), 160);
    r.published = oneLine(o.value(QStringLiteral("published_at")), 40).left(10);
    r.prerelease = o.value(QStringLiteral("prerelease")).toBool();
    for (const QJsonValue &v : o.value(QStringLiteral("assets")).toArray()) {
        const QJsonObject a = v.toObject();
        Asset as;
        as.name = oneLine(a.value(QStringLiteral("name")), 200);
        as.url = a.value(QStringLiteral("browser_download_url")).toString();
        as.size = qint64(a.value(QStringLiteral("size")).toDouble());
        const QUrl u(as.url, QUrl::StrictMode);
        if (as.name.isEmpty() || as.name.contains(QLatin1Char('/')) || as.name.contains(QLatin1Char('\\')) || !u.isValid() || u.scheme() != QLatin1String("https")
            || u.host().toLower() != QLatin1String("github.com") || !u.userInfo().isEmpty() || (u.port() != -1 && u.port() != 443) || !repoMatches(repo, u.path()))
            continue;
        const QString digest = a.value(QStringLiteral("digest")).toString();
        static const QRegularExpression hex(QStringLiteral("^sha256:([0-9a-fA-F]{64})$"));
        const auto m = hex.match(digest);
        if (m.hasMatch()) as.sha256 = m.captured(1).toLower();
        r.assets.append(as);
        if (r.assets.size() >= 200) break;
    }
    r.ok = true;
    return r;
}
}

bool safeSegment(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._+-]{0,79}$"));
    return re.match(s).hasMatch() && !s.contains(QStringLiteral(".."));
}

Release parseRelease(const QByteArray &json, const QString &repo)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject()) return {};
    return releaseFrom(doc.object(), repo);
}

Release newestFromList(const QByteArray &json, const QString &repo)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isArray()) return {};
    Release firstAny;      // the list is newest first: a plain release is preferred, a pre-release is taken when there is nothing else
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("draft")).toBool()) continue;
        const Release r = releaseFrom(o, repo);
        if (!r.ok) continue;
        if (!r.prerelease) return r;
        if (!firstAny.ok) firstAny = r;
    }
    Release best = firstAny;
    return best;
}

bool globMatches(const QString &pattern, const QString &name)
{
    if (pattern.isEmpty()) return false;
    QString re = QRegularExpression::escape(pattern);
    re.replace(QStringLiteral("\\*"), QStringLiteral(".*"));
    re.replace(QStringLiteral("\\?"), QStringLiteral("."));
    return QRegularExpression(QLatin1Char('^') + re + QLatin1Char('$'), QRegularExpression::CaseInsensitiveOption).match(name).hasMatch();
}

Asset pickAsset(const Release &r, const QString &pattern, const QString &exactName)
{
    if (!exactName.isEmpty()) for (const Asset &a : r.assets) if (a.name == exactName) return a;
    for (const Asset &a : r.assets) if (globMatches(pattern, a.name)) return a;
    return {};
}

bool sameRelease(const QString &a, const QString &b)
{
    auto norm = [](QString s) { s = s.trimmed().toLower(); if (s.startsWith(QLatin1Char('v')) && s.size() > 1 && s.at(1).isDigit()) s.remove(0, 1); return s; };
    return !a.isEmpty() && norm(a) == norm(b);
}

QString guessSystem(const QString &fileName)
{
    const QString n = fileName.toLower();
    if (n.endsWith(QStringLiteral(".appimage")) || n.contains(QStringLiteral("linux"))) return QStringLiteral("linux");
    if (n.contains(QStringLiteral("android")) || n.endsWith(QStringLiteral(".apk"))) return QStringLiteral("android");
    if (n.contains(QStringLiteral("mac")) || n.contains(QStringLiteral("osx")) || n.contains(QStringLiteral("darwin"))) return QStringLiteral("macos");
    if (n.contains(QStringLiteral("win"))) return QStringLiteral("windows");
    return {};
}

QString sha256Hex(const QByteArray &data) { return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()); }

QString checkDownload(const QByteArray &data, const QString &fromList, const QString &fromGithub, bool *verified)
{
    if (verified) *verified = false;
    if (data.isEmpty()) return QStringLiteral("the download came back empty");
    const QString got = sha256Hex(data);
    bool compared = false;
    for (const QString &want : {fromList.toLower(), fromGithub.toLower()}) {
        if (want.size() != 64) continue;
        compared = true;
        if (want != got) return QStringLiteral("the download does not match its checksum, so it was thrown away (it may be damaged or changed)");
    }
    if (verified) *verified = compared;
    return {};
}

QString extractZip(const QByteArray &zip, const QString &dir, int *filesOut)
{
    if (filesOut) *filesOut = 0;
    if (zip.size() < 22 || zip.left(2) != "PK") return QStringLiteral("that is not a zip file");
    qint64 eocd = -1;
    for (qint64 i = zip.size() - 22; i >= 0 && i > zip.size() - 22 - 65536; --i)
        if (u32(zip, i) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) return QStringLiteral("the zip is damaged (no directory)");
    const int count = u16(zip, eocd + 10);
    qint64 p = u32(zip, eocd + 16);
    if (count == 0xFFFF || u32(zip, eocd + 16) == 0xFFFFFFFFu) return QStringLiteral("this zip is too big for Hop-tunes to unpack (use the developer's page)");
    if (count > kMaxFiles) return QStringLiteral("the zip holds too many files");
    if (!QDir().mkpath(dir)) return QStringLiteral("could not make the folder for it");
    const QString root = QFileInfo(dir).canonicalFilePath();
    if (root.isEmpty()) return QStringLiteral("could not make the folder for it");
    qint64 total = 0;
    int files = 0;
    for (int n = 0; n < count; ++n) {
        if (p < 0 || p + 46 > zip.size() || u32(zip, p) != 0x02014b50) return QStringLiteral("the zip is damaged (its directory is broken)");
        const quint16 madeBy = u16(zip, p + 4), flags = u16(zip, p + 8), method = u16(zip, p + 10);
        const quint32 crc = u32(zip, p + 16), csize = u32(zip, p + 20), usize = u32(zip, p + 24), external = u32(zip, p + 38);
        const int nameLen = u16(zip, p + 28), extraLen = u16(zip, p + 30), commentLen = u16(zip, p + 32);
        const qint64 local = u32(zip, p + 42);
        QString name = QString::fromUtf8(zip.mid(p + 46, nameLen));
        p += 46 + nameLen + extraLen + commentLen;
        if (flags & 1) return QStringLiteral("this zip is locked with a password");
        if (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu || local == 0xFFFFFFFFu) return QStringLiteral("this zip is too big for Hop-tunes to unpack (use the developer's page)");
        name.replace(QLatin1Char('\\'), QLatin1Char('/'));
        const bool isDir = name.endsWith(QLatin1Char('/'));
        const quint32 mode = (madeBy >> 8) == 3 ? (external >> 16) : 0;
        if ((mode & 0170000) == 0120000) continue;                         // a link: not unpacked (it could point anywhere)
        if (name.startsWith(QLatin1Char('/')) || name.contains(QStringLiteral("..")) || name.contains(QLatin1Char(':')) || name.contains(QChar(0)))
            return QStringLiteral("the zip holds a name that would leave its folder, so nothing was unpacked");
        if (name.startsWith(QStringLiteral("__MACOSX/"))) continue;
        const QString target = root + QLatin1Char('/') + name;
        if (isDir) { QDir().mkpath(target); continue; }
        if (qint64(usize) > kMaxUnpacked || (total += usize) > kMaxUnpacked) return QStringLiteral("the zip unpacks to more than Hop-tunes will write");
        if (++files > kMaxFiles) return QStringLiteral("the zip holds too many files");
        if (local < 0 || local + 30 > zip.size() || u32(zip, local) != 0x04034b50) return QStringLiteral("the zip is damaged (a file header is missing)");
        const qint64 dataAt = local + 30 + u16(zip, local + 26) + u16(zip, local + 28);
        if (dataAt + csize > zip.size()) return QStringLiteral("the zip is cut short");
        if (method != 0 && method != 8) return QStringLiteral("the zip uses a packing Hop-tunes does not know");
        const QFileInfo fi(target);
        if (!QDir().mkpath(fi.absolutePath())) return QStringLiteral("could not make a folder for it");
        const QString parent = QFileInfo(fi.absolutePath()).canonicalFilePath();
        if (parent != root && !parent.startsWith(root + QLatin1Char('/'))) return QStringLiteral("the zip holds a name that would leave its folder, so nothing was unpacked");
        QFile f(target);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return QStringLiteral("could not write a file (is there room on the disk?)");
        // unpacked in small pieces straight to the file, so a big file never has to fit in memory
        uLong sum = crc32(0, Z_NULL, 0);
        qint64 written = 0;
        auto put = [&](const char *d, qint64 n) {
            if (n <= 0) return true;
            if (f.write(d, n) != n) return false;
            sum = crc32(sum, reinterpret_cast<const Bytef *>(d), uInt(n));
            written += n;
            return true;
        };
        if (method == 0) {
            if (csize != usize) return QStringLiteral("the zip is damaged (a file does not unpack)");
            for (qint64 off = 0; off < qint64(csize); off += 1 << 20)
                if (!put(zip.constData() + dataAt + off, qMin<qint64>(1 << 20, qint64(csize) - off))) return QStringLiteral("could not write a file (is there room on the disk?)");
        } else if (usize > 0) {
            z_stream zs{};
            if (inflateInit2(&zs, -15) != Z_OK) return QStringLiteral("could not unpack the zip");
            zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(zip.constData() + dataAt));
            zs.avail_in = uInt(csize);
            QByteArray buf(1 << 18, Qt::Uninitialized);
            int rc = Z_OK;
            bool wrote = true;
            while (rc == Z_OK) {
                zs.next_out = reinterpret_cast<Bytef *>(buf.data());
                zs.avail_out = uInt(buf.size());
                rc = inflate(&zs, Z_NO_FLUSH);
                if (rc != Z_OK && rc != Z_STREAM_END) break;
                if (!put(buf.constData(), qint64(buf.size()) - qint64(zs.avail_out))) { wrote = false; break; }
                if (written > qint64(usize)) break;                          // (more than it said: not trusted)
            }
            inflateEnd(&zs);
            if (!wrote) return QStringLiteral("could not write a file (is there room on the disk?)");
            if (rc != Z_STREAM_END) return QStringLiteral("the zip is damaged (a file does not unpack)");
        }
        if (!f.flush()) return QStringLiteral("could not write a file (is there room on the disk?)");
        if (written != qint64(usize) || quint32(sum) != crc) return QStringLiteral("the zip is damaged (a checksum does not match)");
        QFileDevice::Permissions perm = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
        if (mode & 0100) perm |= QFileDevice::ExeOwner;
        f.setPermissions(perm);
        f.close();
    }
    if (filesOut) *filesOut = files;
    return {};
}

QString versionDir(const QString &root, const QString &id, const QString &tag)
{
    if (!safeSegment(id) || !safeSegment(tag)) return {};
    return root + QLatin1Char('/') + id + QLatin1Char('/') + tag;
}

QList<Installed> readInstalled(const QString &root)
{
    QList<Installed> out;
    QFile f(root + QStringLiteral("/installed.json"));
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.read(8 * 1024 * 1024)).array()) {
        const QJsonObject o = v.toObject();
        Installed i;
        i.id = o.value(QStringLiteral("id")).toString();
        i.tag = o.value(QStringLiteral("tag")).toString();
        i.version = oneLine(o.value(QStringLiteral("version")), 80);
        i.file = oneLine(o.value(QStringLiteral("file")), 200);
        i.sha256 = o.value(QStringLiteral("sha256")).toString().left(64);
        i.dir = o.value(QStringLiteral("dir")).toString();
        i.verified = o.value(QStringLiteral("verified")).toBool();
        i.at = qint64(o.value(QStringLiteral("at")).toDouble());
        i.isAppImage = o.value(QStringLiteral("appimage")).toBool();
        i.entry = o.value(QStringLiteral("entry")).toString();
        i.sys = o.value(QStringLiteral("sys")).toString().left(12);
        i.ext = o.value(QStringLiteral("ext")).toString();
        const bool dirOk = i.ext.isEmpty() ? i.dir == i.id + QLatin1Char('/') + i.tag
                                           : (i.dir.isEmpty() && QDir::isAbsolutePath(i.ext) && !i.ext.contains(QStringLiteral("..")) && i.ext.size() < 1000);
        if (!safeSegment(i.id) || !safeSegment(i.tag) || !dirOk || i.entry.contains(QStringLiteral(".."))) continue;
        out.append(i);
    }
    return out;
}

bool writeInstalled(const QString &root, const QList<Installed> &all)
{
    QDir().mkpath(root);
    QJsonArray arr;
    for (const Installed &i : all)
        arr.append(QJsonObject{{"id", i.id}, {"tag", i.tag}, {"version", i.version}, {"file", i.file}, {"sha256", i.sha256}, {"dir", i.dir},
                               {"verified", i.verified}, {"at", double(i.at)}, {"appimage", i.isAppImage}, {"entry", i.entry}, {"sys", i.sys}, {"ext", i.ext}});
    QSaveFile f(root + QStringLiteral("/installed.json"));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    return f.commit();
}

QString findEntry(const QString &dir)
{
    QString best;
    QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
    int bestDepth = 99;
    int seen = 0;
    while (it.hasNext()) {
        if (++seen > 40000) break;                      // (a folder with a huge number of files must not freeze the window while its program is looked for)
        const QString path = it.next();
        const QString rel = QDir(dir).relativeFilePath(path);
        const int depth = int(rel.count(QLatin1Char('/')));
        const bool appimage = rel.endsWith(QStringLiteral(".appimage"), Qt::CaseInsensitive);
        const QFileInfo fi(path);
        const bool exe = appimage || (fi.isExecutable() && !rel.endsWith(QStringLiteral(".so")) && !rel.contains(QStringLiteral(".so.")) && !rel.endsWith(QStringLiteral(".sh")));
        if (!exe) continue;
        if (depth < bestDepth || (depth == bestDepth && appimage)) { best = rel; bestDepth = depth; }
    }
    return best;
}

} // namespace RecompInstall
} // namespace hop
