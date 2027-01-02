// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "apps/RecompCatalog.h"
#include "apps/RecompInstall.h"
#include "net/AppNet.h"

#include <QFutureWatcher>
#include <QJsonObject>
#include <QObject>
#include <QMap>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QUrl>

#include <functional>

namespace hop {

// The recomps part of the game shelf: browse the recomps that exist (native PC versions of console games, made by their developers) and put the
// ones you want on your own list. Think of RecompLauncher's catalog and library pages, without an account: your list lives in this profile, on
// this computer. It adds recomps to your list and lets you read up on them; it does not install or start them.
//
// Offline first. Nothing is asked of the internet until the person allows this part (settings > games, or the card on its page) and presses the
// button that gets the list; then one file comes (recomplauncher.com/pc-catalog.json, about 5 MB packed) and a trimmed copy is kept in the profile,
// so browsing and reading work with no connection afterwards. Covers and pictures come from the same project's media site (recompstore.com), only
// while the part is open, and the covers of recomps on your list are kept in the profile so they show offline too. Everything goes through the
// gateway (net/AppNet): what is sent is the address asked for and the person's internet address, like any visitor; no account, no sign-in, no
// cookies, no Hop-tunes details. Not made or endorsed by RecompLauncher or recomplauncher.com: the list belongs to that project.
class RecompClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool isOpen READ isOpen NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)                    // "none" (no list yet) | "loading" | "ready" | "error"
    Q_PROPERTY(QString message READ message NOTIFY changed)                // a plain sentence about the last step ("" when all is well)
    Q_PROPERTY(QString updated READ updated NOTIFY listChanged)            // the day the list on this computer was made ("2026-12-22"), "" without one
    Q_PROPERTY(int total READ total NOTIFY listChanged)                    // how many recomps the list holds
    Q_PROPERTY(QVariantList origins READ origins NOTIFY listChanged)       // the consoles: [{id, name, count}], the most recomps first
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)    // the page of matches: recomps as maps (see RecompEntry::toMap) plus "added"
    Q_PROPERTY(int matches READ matches NOTIFY resultsChanged)             // how many recomps match in all
    Q_PROPERTY(bool hasMore READ hasMore NOTIFY resultsChanged)
    Q_PROPERTY(QString text READ text NOTIFY queryChanged)
    Q_PROPERTY(QString origin READ origin NOTIFY queryChanged)
    Q_PROPERTY(QString sort READ sort NOTIFY queryChanged)                 // "popular" | "new" | "name"
    Q_PROPERTY(bool onlyThisComputer READ onlyThisComputer NOTIFY queryChanged)   // only recomps with a build for this computer's system
    Q_PROPERTY(QString system READ system CONSTANT)                        // "linux" | "windows" | "macos"
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)    // the person's own list, newest first: works with no list and no connection
    Q_PROPERTY(int libraryCount READ libraryCount NOTIFY libraryChanged)
    Q_PROPERTY(bool canInstall READ canInstall NOTIFY installChanged)           // false for a guest (nothing is kept) and when there is nowhere to keep it
    Q_PROPERTY(QString workingOn READ workingOn NOTIFY installChanged)          // the recomp being installed or checked right now ("" when none)
    Q_PROPERTY(int favoriteCount READ favoriteCount NOTIFY favoritesChanged)          // how many recomps carry the star
    Q_PROPERTY(int blockedCount READ blockedCount NOTIFY blocksChanged)               // how many blocks the person has set
    Q_PROPERTY(int updatesAvailable READ updatesAvailable NOTIFY installChanged)   // how many installed recomps have a newer release
