// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/RecompAdopt.h"
#include "apps/RecompCatalog.h"
#include "apps/RecompInstall.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace hop {
namespace RecompAdopt {

QStringList libraryFiles(const QString &homeIn, const QString &dataHomeIn, const QString &appDataIn)
{
    const QString home = homeIn.isEmpty() ? QDir::homePath() : homeIn;
    const QString dataHome = dataHomeIn.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) : dataHomeIn;
    const QString appData = appDataIn.isEmpty() ? qEnvironmentVariable("APPDATA") : appDataIn;
    QStringList dirs{dataHome + QStringLiteral("/com.recomplauncher.app"),
                     home + QStringLiteral("/.var/app/com.recomplauncher.RecompLauncher/data/com.recomplauncher.app"),
                     home + QStringLiteral("/Library/Application Support/com.recomplauncher.app")};
    if (!appData.isEmpty()) dirs << appData + QStringLiteral("/com.recomplauncher.app");
    QStringList out;
    for (const QString &d : dirs) {
        const QFileInfo fi(d + QStringLiteral("/library.json"));
        if (fi.isFile() && !fi.isSymLink() && !out.contains(fi.absoluteFilePath())) out << fi.absoluteFilePath();
    }
    return out;
}

QList<Found> readLibrary(const QString &file, QString *why)
{
    QList<Found> out;
    if (why) why->clear();
    auto bad = [&](const QString &m) { if (why) *why = m; return out; };
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return bad(QStringLiteral("could not open that file"));
    if (f.size() > 64 * 1024 * 1024) return bad(QStringLiteral("that file is too big to be RecompLauncher's library"));
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject() || !doc.object().value(QStringLiteral("installed")).isObject()) return bad(QStringLiteral("that is not RecompLauncher's library.json"));
    const QJsonObject installed = doc.object().value(QStringLiteral("installed")).toObject();
    for (auto it = installed.begin(); it != installed.end() && out.size() < 2000; ++it) {
        const QJsonObject o = it.value().toObject();
        Found x;
        x.id = o.value(QStringLiteral("id")).toString();
        if (x.id.isEmpty()) x.id = it.key();
        x.name = o.value(QStringLiteral("name")).toString().simplified().left(120);
        x.repo = o.value(QStringLiteral("repo")).toString().left(200);
        x.tag = o.value(QStringLiteral("tag")).toString();
        x.asset = o.value(QStringLiteral("asset")).toString().simplified().left(200);
        x.sha256 = o.value(QStringLiteral("sha256")).toString().left(64);
        x.verified = o.value(QStringLiteral("verified")).toBool();
        const QString path = o.value(QStringLiteral("path")).toString();
        if (!validRecompId(x.id) || !RecompInstall::safeSegment(x.tag) || path.isEmpty() || !QDir::isAbsolutePath(path) || path.contains(QStringLiteral(".."))) continue;
        const QFileInfo dir(path);
        if (!dir.isDir() || dir.isSymLink()) continue;
        x.folder = QDir::cleanPath(dir.absoluteFilePath());
        QString exe = o.value(QStringLiteral("exe")).toString();
        if (!exe.isEmpty() && (QDir::isAbsolutePath(exe) || exe.contains(QStringLiteral("..")) || exe.contains(QLatin1Char('\\')) || exe.contains(QLatin1Char(':')))) exe.clear();
        if (!exe.isEmpty() && !QFileInfo(QDir(x.folder).absoluteFilePath(exe)).isFile()) exe.clear();
        if (exe.isEmpty()) exe = RecompInstall::findEntry(x.folder);            // its program is not named (or is gone): the same guess an install makes
        x.exe = exe;
        out.append(x);
    }
    return out;
}

QString folderOfGame(const QString &file, const QString &id)
{
    if (!validRecompId(id)) return {};
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024 * 1024) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    const QJsonObject installed = doc.object().value(QStringLiteral("installed")).toObject();
    for (auto it = installed.begin(); it != installed.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        QString oid = o.value(QStringLiteral("id")).toString();
        if (oid.isEmpty()) oid = it.key();
        if (oid != id) continue;
        const QString path = o.value(QStringLiteral("path")).toString();
        if (path.isEmpty() || !QDir::isAbsolutePath(path) || path.contains(QStringLiteral(".."))) return {};
        const QFileInfo dir(path);
        if (!dir.isDir() || dir.isSymLink()) return {};
        return QDir::cleanPath(dir.absoluteFilePath());
    }
    return {};
}

} // namespace RecompAdopt
} // namespace hop
