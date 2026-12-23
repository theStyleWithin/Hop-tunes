// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

namespace hop {

// Updating Hop-tunes from its own GitHub releases: the parts that need no network, so they can be tested alone.
// What is promised (and tested): a release is only used when it is a published (not draft, not beta) release of Hop-tunes' own repository; the file
// comes from that repository's release downloads; it is checked against the release's SHA256SUMS before anything is replaced; the file being replaced
// is first copied aside so the person can go back; and only the AppImage the program is running from is ever replaced.
namespace AppUpdate {

struct Release {
    QString tag;            // "v1.17.0"
    QString version;        // "1.17.0"
    QString title;          // the release's title
    QString notes;          // its text (markdown, shown as plain text)
    QString pageUrl;        // the release page
    QString assetName;      // Hop-tunes-1.17.0-x86_64.AppImage ("" when this release has no file for this computer)
    QUrl assetUrl;
    qint64 assetSize = 0;
    QUrl sumsUrl;           // SHA256SUMS ("" when missing: nothing is installed without it)
};

constexpr const char *kRepoApi = "https://api.github.com/repos/theStyleWithin/Hop-tunes/releases/latest";
constexpr const char *kReleasePage = "https://github.com/theStyleWithin/Hop-tunes/releases";

// -1, 0, 1: "1.16.1" against "v1.17.0". A leading v is ignored; anything after a "-" (1.17.0-beta.1) counts as older than the plain number.
int compareVersions(const QString &a, const QString &b);

// The latest release from GitHub's answer. false with a plain `why` when it is not usable (not JSON, draft, beta, not this repository's downloads).
bool parseRelease(const QByteArray &json, Release *out, QString *why);

// The checksum for `fileName` in a SHA256SUMS text ("<64 hex>  name" per line, optional "*" before the name), lower case; "" when not listed
QString sha256For(const QString &sums, const QString &fileName);

// only https://github.com/theStyleWithin/Hop-tunes/releases/download/... (a redirect to GitHub's file servers is the gateway's business)
bool isReleaseDownload(const QUrl &url);

// "appimage" (running from an AppImage that can be replaced), "windows", "flatpak", "android" or "package" (installed by a package manager)
QString installKind();
// the AppImage file this program was started from ($APPIMAGE), "" when not an AppImage
QString runningAppImage();

// Replaces `target` with `newFile` after copying `target` to `keepDir` (as previous.AppImage, with previous.txt naming its version).
// "" = done, otherwise a plain sentence; on any problem `target` is left as it was.
QString install(const QString &newFile, const QString &target, const QString &keepDir, const QString &currentVersion);
// the version kept for going back ("" when none)
QString previousVersion(const QString &keepDir);
// Puts the kept copy back as `target`; what was there goes into `keepDir` instead (so the move can be undone). "" = done.
QString rollback(const QString &target, const QString &keepDir, const QString &currentVersion);

} // namespace AppUpdate
} // namespace hop
