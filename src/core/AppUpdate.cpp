// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "core/AppUpdate.h"

#include "core/Launcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <filesystem>
#include <system_error>

namespace hop {
namespace AppUpdate {

namespace {
QList<int> numbers(const QString &v, bool *pre)
{
    QString s = v.trimmed();
    if (s.startsWith(QLatin1Char('v')) || s.startsWith(QLatin1Char('V'))) s = s.mid(1);
    const int dash = s.indexOf(QLatin1Char('-'));
    if (pre) *pre = dash >= 0;
    if (dash >= 0) s = s.left(dash);
    QList<int> out;
    for (const QString &p : s.split(QLatin1Char('.'))) out << p.toInt();
    while (out.size() < 3) out << 0;
    return out;
}
bool replaceFile(const QString &from, const QString &to, QString *error)
{
    std::error_code ec;
    std::filesystem::rename(from.toStdString(), to.toStdString(), ec);          // replaces `to` in one step, the old one stays whole until then
    if (ec) { *error = QString::fromStdString(ec.message()); return false; }
    return true;
}
bool copyAside(const QString &from, const QString &to)
{
    QFile::remove(to);
    return QFile::copy(from, to);
}
} // namespace

int compareVersions(const QString &a, const QString &b)
{
    bool pa = false, pb = false;
    const QList<int> x = numbers(a, &pa), y = numbers(b, &pb);
    for (int i = 0; i < qMax(x.size(), y.size()); ++i) {
        const int u = i < x.size() ? x[i] : 0, v = i < y.size() ? y[i] : 0;
        if (u != v) return u < v ? -1 : 1;
    }
    if (pa != pb) return pa ? -1 : 1;
    return 0;
}

bool isReleaseDownload(const QUrl &url)
{
    return url.scheme() == QLatin1String("https") && url.host() == QLatin1String("github.com") && url.userInfo().isEmpty() && (url.port() == -1 || url.port() == 443)
           && url.path().startsWith(QLatin1String("/theStyleWithin/Hop-tunes/releases/download/"));
}

bool parseRelease(const QByteArray &json, Release *out, QString *why)
{
    auto no = [&](const QString &m) { if (why) *why = m; return false; };
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString tag = o.value(QStringLiteral("tag_name")).toString();
    if (tag.isEmpty()) return no(QStringLiteral("GitHub answered, but not in a form this version understands"));
    if (o.value(QStringLiteral("draft")).toBool() || o.value(QStringLiteral("prerelease")).toBool()) return no(QStringLiteral("the newest release is not a final one"));
    if (!QRegularExpression(QStringLiteral("^v?\\d+\\.\\d+\\.\\d+$")).match(tag).hasMatch()) return no(QStringLiteral("the newest release has a version name this version does not understand"));
    Release r;
    r.tag = tag;
    r.version = tag.startsWith(QLatin1Char('v')) ? tag.mid(1) : tag;
    r.title = o.value(QStringLiteral("name")).toString();
    r.notes = o.value(QStringLiteral("body")).toString().left(20000);
    r.pageUrl = o.value(QStringLiteral("html_url")).toString();
    if (!r.pageUrl.startsWith(QLatin1String("https://github.com/theStyleWithin/Hop-tunes/"))) r.pageUrl = QString::fromLatin1(kReleasePage);
    for (const QJsonValue &v : o.value(QStringLiteral("assets")).toArray()) {
        const QJsonObject a = v.toObject();
        const QString name = a.value(QStringLiteral("name")).toString();
        const QUrl url(a.value(QStringLiteral("browser_download_url")).toString());
        if (!isReleaseDownload(url)) continue;                                  // only this repository's own downloads
        if (name == QLatin1String("SHA256SUMS")) r.sumsUrl = url;
        else if (name.startsWith(QLatin1String("Hop-tunes-")) && name.endsWith(QLatin1String("-x86_64.AppImage"))) {
            r.assetName = name; r.assetUrl = url; r.assetSize = qint64(a.value(QStringLiteral("size")).toDouble());
        }
    }
    if (out) *out = r;
    return true;
}

QString sha256For(const QString &sums, const QString &fileName)
{
    for (const QString &line : sums.split(QLatin1Char('\n'))) {
        const QString t = line.trimmed();
        if (t.size() < 66) continue;
        const QString hash = t.left(64).toLower();
        if (!QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(hash).hasMatch()) continue;
        QString name = t.mid(64).trimmed();
        if (name.startsWith(QLatin1Char('*'))) name = name.mid(1);
        if (name == fileName) return hash;
    }
    return {};
}

QString runningAppImage()
{
#if defined(Q_OS_LINUX)
    const QString p = qEnvironmentVariable("APPIMAGE");
    if (!p.isEmpty() && QFileInfo(p).isFile()) return QFileInfo(p).absoluteFilePath();
#endif
    return {};
}

QString installKind()
{
#if defined(Q_OS_ANDROID)
    return QStringLiteral("android");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows");
#else
    if (Launcher::inSandbox()) return QStringLiteral("flatpak");
    return runningAppImage().isEmpty() ? QStringLiteral("package") : QStringLiteral("appimage");
#endif
}

QString previousVersion(const QString &keepDir)
{
    QFile v(keepDir + QStringLiteral("/previous.txt"));
    if (!QFileInfo::exists(keepDir + QStringLiteral("/previous.AppImage")) || !v.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(v.readAll()).trimmed().left(40);
}

static bool writeVersion(const QString &keepDir, const QString &version)
{
    QSaveFile f(keepDir + QStringLiteral("/previous.txt"));
    return f.open(QIODevice::WriteOnly) && f.write(version.toUtf8()) >= 0 && f.commit();
}

QString install(const QString &newFile, const QString &target, const QString &keepDir, const QString &currentVersion)
{
    const QFileInfo t(target);
    if (!t.isFile()) return QStringLiteral("Hop-tunes cannot find the file it runs from");
    if (!QFileInfo(t.absolutePath()).isWritable()) return QStringLiteral("the folder Hop-tunes runs from cannot be changed (%1): move the AppImage somewhere you can write to, or download the new one by hand").arg(t.absolutePath());
    if (!QFileInfo(newFile).isFile()) return QStringLiteral("the downloaded file is missing");
    if (!QDir().mkpath(keepDir)) return QStringLiteral("the folder for the previous version could not be made");
    // 1) the version that runs now is kept; 2) the new one is put next to it; 3) one step swaps them. Any failure before 3 changes nothing.
    const QString keep = keepDir + QStringLiteral("/previous.AppImage");
    const QString keepTmp = keep + QStringLiteral(".new");
    if (!copyAside(target, keepTmp)) return QStringLiteral("a copy of the current version could not be kept (is there room on the disk?), so nothing was changed");
    const QString stage = target + QStringLiteral(".hoptunes-new");
    if (!copyAside(newFile, stage)) { QFile::remove(keepTmp); return QStringLiteral("the new version could not be put next to the old one (is there room on the disk?), so nothing was changed"); }
    QFile::setPermissions(stage, t.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
    QString err;
    if (!replaceFile(stage, target, &err)) { QFile::remove(stage); QFile::remove(keepTmp); return QStringLiteral("the new version could not replace the old one (%1), so nothing was changed").arg(err); }
    QFile::remove(keep);
    if (!QFile::rename(keepTmp, keep)) return QStringLiteral("the new version is in place, but the old one could not be kept for going back");
    writeVersion(keepDir, currentVersion);
    return {};
}

QString rollback(const QString &target, const QString &keepDir, const QString &currentVersion)
{
    const QString keep = keepDir + QStringLiteral("/previous.AppImage");
    if (!QFileInfo(keep).isFile()) return QStringLiteral("there is no previous version kept on this computer");
    const QFileInfo t(target);
    if (!t.isFile()) return QStringLiteral("Hop-tunes cannot find the file it runs from");
    if (!QFileInfo(t.absolutePath()).isWritable()) return QStringLiteral("the folder Hop-tunes runs from cannot be changed (%1)").arg(t.absolutePath());
    const QString wasVersion = previousVersion(keepDir);
    const QString nowTmp = keepDir + QStringLiteral("/now.AppImage.new");
    if (!copyAside(target, nowTmp)) return QStringLiteral("a copy of the current version could not be kept, so nothing was changed");
    const QString stage = target + QStringLiteral(".hoptunes-back");
    if (!copyAside(keep, stage)) { QFile::remove(nowTmp); return QStringLiteral("the previous version could not be put next to the current one, so nothing was changed"); }
    QFile::setPermissions(stage, t.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
    QString err;
    if (!replaceFile(stage, target, &err)) { QFile::remove(stage); QFile::remove(nowTmp); return QStringLiteral("the previous version could not be put back (%1), so nothing was changed").arg(err); }
    QFile::remove(keep);
    QFile::rename(nowTmp, keep);                                               // what was running is now the one to go back to
    writeVersion(keepDir, currentVersion);
    Q_UNUSED(wasVersion)
    return {};
}

} // namespace AppUpdate
} // namespace hop
