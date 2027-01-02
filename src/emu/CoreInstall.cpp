// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/CoreInstall.h"

#include "emu/CoreCatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <zlib.h>

namespace hop {

namespace {
quint16 u16(const QByteArray &b, int o) { return quint16(uchar(b[o])) | quint16(uchar(b[o + 1])) << 8; }
quint32 u32(const QByteArray &b, int o) { return quint32(u16(b, o)) | quint32(u16(b, o + 2)) << 16; }
constexpr qint64 kMaxLibrary = 400LL * 1024 * 1024;
}

QString CoreInstall::folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/cores");
}

QByteArray CoreInstall::libraryFromZip(const QByteArray &zip, QString *name, QString *why)
{
    auto no = [&](const QString &m) { if (why) *why = m; return QByteArray(); };
    if (zip.size() < 22 || zip.left(2) != "PK") return no(QStringLiteral("that is not a zip file"));
    int eocd = -1;
    for (int i = int(zip.size()) - 22; i >= 0 && i > int(zip.size()) - 22 - 65536; --i)
        if (u32(zip, i) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) return no(QStringLiteral("the zip is damaged (no directory)"));
    const int count = u16(zip, eocd + 10);
    int p = int(u32(zip, eocd + 16));
    for (int n = 0; n < count && p >= 0 && p + 46 <= zip.size(); ++n) {
        if (u32(zip, p) != 0x02014b50) break;
        const quint16 method = u16(zip, p + 10);
        const quint32 crc = u32(zip, p + 16), csize = u32(zip, p + 20), usize = u32(zip, p + 24);
        const int nameLen = u16(zip, p + 28), extraLen = u16(zip, p + 30), commentLen = u16(zip, p + 32);
        const int local = int(u32(zip, p + 42));
        const QString entry = QString::fromUtf8(zip.mid(p + 46, nameLen));
        p += 46 + nameLen + extraLen + commentLen;
        if (!(entry.endsWith(QLatin1String(".so")) || entry.endsWith(QLatin1String(".dll")) || entry.endsWith(QLatin1String(".dylib")))) continue;
        if (entry.contains(QLatin1Char('/')) || entry.contains(QLatin1Char('\\')) || entry.contains(QLatin1String(".."))) return no(QStringLiteral("the zip holds a file inside a folder; Hop-tunes keeps only a plain library file"));
        if (usize == 0 || qint64(usize) > kMaxLibrary || csize == 0xFFFFFFFFu) return no(QStringLiteral("the library in the zip is empty or too big"));
        if (local < 0 || local + 30 > zip.size() || u32(zip, local) != 0x04034b50) return no(QStringLiteral("the zip is damaged (a file header is missing)"));
        const int dataAt = local + 30 + u16(zip, local + 26) + u16(zip, local + 28);
        if (dataAt < 0 || qint64(dataAt) + csize > zip.size()) return no(QStringLiteral("the zip is cut short"));
        const QByteArray packed = zip.mid(dataAt, int(csize));
        QByteArray out;
        if (method == 0) out = packed;
        else if (method == 8) {
            out.resize(int(usize));
            z_stream zs{};
            if (inflateInit2(&zs, -15) != Z_OK) return no(QStringLiteral("could not unpack the zip"));
            zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(packed.constData()));
            zs.avail_in = uInt(packed.size());
            zs.next_out = reinterpret_cast<Bytef *>(out.data());
            zs.avail_out = uInt(out.size());
            const int rc = inflate(&zs, Z_FINISH);
            const bool whole = rc == Z_STREAM_END && zs.total_out == usize;
            inflateEnd(&zs);
            if (!whole) return no(QStringLiteral("the zip is damaged (the library does not unpack)"));
        } else return no(QStringLiteral("the zip uses a packing Hop-tunes does not know"));
        if (quint32(out.size()) != usize || quint32(crc32(0, reinterpret_cast<const Bytef *>(out.constData()), uInt(out.size()))) != crc)
            return no(QStringLiteral("the zip is damaged (the checksum does not match)"));
        if (name) *name = entry;
        return out;
    }
    return no(QStringLiteral("there is no library file in that zip"));
}

QString CoreInstall::problemWithLibrary(const QString &id, const QByteArray &lib, const QString &fileName)
{
    if (!CoreCatalog::byId(id)) return QStringLiteral("that core is not on Hop-tunes' list");
    if (fileName != CoreCatalog::libraryFileName(id)) return QStringLiteral("the zip holds %1, not the %2 core that was asked for").arg(fileName, id);
#if defined(Q_OS_WIN)
    if (lib.left(2) != "MZ") return QStringLiteral("that file is not a Windows library");
#else
    if (lib.left(4) != QByteArray("\x7f" "ELF", 4)) return QStringLiteral("that file is not a Linux library");
#endif
    return {};
}

QString CoreInstall::installedPath(const QString &id, const QString &dirIn)
{
    if (!CoreCatalog::byId(id)) return {};
    const QString p = (dirIn.isEmpty() ? folder() : dirIn) + QLatin1Char('/') + CoreCatalog::libraryFileName(id);
    return QFileInfo(p).isFile() ? p : QString();
}

QString CoreInstall::install(const QString &id, const QByteArray &zip, const QString &dirIn)
{
    QString name, why;
    const QByteArray lib = libraryFromZip(zip, &name, &why);
    if (lib.isEmpty()) return why;
    const QString bad = problemWithLibrary(id, lib, name);
    if (!bad.isEmpty()) return bad;
    const QString dir = dirIn.isEmpty() ? folder() : dirIn;
    if (!QDir().mkpath(dir)) return QStringLiteral("could not make the cores folder");
    const QString final = dir + QLatin1Char('/') + name, part = final + QStringLiteral(".part");
    QFile f(part);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(lib) != lib.size()) { f.close(); QFile::remove(part); return QStringLiteral("could not write the core (is there room on the disk?)"); }
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    f.close();
    QFile::remove(final);
    if (!QFile::rename(part, final)) { QFile::remove(part); return QStringLiteral("could not keep the core"); }
    return {};
}

QStringList CoreInstall::installedIds(const QString &dirIn)
{
    QStringList out;
    for (const CoreInfo &c : CoreCatalog::all()) if (!out.contains(c.id) && !installedPath(c.id, dirIn).isEmpty()) out << c.id;
    return out;
}

bool CoreInstall::remove(const QString &id, const QString &dirIn)
{
    const QString p = installedPath(id, dirIn);
    return !p.isEmpty() && QFile::remove(p);
}

} // namespace hop
