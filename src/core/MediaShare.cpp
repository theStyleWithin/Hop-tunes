// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "core/MediaShare.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <filesystem>
#include <system_error>

namespace hop {

namespace {
namespace fs = std::filesystem;

fs::path toPath(const QString &s) { return fs::path(s.toStdU16String()); }

bool sameFile(const QString &a, const QString &b)
{
    std::error_code ec;
    const bool eq = fs::equivalent(toPath(a), toPath(b), ec);
    return !ec && eq;
}

// The name a file gets inside `dir`: its own, or "name (2).ext" when something else already has it.
QString freeName(const QString &dir, const QString &src, bool *alreadyThere)
{
    *alreadyThere = false;
    const QFileInfo fi(src);
    const QString base = fi.completeBaseName(), ext = fi.suffix();
    for (int n = 1; n < 200; ++n) {
        const QString name = n == 1 ? fi.fileName() : base + QStringLiteral(" (") + QString::number(n) + QLatin1Char(')') + (ext.isEmpty() ? QString() : QLatin1Char('.') + ext);
        const QString full = dir + QLatin1Char('/') + name;
        if (!QFileInfo::exists(full) && !QFileInfo(full).isSymLink()) return full;
        if (sameFile(src, full)) { *alreadyThere = true; return full; }
    }
    return {};
}

bool realCopy(const QString &src, const QString &dst)
{
    if (!QFile::copy(src, dst)) return false;
    if (QFileInfo(dst).size() != QFileInfo(src).size()) { QFile::remove(dst); return false; }
    return true;
}
}

MediaShare::Result MediaShare::place(const QStringList &sources, const QStringList &destDirs, bool copy, bool allowRealCopy)
{
    Result r;
    auto fail = [&](const QString &why) { ++r.failed; if (r.message.isEmpty()) r.message = why; };
    for (int i = 0; i < sources.size(); ++i) {
        const QString src = QFileInfo(sources.at(i)).canonicalFilePath();
        const QString dir = i < destDirs.size() ? destDirs.at(i) : destDirs.value(0);
        if (src.isEmpty() || !QFileInfo(src).isFile()) { fail(QStringLiteral("a file is not there any more: %1").arg(QFileInfo(sources.at(i)).fileName())); continue; }
        if (dir.isEmpty() || !QDir().mkpath(dir)) { fail(QStringLiteral("could not make the folder for it in the other profile")); continue; }
        bool there = false;
        const QString dst = freeName(dir, src, &there);
        if (dst.isEmpty()) { fail(QStringLiteral("too many files with the name %1 already").arg(QFileInfo(src).fileName())); continue; }
        if (there) { ++r.already; r.placed.append({src, dst}); continue; }     // (a second try, or it was sent before)
        std::error_code ec;
        if (copy) fs::create_hard_link(toPath(src), toPath(dst), ec);
        else fs::rename(toPath(src), toPath(dst), ec);
        if (!ec) { ++r.done; r.placed.append({src, dst}); continue; }
        // a different drive, or a file system that cannot link: only a real copy is left, and only if the person agrees
        if (!allowRealCopy) { ++r.pendingReal; continue; }
        if (!realCopy(src, dst)) { fail(QStringLiteral("could not copy %1 (is there room on the disk?)").arg(QFileInfo(src).fileName())); continue; }
        if (!copy && !QFile::remove(src)) { fail(QStringLiteral("copied %1 but could not remove the original").arg(QFileInfo(src).fileName())); }
        ++r.done; r.placed.append({src, dst});
    }
    return r;
}

QStringList MediaShare::sidecarsOfVideo(const QString &videoPath)
{
    QStringList out;
    const QFileInfo fi(videoPath);
    const QStringList exts{QStringLiteral("srt"), QStringLiteral("vtt"), QStringLiteral("ass"), QStringLiteral("ssa"), QStringLiteral("sub"), QStringLiteral("idx")};
    const QString base = fi.completeBaseName();
    for (const QFileInfo &e : fi.dir().entryInfoList(QDir::Files)) {
        if (e.filePath() == fi.filePath() || !exts.contains(e.suffix().toLower())) continue;
        if (e.fileName().startsWith(base + QLatin1Char('.'))) out << e.filePath();      // "film.srt", "film.en.srt"
    }
    return out;
}

} // namespace hop