public:
    static constexpr const char *kApp = "recomps";
    static constexpr int kPage = 48;
    static constexpr int kMaxLibrary = 2000;
    static constexpr qint64 kMaxListBytes = 48LL * 1024 * 1024;     // the list unpacked (it is about 18 MB today)
    static constexpr qint64 kMaxImageBytes = 6LL * 1024 * 1024;

    explicit RecompClient(AppNet *net, QObject *parent = nullptr);

    // where this profile keeps the trimmed list and the covers (empty = nothing is kept: a guest); reads the list kept there
    void setDataDir(const QString &dir);

    bool isOpen() const { return m_open; }
    bool busy() const { return m_busy > 0 || m_parsing; }
    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QString updated() const { return m_list.updated.left(10); }
    int total() const { return int(m_list.entries.size()); }
    QVariantList origins() const { return m_origins; }
    QVariantList results() const { return m_results; }
    int matches() const { return int(m_matches.size()); }
    bool hasMore() const { return m_shown < m_matches.size(); }
    QString text() const { return m_query.text; }
    QString origin() const { return m_query.origin; }
    QString sort() const { return m_query.sort; }
    bool onlyThisComputer() const { return !m_query.system.isEmpty(); }
    QString system() const { return thisComputersSystem(); }
    QVariantList library() const;
    int libraryCount() const { return int(m_library.size()); }

    Q_INVOKABLE void open();              // needs the person's permission (AppNet); the lists on this computer work without it
    Q_INVOKABLE void close();             // drops everything on the way
    Q_INVOKABLE void refresh();           // gets the list from the site (only when asked): one file
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void setOrigin(const QString &origin);
    Q_INVOKABLE void setSort(const QString &sort);
    Q_INVOKABLE void setOnlyThisComputer(bool on);
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE QVariantMap detail(const QString &id) const;   // one recomp, from the list or (without it) from the person's own list; {} when unknown
    Q_INVOKABLE bool isAdded(const QString &id) const;
    Q_INVOKABLE bool add(const QString &id);       // puts it on the person's list (kept in the profile); false when unknown, already there or the list is full
    Q_INVOKABLE void remove(const QString &id);    // takes it off the list (and deletes its kept cover)
    // ---- installing and updating: the developer's own release (GitHub), the file for this system, checked against its checksum, unpacked into a folder
    // of its own on this computer. Nothing is started. Only when the person presses the button (or opens a recomp that is installed: then its release
    // is looked up so an update is noticed). Needs the internet permission of this part.
    Q_INVOKABLE QVariantMap installInfo(const QString &id) const;   // {installed, tag, verified, folder, update (bool), latest, busy, status, message, canInstall, needsConfirm, unsupported}
    Q_INVOKABLE void showBuilds(const QString &id);                 // looks up the newest release and lists its files to pick from (AppImage, a Windows zip ...): status "choose", installInfo().choices
    Q_INVOKABLE void installBuild(const QString &id, const QString &fileName);   // installs the file the person picked (any system: running a Windows build is up to them)
    Q_INVOKABLE void install(const QString &id);                    // install (or update to) the newest release; asks to confirm first when no checksum is known
    Q_INVOKABLE void installAnyway(const QString &id);              // after the question: install a file whose checksum nobody published
    Q_INVOKABLE void checkForUpdate(const QString &id);             // asks GitHub for this recomp's newest release
    Q_INVOKABLE void checkAllForUpdates();                          // the installed ones (at most 30, one after the other)
    Q_INVOKABLE void uninstall(const QString &id);                  // deletes what was installed (your list, review and replies stay)
    // Recomps RecompLauncher already installed: looks in its library.json (the usual places, or `file`) and puts the ones the list knows on this computer's
    // installed list, where they are (nothing is copied; Hop-tunes never deletes those folders). `id` = one recomp, "" = every one it finds.
    // {libraryFound, adopted, alreadyHere, notInList, message}
    Q_INVOKABLE QVariantMap adoptFromRecompLauncher(const QString &id, const QString &file = QString());
    Q_INVOKABLE QStringList recompLauncherLibraries() const;
    Q_INVOKABLE QString installRootPath() const { return m_root; }   // where Hop-tunes puts the recomps it installs ("" in a guest session)
    Q_INVOKABLE int installedCount() const;
    // Saves: where this recomp keeps them (only what its own release says), its data folder, and local copies. See RecompSaves.h.
    Q_INVOKABLE QVariantMap savesInfo(const QString &id) const;
    // The saves RecompLauncher keeps for this recomp (its "<game folder>/recompdata"), to bring over: {available, shared, folder, files, bytes, text}.
    // `shared` is true when Hop-tunes already uses RecompLauncher's own folder (a recomp it found there), so there is nothing to copy. `file`: a
    // library.json to look in ("" = the usual places).
    Q_INVOKABLE QVariantMap recompLauncherSaves(const QString &id, const QString &file = QString()) const;
    Q_INVOKABLE QString importRecompLauncherSaves(const QString &id, const QString &file = QString());      // a plain sentence: what was copied, or why not
    Q_INVOKABLE QString backUpSaves(const QString &id);             // "" when done, else why not
    Q_INVOKABLE QString restoreSaves(const QString &id, const QString &copy);
    Q_INVOKABLE QString deleteSaveData(const QString &id);          // only for a recomp that is not installed any more
    QString dataFolderOf(const QString &id) const;                  // its data folder: Hop-tunes' own, or RecompLauncher's recompdata for one adopted from it
    QString savesFolderOf(const QString &id) const;                 // the folder to show: the first save place that exists, else the data folder ("" when not installed)
    // How to start it: {program, args, env, workDir} from the release's own start section when it has a usable one, else the installed program; "problem" says why not.
    QVariantMap launchSpec(const QString &id) const;
    // the same, from only where recomps are installed and the id (no list, no window): also says "system" (the build that is installed)
    static QVariantMap launchSpecFor(const QString &root, const QString &id);
    // start it and wait until it ends (the windowless `--play-recomp` mode): its exit code; `why` is set when it could not start
    static int playAndWait(const QString &root, const QString &id, QString *why);
    Q_INVOKABLE QString entryOf(const QString &id) const;           // the installed program to start (absolute; "" when not installed or not known)
    Q_INVOKABLE QString installedSystem(const QString &id) const;    // "linux" | "windows" | "macos" | "" for the installed build
    Q_INVOKABLE QString folderOf(const QString &id) const;          // where it is installed ("" when not)
    void setInstallRoot(const QString &dir);                        // where installed recomps are kept ("" = nowhere: installing is off)
    bool canInstall() const { return !m_root.isEmpty(); }
    QString workingOn() const { return m_working; }
    int updatesAvailable() const;
    // the person's own shelf of recomps: "library" (on the list, not installed) and "installed". Items look like a game's on the games shelf:
    // [{id, path (= id), title, systemName, systemColor, cover, icon, tile, zoom, panX, panY}]; filter narrows by name, game, console or developer.
    // ---- favorites: a star the person puts on a recomp (kept with the profile) ----
    Q_INVOKABLE bool isFavorite(const QString &id) const { return m_favorites.contains(id); }
    Q_INVOKABLE void setFavorite(const QString &id, bool on);
    int favoriteCount() const { return int(m_favorites.size()); }
    // ---- blocks: the person decides what they do not want to see (there are no filters of Hop-tunes' own) ----
    // kind: "game" (one recomp), "developer" (all of theirs), "series" (all of it), "tag" (everything with it). Recomps that are installed are never hidden.
    Q_INVOKABLE bool block(const QString &kind, const QString &value);
    Q_INVOKABLE void unblock(const QString &kind, const QString &value);
    Q_INVOKABLE bool isBlocked(const QString &kind, const QString &value) const;
    Q_INVOKABLE int wouldHide(const QString &kind, const QString &value) const;      // how many recomps on the list (and in the library) a block hides
    Q_INVOKABLE QVariantList blocked() const;                                        // [{kind, value, label, hides}]
    Q_INVOKABLE QVariantMap blockChoices(const QString &id) const;                   // what can be blocked for this recomp: {game, developer, series, tags: [..]} (each with counts)
    int blockedCount() const { return m_bGames.size() + m_bDevs.size() + m_bSeries.size() + m_bTags.size(); }
    Q_INVOKABLE QVariantList shelfItems(const QString &section, const QString &filter = QString(), bool onlyFavorites = false) const;
    Q_INVOKABLE int sectionCount(const QString &section) const;
    // the person's own picture for a recomp's cover (a resized copy kept in the profile; shown instead of the one from the list)
    Q_INVOKABLE QString setCustomArt(const QString &id, const QUrl &image);   // "" when done, else why not
    Q_INVOKABLE void clearCustomArt(const QString &id);
    Q_INVOKABLE bool hasCustomArt(const QString &id) const;
    Q_INVOKABLE QString coverUrl(const QString &id, const QString &which = QStringLiteral("cover")) const;   // a picture QML can show: the kept copy, else the site's through the gateway, else ""

    // the person's list, saved with the profile (a guest keeps nothing)
    QJsonObject listsJson() const;
    void setListsJson(const QJsonObject &o);

    // for the tests: read a list as if the site had sent it (returns false when it is not a usable list)
    bool useListForTests(const QByteArray &json);

