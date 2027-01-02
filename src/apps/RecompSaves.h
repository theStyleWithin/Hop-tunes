// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace hop {

// Where an installed recomp keeps its saves, how Hop-tunes starts it, and local copies of the saves. No network and no screen: all of it is files on this
// computer. Nothing is guessed: a save place is only known when the recomp's own release says so (its `recomplauncher.json`, the file the RecompLauncher
// project asks developers to put next to the program); otherwise the page says it does not know.
//
// Every recomp gets a data folder of its own that outlives updates and uninstall (<root>/.userdata/<id>/data), handed to the program as
// RECOMPLAUNCHER_DATA (and as {data} in the arguments its release names). Copies of the saves are zips in <root>/.userdata/<id>/backups (the newest ten).
namespace RecompSaves {

constexpr int kKeepBackups = 10;

QString userRoot(const QString &root, const QString &id);        // <root>/.userdata/<id>
QString dataDir(const QString &root, const QString &id);         // .../data
QString backupDir(const QString &root, const QString &id);       // .../backups

struct Manifest {
    bool found = false;
    QString program;                // relative to the recomp's folder, safe, existing ("" = the release names none we can use)
    QStringList args;               // {data} and {install} already filled in
    QStringList saves;              // templates as written: "{data}/saves", "{install}/save/*.sav"
};
// Reads <versionDir>/recomplauncher.json (at most 256 KB). `data` fills {data} in the arguments. A start section with any other placeholder, a path that
// leaves the folder, or a program that does not exist is ignored (the install's own program is used then); unusable save templates are dropped.
Manifest readManifest(const QString &versionDir, const QString &data);

// "{data}/saves" -> an absolute path inside the data folder; "{install}/..." -> inside the recomp's folder. "" for anything else (another start, a ".."
// part, another placeholder, an absolute path). The last part may hold * and ? ("{install}/save/*.sav").
QString expandPlace(const QString &tmpl, const QString &versionDir, const QString &dataFolder);

struct Place {
    QString tmpl;                   // as written
    QString path;                   // absolute (the folder, the file, or the folder of a pattern)
    QString pattern;                // the file pattern when the last part had one
    QString prefix, base;           // "data" with the data folder, or "install" with the recomp's folder: copies keep names relative to these
    bool exists = false;
    int files = 0;
    qint64 bytes = 0;
};
// The places a recomp says its saves are in (with what is there now). Empty when its release names none.
QList<Place> placesFor(const Manifest &m, const QString &versionDir, const QString &dataFolder);

// A copy of the saves as <root>/.userdata/<id>/backups/<time>.zip ("data/..." and "install/..." paths, so it goes back where it came from). Only save
// files: no game files, programs, archives, logs or caches; nothing bigger than 64 MB each or 256 MB together. Returns "" when done (and `*name` is the
// file), else why not. Keeps the newest ten.
QString backUp(const QString &root, const QString &id, const QList<Place> &places, QString *name = nullptr);
// [{name, when ("2026-12-22 21:04"), size, sizeText}] newest first
QList<QVariantMap> listBackups(const QString &root, const QString &id);
// Puts a copy back (after making a copy of what is there now, so a restore can be undone). "" when done, else why not.
QString restore(const QString &root, const QString &id, const QString &name, const QString &versionDir, const QString &dataFolder, const QList<Place> &places);
// What RecompLauncher itself kept for a game: its data folder, "<the game's folder>/recompdata" (RecompLauncher's {data}; the same folder it hands the
// game as RECOMPLAUNCHER_DATA). `source` is that folder. `found` is false when it is not a real folder; files/bytes count what would be copied (only save
// files, never caches, logs, screenshots or mods; the same limits as a copy).
struct Foreign { bool found = false; int files = 0; qint64 bytes = 0; };
Foreign inspectForeignData(const QString &source);
// Copies those save files into `target` (Hop-tunes' own data folder for the game), keeping their names. Nothing is overwritten that is newer there, and
// nothing outside `target` is ever written. A copy of what is there now is made first (so it can be undone). "" when done (`*copied` files copied,
// `*kept` left alone because the file here was as new or newer), else why not.
QString importForeignData(const QString &root, const QString &id, const QString &source, const QString &target, int *copied = nullptr, int *kept = nullptr);
// Removes the data folder and the copies of a recomp that is no longer installed (what "delete saves too" does).
bool removeUserData(const QString &root, const QString &id);

} // namespace RecompSaves
} // namespace hop
