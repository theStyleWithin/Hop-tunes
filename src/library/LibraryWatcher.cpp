// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "library/LibraryWatcher.h"

#include <QDir>
#include <QFileSystemWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace hop {

LibraryWatcher::LibraryWatcher(QObject *parent)
    : QObject(parent), m_watcher(new QFileSystemWatcher(this))
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(1500);
    connect(&m_debounce, &QTimer::timeout, this, &LibraryWatcher::changed);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &LibraryWatcher::onPathChanged);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &LibraryWatcher::onPathChanged);
}

LibraryWatcher::~LibraryWatcher()
{
    m_cancel.storeRelease(1);                              // a walk of a slow drive must not hold up closing the window
    disconnect(&m_walk, nullptr, this, nullptr);
    m_walk.waitForFinished();
}

void LibraryWatcher::onPathChanged()
{
    m_debounce.start();   // restart: a burst of events (copying an album) collapses to one rescan
}

namespace {

// Steam keeps each game's own files in these: tens of thousands of folders that no library cares about.
bool isSteamBulk(const QString &parentName, const QString &name)
{
    if (parentName.compare(QLatin1String("steamapps"), Qt::CaseInsensitive) != 0) return false;
    static const QStringList bulk = {QStringLiteral("common"), QStringLiteral("compatdata"), QStringLiteral("shadercache"),
                                     QStringLiteral("workshop"), QStringLiteral("downloading"), QStringLiteral("temp")};
    return bulk.contains(name.toLower());
}

// The folder and the folders under it (to maxDepth levels, -1 = all), names only: nothing is opened or checked one by one.
void collect(const QString &dir, int depth, int maxDepth, int cap, const QAtomicInt *cancel, QSet<QString> &out)
{
    if ((maxDepth >= 0 && depth >= maxDepth) || out.size() >= cap || cancel->loadAcquire()) return;
    const QDir d(dir);
    const QStringList names = d.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::NoSort);
    for (const QString &n : names) {
        if (out.size() >= cap || cancel->loadAcquire()) return;
        if (isSteamBulk(d.dirName(), n)) continue;
        const QString p = dir + QLatin1Char('/') + n;
        out.insert(p);
        collect(p, depth + 1, maxDepth, cap, cancel, out);
    }
}

} // namespace

void LibraryWatcher::setFolders(const QStringList &folders, const QStringList &shallowFolders)
{
    if (m_maxDirs == 0) {   // watching is switched off
        if (!m_watched.isEmpty()) {
            if (!m_watcher->directories().isEmpty()) m_watcher->removePaths(m_watcher->directories());
            m_watched.clear();
        }
        return;
    }
    m_nextFolders = folders;
    m_nextShallow = shallowFolders;
    if (m_busy) { m_again = true; return; }                // the newest request runs when this walk is done
    startWalk();
}

void LibraryWatcher::startWalk()
{
    m_busy = true;
    m_again = false;
    const QStringList folders = m_nextFolders, shallow = m_nextShallow;
    const int cap = m_maxDirs > 0 ? qMin(m_maxDirs, int(kMaxWatched)) : int(kMaxWatched);
    m_cancel.storeRelease(0);
    disconnect(&m_walk, nullptr, this, nullptr);
    connect(&m_walk, &QFutureWatcher<QSet<QString>>::finished, this, [this] {
        const QSet<QString> want = m_walk.result();
        m_busy = false;
        apply(want);
        if (m_again) startWalk();
    });
    m_walk.setFuture(QtConcurrent::run([folders, shallow, cap, this] {
        QSet<QString> want;
        for (const QString &f : folders) {                 // the music, video and other folders first: they are watched in full
            if (f.isEmpty() || want.size() >= cap) continue;
            want.insert(f);
            collect(f, 0, -1, cap, &m_cancel, want);
        }
        for (const QString &f : shallow) {                 // then the game folders, only near the top
            if (f.isEmpty() || want.size() >= cap) continue;
            want.insert(f);
            collect(f, 0, kShallowDepth, cap, &m_cancel, want);
        }
        return want;
    }));
}

void LibraryWatcher::apply(const QSet<QString> &want)
{
    if (want == m_watched) return;
    QStringList drop, add;
    for (const QString &p : std::as_const(m_watched)) if (!want.contains(p)) drop << p;
    for (const QString &p : want) if (!m_watched.contains(p)) add << p;
    if (!m_watcher->files().isEmpty()) m_watcher->removePaths(m_watcher->files());
    if (!drop.isEmpty()) m_watcher->removePaths(drop);
    if (!add.isEmpty()) m_watcher->addPaths(add);
    m_watched = want;
}

} // namespace hop