signals:
    void blocksChanged();
    void favoritesChanged();
    void changed();
    void listChanged();
    void resultsChanged();
    void queryChanged();
    void libraryChanged();
    void installChanged();
    void listsEdited();      // the person's list changed: worth saving in the profile

private:
    struct Added { RecompEntry entry; qint64 at = 0; };
    void setMessage(const QString &m);
    void setState(const QString &s);
    void applyList(RecompList list, bool fromSite);
    void rebuildOrigins();
    void rebuildResults();
    void saveListCopy();
    QString coverFile(const QString &id) const;
    bool blockedEntry(const RecompEntry &e) const;      // hidden by a block (the install state is not looked at here)
    QString customArtFile(const QString &id) const;      // the person's own picture ("" when none)
    bool inSection(const QString &id, const QString &section) const;
    void keepCover(const QString &id, const QString &url);
    struct Step { QString status, message; bool needsConfirm = false; bool unsupported = false; };
    void getRelease(const QString &id, std::function<void(RecompInstall::Release, QString)> done);
    void startInstall(const QString &id, bool anyway, const QString &exactAsset = QString(), const QString &sysChoice = QString(), const QString &patternOverride = QString());
    void checkNext();
    void refreshInstalled();
    void finishStep(const QString &id, const QString &status, const QString &message, bool needsConfirm = false, bool unsupported = false);
    const RecompEntry *findEntry(const QString &id) const;
    QString listCopyPath() const;

    AppNet *m_net;
    QString m_dir;
    bool m_open = false;
    bool m_parsing = false;
    int m_busy = 0;
    quint64 m_epoch = 0;
    QString m_state = QStringLiteral("none");
    QString m_message;
    RecompList m_list;
    QVariantList m_origins, m_results;
    QList<int> m_matches;
    int m_shown = 0;
    RecompQuery m_query;
    QList<Added> m_library;            // newest first
    QFutureWatcher<RecompList> m_parse;
    QString m_root;                                  // where installed recomps live (device wide: not in a profile, not in an export)
    QString m_working;                               // one install or check at a time
    QHash<QString, RecompInstall::Release> m_latest; // the newest release GitHub told of, per recomp, this session
    QHash<QString, Step> m_step;                     // how the last install / check of each went
    QStringList m_checkQueue;
    QSet<QString> m_installedIds;
    QSet<QString> m_favorites;
    QSet<QString> m_bGames;                          // blocks (developers, series and tags are kept lower case)
    QMap<QString, QString> m_bDevs, m_bSeries, m_bTags;   // lower case -> as written
    QHash<QString, QVariantList> m_choices;          // the files of the newest release, offered to pick from
    QHash<QString, QStringList> m_pending;            // a pick waiting for "install anyway": file, system, pattern
};

} // namespace hop
