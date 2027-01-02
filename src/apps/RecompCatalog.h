// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace hop {

// The recomp list: native PC versions of console games that their developers made from the original game (you bring your own copy of the
// game). The list is the one published by the RecompLauncher project (recomplauncher.com, GPL-3.0); every entry points at the developer's own
// GitHub project ("owner/name"). Hop-tunes only reads it, shows it, and lets the person put recomps on their own list: nothing is installed.
//
// This file is the offline part: what an entry is, how the site's list is read (tolerant of anything odd, and strict about what is kept:
// addresses, ids and lengths), and how a list is searched. No network and no screen here, so the tests can drive all of it.
struct RecompEntry {
    QString id;            // "zelda64recomp": letters, digits, dot, dash, underscore
    QString name;          // the recomp's name ("Zelda 64: Recompiled")
    QString game;          // the original game ("The Legend of Zelda: Majora's Mask")
    QString origin;        // the console it came from: "n64", "ps2", "x360" ...
    QString repo;          // the developer's GitHub project: "owner/name"
    QString version;
    QString released;      // "2025-08-27"
    QString size;          // "28 MB", as the site says it
    QString blurb;         // one sentence
    QString description;   // longer text (often empty)
    QString needs;         // what the person must bring ("Your own copy of ...")
    QString credits;
    QString author;
    QString license;
    QString genre;
    QString cover;         // picture addresses: https on the site's own media host only (anything else is dropped)
    QString hero;
    QString icon;
    QStringList systems;   // "windows" "linux" "macos"
    QStringList tags;      // "Widescreen" "60 FPS" ...
    QStringList features;
    qint64  downloads = 0;
    qint64  stars = 0;
    qint64  players = 0;
    // which file of the developer's release is for which system ("windows" -> "Zelda64Recompiled-*-Windows.zip"), and what the list knows of the file
    // of the version it lists (its exact name and SHA-256): used to install and to check what was downloaded
    QMap<QString, QString> assets, fileName, fileSha;
    // about the original game (from the site's game database; any of it can be empty)
    QString aboutDeveloper, aboutPublisher, aboutSummary, aboutReleased, aboutSeries;
    QStringList aboutGenres;
    int     aboutRating = 0;       // 0-100, 0 = none

    bool valid() const { return !id.isEmpty() && !name.isEmpty(); }
    bool runsOn(const QString &system) const { return systems.isEmpty() || systems.contains(system); }   // an entry that names no system is not hidden
    QVariantMap toMap() const;                       // for the screen
    QJsonObject toJson() const;                      // for the profile and the copy on disk
    static RecompEntry fromJson(const QJsonObject &o);   // the same checks as a site entry: nothing stored is trusted
};

struct RecompList {
    bool ok = false;                  // the answer was a usable list
    QString updated;                  // when the site says it was made ("2026-12-22T06:22:27+00:00")
    QList<RecompEntry> entries;
    QList<std::pair<QString, QString>> origins;   // [{id, name}] in the site's order: "n64" -> "Nintendo 64"
    QString originName(const QString &id) const;
};

constexpr int kRecompMaxEntries = 8000;

bool validRecompId(const QString &id);
bool validRecompRepo(const QString &repo);                  // "owner/name": letters, digits, dot, dash, underscore
bool safeRecompMediaUrl(const QString &url);                // https, the site's media host (recompstore.com), no user name, standard port
QString recompRepoUrl(const QString &repo);                 // https://github.com/owner/name ("" for a bad repo)
QString thisComputersSystem();                              // "windows" | "linux" | "macos"

// The site's list (JSON, ~18 MB) -> entries. Entries without a usable id or name, or with a bad repo, are left out.
RecompList parseRecompCatalog(const QByteArray &json);
// The copy kept on disk (what toJson writes) -> the list again.
RecompList recompListFromDisk(const QByteArray &json);
QByteArray recompListToDisk(const RecompList &list);

struct RecompQuery {
    QString text;                    // words; every word must be in the name, the game, the author, a tag or the console
    QString origin;                  // "" = every console
    QString system;                  // "" = every system, else only recomps with a build for it ("linux")
    QString sort = QStringLiteral("popular");   // "popular" | "new" | "name"
};
// Indexes into `list.entries`, best first.
QList<int> searchRecomps(const RecompList &list, const RecompQuery &q);

} // namespace hop
