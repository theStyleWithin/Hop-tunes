// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace hop {

// Putting a recomp on this computer, and noticing that its developer has made a new version. A recomp is the developer's own release on GitHub
// ("owner/name"); the list says which file of a release is for which system. This file is the offline part (no network, no screen):
// reading a GitHub release, choosing the right file, checking it against its checksum, and unpacking a zip safely into a folder of its own.
namespace RecompInstall {

struct Asset {
    QString name;
    QString url;          // https://github.com/<owner>/<name>/releases/download/<tag>/<file>: only that shape is kept
    qint64 size = 0;
    QString sha256;       // from GitHub's own "digest" for the file when it has one ("" when not)
};
struct Release {
    bool ok = false;
    QString tag;          // "v1.2.2"
    QString name;
    QString published;    // "2026-12-01"
    bool prerelease = false;
    QList<Asset> assets;
};

constexpr qint64 kMaxDownload = 700LL * 1024 * 1024;       // a bigger file is left to the developer's page
constexpr qint64 kMaxUnpacked = 3LL * 1024 * 1024 * 1024;
constexpr int kMaxFiles = 20000;

// GitHub's answer for a release (/repos/<owner>/<name>/releases/latest, or one entry of the list) -> the parts that are used, checked.
Release parseRelease(const QByteArray &json, const QString &repo);
// The newest non-draft release out of GitHub's list of releases (a project that only has pre-releases still has one to install).
Release newestFromList(const QByteArray &json, const QString &repo);
// "Zelda64Recompiled-*-Linux-X64.zip" against a file name: * and ? only, not case sensitive.
bool globMatches(const QString &pattern, const QString &name);
// The file of the release for a pattern from the list (the first match; "" asset when none).
Asset pickAsset(const Release &r, const QString &pattern, const QString &exactName = QString());
// Are two release names the same release? ("v1.2.2" and "1.2.2" are.)
bool sameRelease(const QString &a, const QString &b);
QString sha256Hex(const QByteArray &data);
// Which system a release file is for, from its name ("Game-x86_64.AppImage" -> linux, "Game-Win64.zip" -> windows, "Game-macOS.zip" -> macos, "" when unclear).
QString guessSystem(const QString &fileName);

// Check a downloaded file. expected comes from the list (per system) or from GitHub; "" = nothing to compare with. Returns "" when it is right
// (or there was nothing to compare: see *verified), else why not. *verified says whether a checksum really matched.
QString checkDownload(const QByteArray &data, const QString &expectedFromList, const QString &expectedFromGithub, bool *verified);

// Unpack a zip into dir (made if needed; it must not exist yet or be empty). Refuses a name that leaves the folder, links, too many files,
// too much data, a damaged file. Returns "" when done, else why not; *files is how many files were written. Keeps the executable bit.
QString extractZip(const QByteArray &zip, const QString &dir, int *files = nullptr);

// What is installed, kept in <root>/installed.json (this computer only: never in a profile or an export).
struct Installed {
    QString id, tag, version, file, sha256, dir;     // dir is relative to the root; file is what was downloaded
    bool verified = false;                           // a checksum matched
    qint64 at = 0;
    bool isAppImage = false;
    QString entry;                                   // the program to start later: relative to dir ("" when not known)
    QString ext;                                     // an install RecompLauncher made, used where it is: the absolute folder ("" = one Hop-tunes made under the root). Never deleted by Hop-tunes.
    QString sys;                                     // which build it is: "linux" | "windows" | "macos" ("" when not known): an update installs the same kind
};
QList<Installed> readInstalled(const QString &root);
bool writeInstalled(const QString &root, const QList<Installed> &all);
// <root>/<id>/<tag>/: a version of its own, so an update never overwrites the one that works until the new one is in place
QString versionDir(const QString &root, const QString &id, const QString &tag);
// the folder is safe to build from an id and a tag
bool safeSegment(const QString &s);
QString findEntry(const QString &dir);              // the program in an unpacked recomp (a .AppImage, or an executable file), "" if unclear

} // namespace RecompInstall
} // namespace hop
