// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "core/AppUpdate.h"
#include "net/AppNet.h"

#include <QObject>
#include <QString>

namespace hop {

// settings > about > updates. Looks at Hop-tunes' own GitHub releases only when the person presses "check for updates" (never by itself), through the
// gateway (app "updates": api.github.com and github.com, and the file servers GitHub sends release files from). When a newer final release has a
// file for this computer, the person may download it: it is checked against the release's SHA256SUMS and only then replaces the AppImage that is
// running, after the old one is kept so "go back to the previous version" works. Other kinds of install (Flatpak, a package, Windows, a phone) are
// told there is a newer version and where to get it; they are never replaced from here.
class UpdateClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)               // idle, checking, uptodate, available, downloading, installed, failed
    Q_PROPERTY(QString current READ current NOTIFY changed)
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString notes READ notes NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(qint64 downloaded READ downloaded NOTIFY changed)
    Q_PROPERTY(qint64 total READ total NOTIFY changed)
    Q_PROPERTY(QString installKind READ installKind CONSTANT)         // appimage, flatpak, package, windows, android
    Q_PROPERTY(bool canInstall READ canInstall NOTIFY changed)        // a newer version is known, with a file and a checksum, and this install can be replaced
    Q_PROPERTY(QString previous READ previous NOTIFY changed)         // the version kept for going back ("" when none)
    Q_PROPERTY(bool allowed READ allowed NOTIFY changed)              // the person has allowed update checks (settings)
public:
    UpdateClient(AppNet *net, QObject *parent = nullptr);

    static constexpr qint64 kSlice = 16 * 1024 * 1024;
    static constexpr qint64 kMaxFile = 1536LL * 1024 * 1024;           // a release file bigger than this is not downloaded

    QString state() const { return m_state; }
    QString current() const { return m_current; }
    QString latest() const { return m_release.version; }
    QString title() const { return m_release.title; }
    QString notes() const { return m_release.notes; }
    QString error() const { return m_error; }
    qint64 downloaded() const { return m_have; }
    qint64 total() const { return m_total; }
    QString installKind() const { return m_kind; }
    bool canInstall() const;
    QString previous() const { return m_keepDir.isEmpty() ? QString() : AppUpdate::previousVersion(m_keepDir); }
    bool allowed() const;

    void setCurrentVersion(const QString &v) { m_current = v; emit changed(); }
    void setDataDir(const QString &dir);                             // where the downloaded file and the previous version live (dir/updates)
    void setInstallForTest(const QString &kind, const QString &target) { m_kind = kind; m_target = target; emit changed(); }

    Q_INVOKABLE void check();
    Q_INVOKABLE void download();                                      // downloads, checks and installs; "installed" means: restart to use it
    Q_INVOKABLE void cancel();
    Q_INVOKABLE QString rollback();                                   // "" = done (restart to use it), else why not
    Q_INVOKABLE void openReleasePage();

signals:
    void changed();
    void openPageRequested(const QUrl &url);

private:
    void fail(const QString &why);
    void nextSlice();
    void finishDownload();

    AppNet *m_net;
    QString m_state = QStringLiteral("idle"), m_current, m_error, m_kind, m_target, m_keepDir;
    AppUpdate::Release m_release;
    QString m_sha;
    quint64 m_run = 0;
    qint64 m_have = 0, m_total = 0;
    QString m_part;
};

} // namespace hop
