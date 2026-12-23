// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QAtomicInt>
#include <QFutureWatcher>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

class QFileSystemWatcher;

namespace hop {

// Live library updates (spec §6): watches the profile's folders via the kernel's inotify,
// through Qt's QFileSystemWatcher, and asks for a rescan a little while after something
// changes. Purely local file-system notifications — no network, no "phoning home" of any
// kind, just "a file in this folder changed". Debounced, because copying in an album
// fires many events in a burst and a scan mid-copy would see a half-written file.
//
// QFileSystemWatcher does not recurse: each directory must be added individually, and a
// brand-new subfolder (e.g. a freshly ripped album) isn't seen until the next refresh. So
// the caller re-calls setFolders() after every rescan — cheap, and keeps this class from
// having to duplicate the scanner's own directory walk.
class LibraryWatcher : public QObject {
    Q_OBJECT
public:
    explicit LibraryWatcher(QObject *parent = nullptr);
    ~LibraryWatcher() override;

    // Replaces the watch list with `folders` and every directory under them. Safe to call
    // repeatedly (e.g. after each rescan) — a no-op if the directory set hasn't changed.
    // `shallowFolders` (the game shelf's: huge drives with thousands of folders) are watched only two levels down.
    // The folders are listed on a worker thread, never the UI thread (a big USB drive used to freeze the window), the
    // total is capped well below the system's inotify limit, and Steam's own game files (steamapps/common, ...) are
    // never listed. A newer call replaces one still being worked on.
    void setFolders(const QStringList &folders, const QStringList &shallowFolders = {});

    // Off switch for devices where watching a whole tree is too heavy: with 0 nothing is watched (the library is
    // still rescanned at start-up and by "rescan now"). Walking a big tree and adding a watch per folder happens
    // on the calling (UI) thread, which froze Hop-tunes on Android ("isn't responding") after choosing a folder.
    // The default is unlimited, which is the desktop behaviour.
    void setMaxDirectories(int count) { m_maxDirs = count; }
    int watchedCount() const { return int(m_watched.size()); }

    static constexpr int kMaxWatched = 3000;          // directories, all folders together
    static constexpr int kShallowDepth = 2;           // levels below a game folder that are watched

signals:
    // Something changed under a watched folder; debounced (~1.5 s after the last event).
    void changed();

private:
    void onPathChanged();
    void startWalk();
    void apply(const QSet<QString> &want);
    int m_maxDirs = -1;

    QFutureWatcher<QSet<QString>> m_walk;
    QAtomicInt m_cancel{0};
    bool m_busy = false, m_again = false;
    QStringList m_nextFolders, m_nextShallow;

    QFileSystemWatcher *m_watcher;
    QTimer m_debounce;
    QSet<QString> m_watched;
};

} // namespace hop
