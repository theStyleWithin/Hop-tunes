// SPDX-License-Identifier: GPL-3.0-or-later
#include "library/ProfileDb.h"

#include "core/Sql.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QSet>

#include <cmath>

#include <sqlite3.h>

namespace hop {

using sql::Stmt;

ProfileDb::~ProfileDb() { close(); }

void ProfileDb::close()
{
    if (m_db) sqlite3_close(m_db);
    m_db = nullptr;
}

bool ProfileDb::exec(const char *sql)
{
    char *err = nullptr;
    if (sqlite3_exec(m_db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        m_error = QString::fromUtf8(err ? err : "sqlite error");
        sqlite3_free(err);
        return false;
    }
    return true;
}

bool ProfileDb::open(const QString &path)
{
    close();
    const bool memory = path == QLatin1String(":memory:");
    if (sqlite3_open_v2(path.toUtf8().constData(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        m_error = QString::fromUtf8(sqlite3_errmsg(m_db));
        close();
        return false;
    }
    if (!memory) QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    exec("PRAGMA foreign_keys=ON");
    exec("PRAGMA journal_mode=WAL");
    if (!migrate()) { close(); return false; }
    return true;
}

bool ProfileDb::migrate()
{
    Stmt v(m_db, "PRAGMA user_version");
    int version = (v.ok() && v.step() == SQLITE_ROW) ? v.i32(0) : 0;
    if (version < 1) {
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE stats (path TEXT PRIMARY KEY, play_count INTEGER NOT NULL DEFAULT 0,"
                    " skip_count INTEGER NOT NULL DEFAULT 0, last_played INTEGER NOT NULL DEFAULT 0,"
                    " hearted INTEGER NOT NULL DEFAULT 0)")
            && exec("CREATE TABLE history (id INTEGER PRIMARY KEY, path TEXT NOT NULL, played_at INTEGER NOT NULL)")
            && exec("CREATE INDEX history_time ON history(played_at)")
            && exec("CREATE TABLE playlist (id INTEGER PRIMARY KEY, name TEXT NOT NULL, smart INTEGER NOT NULL DEFAULT 0,"
                    " rules TEXT NOT NULL DEFAULT '', created INTEGER NOT NULL DEFAULT 0)")
            && exec("CREATE TABLE playlist_item (playlist_id INTEGER NOT NULL REFERENCES playlist(id) ON DELETE CASCADE,"
                    " pos INTEGER NOT NULL, path TEXT NOT NULL, PRIMARY KEY (playlist_id, pos))")
            && exec("CREATE TABLE pin (kind TEXT NOT NULL, ref TEXT NOT NULL, label TEXT NOT NULL DEFAULT '',"
                    " pos INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (kind, ref))")
            && exec("PRAGMA user_version=1")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 1;
    }
    if (version < 2) {
        // v2: video resume position (spec §5b).
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE video_progress (path TEXT PRIMARY KEY, position_ms INTEGER NOT NULL DEFAULT 0,"
                    " duration_ms INTEGER NOT NULL DEFAULT 0, updated_at INTEGER NOT NULL DEFAULT 0)")
            && exec("PRAGMA user_version=2")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 2;
    }
    if (version < 3) {
        // v3: per-profile album overrides (custom title/cover) and a manual track order.
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE album_override (ref TEXT PRIMARY KEY,"
                    " title TEXT NOT NULL DEFAULT '', art TEXT NOT NULL DEFAULT '')")
            && exec("CREATE TABLE album_track_order (ref TEXT NOT NULL, pos INTEGER NOT NULL,"
                    " path TEXT NOT NULL, PRIMARY KEY (ref, pos))")
            && exec("PRAGMA user_version=3")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 3;
    }
    if (version < 4) {
        // v4: a manual order for the whole-library "songs" list, per profile.
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE song_order (pos INTEGER PRIMARY KEY, path TEXT NOT NULL)")
            && exec("PRAGMA user_version=4")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 4;
    }
    if (version < 5) {
        // v5: a picked thumbnail per video, per profile.
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE video_thumb_override (path TEXT PRIMARY KEY, thumb TEXT NOT NULL)")
            && exec("PRAGMA user_version=5")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 5;
    }
    if (version < 6) {
        // v6: finished audiobooks / podcast episodes (resume positions are forgotten at the end).
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE item_played (path TEXT PRIMARY KEY, played_at INTEGER NOT NULL DEFAULT 0)")
            && exec("PRAGMA user_version=6")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 6;
    }
    if (version < 7) {
        // v7: details the user fills in for a video (title, year, cast, ...), one JSON object per video.
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE video_meta (path TEXT PRIMARY KEY, json TEXT NOT NULL)")
            && exec("PRAGMA user_version=7")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 7;
    }
    if (version < 8) {
        // v8: the user's own comments under a video (everyone else's are generated, never stored).
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE video_comment (id INTEGER PRIMARY KEY, path TEXT NOT NULL, "
                    "text TEXT NOT NULL, at INTEGER NOT NULL DEFAULT 0)")
            && exec("CREATE INDEX video_comment_path ON video_comment(path)")
            && exec("PRAGMA user_version=8")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 8;
    }
    if (version < 9) {
        // v9: the game shelf: the user's own title and notes for a game (exported with the profile), and the cover picture they picked
        // (a path to a copy kept in this profile's folder: like video_thumb_override it is never exported, the file stays on this device).
        // (The Party Watch beta used version 9 for library sharing, so every step from here on is "if not exists" and the next ones make sure
        // a profile that went through either line ends with all the tables.)
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE IF NOT EXISTS game_meta (path TEXT PRIMARY KEY, json TEXT NOT NULL)")
            && exec("CREATE TABLE IF NOT EXISTS game_cover_override (path TEXT PRIMARY KEY, cover TEXT NOT NULL)")
            && exec("PRAGMA user_version=9")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 9;
    }
    if (version < 10) {
        // v10: library sharing: the people allowed to connect, and what each may see (default: nothing).
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE IF NOT EXISTS share_guest (id INTEGER PRIMARY KEY, name TEXT NOT NULL, "
                    "secret TEXT NOT NULL UNIQUE, created INTEGER NOT NULL DEFAULT 0)")
            && exec("CREATE TABLE IF NOT EXISTS share_grant (guest_id INTEGER NOT NULL, path TEXT NOT NULL, "
                    "PRIMARY KEY (guest_id, path))")
            && exec("PRAGMA user_version=10")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
        version = 10;
    }
    if (version < 11) {
        // v11: libraries other people shared with this profile (it is their guest), with the key for each; and, for a profile that came
        // from the Party Watch beta (which stopped at 10 without the game shelf), the game tables.
        const bool ok = exec("BEGIN")
            && exec("CREATE TABLE IF NOT EXISTS share_host (id INTEGER PRIMARY KEY, name TEXT NOT NULL, address TEXT NOT NULL, "
                    "port INTEGER NOT NULL, guest_id INTEGER NOT NULL, secret TEXT NOT NULL, added INTEGER NOT NULL DEFAULT 0)")
            && exec("CREATE TABLE IF NOT EXISTS game_meta (path TEXT PRIMARY KEY, json TEXT NOT NULL)")
            && exec("CREATE TABLE IF NOT EXISTS game_cover_override (path TEXT PRIMARY KEY, cover TEXT NOT NULL)")
            && exec("PRAGMA user_version=11")
            && exec("COMMIT");
        if (!ok) { exec("ROLLBACK"); return false; }
    }
    return true;
}

// ---- stats + history ---------------------------------------------------------------

bool ProfileDb::recordPlay(const QString &path, qint64 when)
{
    if (!m_db) return false;
    Stmt s(m_db, "INSERT INTO stats(path, play_count, last_played) VALUES(?1, 1, ?2) "
                 "ON CONFLICT(path) DO UPDATE SET play_count = play_count + 1, last_played = ?2");
    s.bind(1, path); s.bind(2, when);
    Stmt h(m_db, "INSERT INTO history(path, played_at) VALUES(?1, ?2)");
    h.bind(1, path); h.bind(2, when);
    const bool ok = s.run() && h.run();
    // History is for "recently played"; keep it bounded.
    exec("DELETE FROM history WHERE id <= (SELECT MAX(id) - 5000 FROM history)");
    return ok;
}

bool ProfileDb::recordSkip(const QString &path)
{
    if (!m_db) return false;
    Stmt s(m_db, "INSERT INTO stats(path, skip_count) VALUES(?1, 1) "
                 "ON CONFLICT(path) DO UPDATE SET skip_count = skip_count + 1");
    s.bind(1, path);
    return s.run();
}

bool ProfileDb::setHearted(const QString &path, bool hearted)
{
    if (!m_db) return false;
    Stmt s(m_db, "INSERT INTO stats(path, hearted) VALUES(?1, ?2) ON CONFLICT(path) DO UPDATE SET hearted = ?2");
    s.bind(1, path); s.bind(2, hearted ? 1 : 0);
    return s.run();
}

QHash<QString, TrackStats> ProfileDb::allStats() const
{
    QHash<QString, TrackStats> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path, play_count, skip_count, last_played, hearted FROM stats");
    while (s.step() == SQLITE_ROW)
        out.insert(s.str(0), TrackStats{s.i32(1), s.i32(2), s.i64(3), s.i32(4) != 0});
    return out;
}

QList<HistoryEntry> ProfileDb::history(int limit) const
{
    QList<HistoryEntry> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path, played_at FROM history ORDER BY played_at DESC, id DESC LIMIT ?1");
    s.bind(1, limit);
    while (s.step() == SQLITE_ROW) out.append({s.str(0), s.i64(1)});
    return out;
}

// ---- playlists -------------------------------------------------------------------

QList<Playlist> ProfileDb::playlists() const
{
    QList<Playlist> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT id, name, smart, rules, created FROM playlist ORDER BY name COLLATE NOCASE, id");
    while (s.step() == SQLITE_ROW) out.append({s.i64(0), s.str(1), s.i32(2) != 0, s.str(3), s.i64(4)});
    return out;
}

Playlist ProfileDb::playlist(qint64 id) const
{
    if (!m_db) return {};
    Stmt s(m_db, "SELECT id, name, smart, rules, created FROM playlist WHERE id = ?1");
    s.bind(1, id);
    return s.step() == SQLITE_ROW ? Playlist{s.i64(0), s.str(1), s.i32(2) != 0, s.str(3), s.i64(4)} : Playlist{};
}

qint64 ProfileDb::createPlaylist(const QString &name, bool smart, const QString &rules)
{
    if (!m_db || name.trimmed().isEmpty()) return 0;
    Stmt s(m_db, "INSERT INTO playlist(name, smart, rules, created) VALUES(?1, ?2, ?3, ?4)");
    s.bind(1, name.trimmed()); s.bind(2, smart ? 1 : 0); s.bind(3, rules);
    s.bind(4, QDateTime::currentSecsSinceEpoch());
    return s.run() ? sqlite3_last_insert_rowid(m_db) : 0;
}

bool ProfileDb::renamePlaylist(qint64 id, const QString &name)
{
    if (!m_db || name.trimmed().isEmpty()) return false;
    Stmt s(m_db, "UPDATE playlist SET name = ?2 WHERE id = ?1");
    s.bind(1, id); s.bind(2, name.trimmed());
    return s.run() && sqlite3_changes(m_db) == 1;
}

bool ProfileDb::setPlaylistRules(qint64 id, const QString &rules)
{
    if (!m_db) return false;
    Stmt s(m_db, "UPDATE playlist SET rules = ?2 WHERE id = ?1 AND smart = 1");
    s.bind(1, id); s.bind(2, rules);
    return s.run() && sqlite3_changes(m_db) == 1;
}

bool ProfileDb::deletePlaylist(qint64 id)
{
    if (!m_db) return false;
    Stmt s(m_db, "DELETE FROM playlist WHERE id = ?1");
    s.bind(1, id);
    if (!s.run() || sqlite3_changes(m_db) != 1) return false;
    unpin(QStringLiteral("playlist"), QString::number(id));
    return true;
}

QStringList ProfileDb::playlistItems(qint64 id) const
{
    QStringList out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path FROM playlist_item WHERE playlist_id = ?1 ORDER BY pos");
    s.bind(1, id);
    while (s.step() == SQLITE_ROW) out << s.str(0);
    return out;
}

bool ProfileDb::setPlaylistItems(qint64 id, const QStringList &paths)
{
    if (!m_db || playlist(id).id == 0) return false;
    if (!exec("BEGIN")) return false;
    Stmt d(m_db, "DELETE FROM playlist_item WHERE playlist_id = ?1");
    d.bind(1, id);
    bool ok = d.run();
    Stmt ins(m_db, "INSERT INTO playlist_item(playlist_id, pos, path) VALUES(?1, ?2, ?3)");
    for (int i = 0; ok && i < paths.size(); ++i) {
        ins.bind(1, id); ins.bind(2, i); ins.bind(3, paths[i]);
        ok = ins.run();
        ins.reset();
    }
    if (!ok) { exec("ROLLBACK"); return false; }
    return exec("COMMIT");
}

bool ProfileDb::addToPlaylist(qint64 id, const QStringList &paths)
{
    return setPlaylistItems(id, playlistItems(id) + paths);
}

bool ProfileDb::removeFromPlaylist(qint64 id, int pos)
{
    QStringList items = playlistItems(id);
    if (pos < 0 || pos >= items.size()) return false;
    items.removeAt(pos);
    return setPlaylistItems(id, items);
}

bool ProfileDb::movePlaylistItem(qint64 id, int from, int to)
{
    QStringList items = playlistItems(id);
    if (from < 0 || from >= items.size() || to < 0 || to >= items.size()) return false;
    if (from == to) return true;
    items.move(from, to);
    return setPlaylistItems(id, items);
}

// ---- pins --------------------------------------------------------------------------

QList<Pin> ProfileDb::pins() const
{
    QList<Pin> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT kind, ref, label FROM pin ORDER BY pos, rowid");
    while (s.step() == SQLITE_ROW) out.append({s.str(0), s.str(1), s.str(2)});
    return out;
}

bool ProfileDb::pin(const Pin &p)
{
    if (!m_db || p.kind.isEmpty() || p.ref.isEmpty()) return false;
    Stmt s(m_db, "INSERT INTO pin(kind, ref, label, pos) VALUES(?1, ?2, ?3, (SELECT COALESCE(MAX(pos), 0) + 1 FROM pin)) "
                 "ON CONFLICT(kind, ref) DO UPDATE SET label = ?3");
    s.bind(1, p.kind); s.bind(2, p.ref); s.bind(3, p.label);
    return s.run();
}

bool ProfileDb::unpin(const QString &kind, const QString &ref)
{
    if (!m_db) return false;
    Stmt s(m_db, "DELETE FROM pin WHERE kind = ?1 AND ref = ?2");
    s.bind(1, kind); s.bind(2, ref);
    return s.run();
}

bool ProfileDb::isPinned(const QString &kind, const QString &ref) const
{
    if (!m_db) return false;
    Stmt s(m_db, "SELECT 1 FROM pin WHERE kind = ?1 AND ref = ?2");
    s.bind(1, kind); s.bind(2, ref);
    return s.step() == SQLITE_ROW;
}

// ---- video resume position (spec §5b) -----------------------------------------------

VideoProgress ProfileDb::videoProgress(const QString &path) const
{
    VideoProgress p;
    if (!m_db) return p;
    Stmt s(m_db, "SELECT position_ms, duration_ms, updated_at FROM video_progress WHERE path = ?1");
    s.bind(1, path);
    if (s.step() == SQLITE_ROW) { p.positionMs = s.i64(0); p.durationMs = s.i64(1); p.updatedAt = s.i64(2); }
    return p;
}

bool ProfileDb::setVideoProgress(const QString &path, qint64 positionMs, qint64 durationMs)
{
    if (!m_db) return false;
    // Finished (or near enough): forget it, so it plays from the start next time rather
    // than appearing to resume one second from the end.
    if (durationMs > 0 && positionMs >= durationMs - 5000) {
        Stmt d(m_db, "DELETE FROM video_progress WHERE path = ?1");
        d.bind(1, path);
        return d.run();
    }
    Stmt s(m_db, "INSERT INTO video_progress(path, position_ms, duration_ms, updated_at) VALUES(?1, ?2, ?3, ?4) "
                 "ON CONFLICT(path) DO UPDATE SET position_ms = ?2, duration_ms = ?3, updated_at = ?4");
    s.bind(1, path); s.bind(2, positionMs); s.bind(3, durationMs); s.bind(4, QDateTime::currentSecsSinceEpoch());
    return s.run();
}

// ---- album overrides ----------------------------------------------------------------

QHash<QString, AlbumOverride> ProfileDb::albumOverrides() const
{
    QHash<QString, AlbumOverride> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT ref, title, art FROM album_override");
    while (s.step() == SQLITE_ROW) out.insert(s.str(0), AlbumOverride{s.str(1), s.str(2)});
    return out;
}

bool ProfileDb::setAlbumOverrideTitle(const QString &ref, const QString &title)
{
    if (!m_db || ref.isEmpty()) return false;
    Stmt s(m_db, "INSERT INTO album_override(ref, title) VALUES(?1, ?2) "
                 "ON CONFLICT(ref) DO UPDATE SET title = ?2");
    s.bind(1, ref); s.bind(2, title.trimmed());
    return s.run();
}

bool ProfileDb::setAlbumOverrideArt(const QString &ref, const QString &artPath)
{
    if (!m_db || ref.isEmpty()) return false;
    Stmt s(m_db, "INSERT INTO album_override(ref, art) VALUES(?1, ?2) "
                 "ON CONFLICT(ref) DO UPDATE SET art = ?2");
    s.bind(1, ref); s.bind(2, artPath);
    return s.run();
}

QHash<QString, QString> ProfileDb::videoMetas() const
{
    QHash<QString, QString> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path, json FROM video_meta");
    while (s.step() == SQLITE_ROW) out.insert(s.str(0), s.str(1));
    return out;
}

bool ProfileDb::setVideoMeta(const QString &videoPath, const QString &json)
{
    if (!m_db || videoPath.isEmpty()) return false;
    if (json.isEmpty()) {
        Stmt d(m_db, "DELETE FROM video_meta WHERE path = ?1");
        d.bind(1, videoPath);
        return d.run();
    }
    Stmt s(m_db, "INSERT INTO video_meta(path, json) VALUES(?1, ?2) ON CONFLICT(path) DO UPDATE SET json = ?2");
    s.bind(1, videoPath); s.bind(2, json);
    return s.run();
}

// ---- library sharing ----------------------------------------------------------------

qint64 ProfileDb::addShareHost(const ShareHost &h)
{
    if (!m_db || h.address.isEmpty() || h.port == 0 || h.secret.size() != 64) return 0;
    Stmt s(m_db, "INSERT INTO share_host(name, address, port, guest_id, secret, added) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
    s.bind(1, h.name.left(60)); s.bind(2, h.address); s.bind(3, int(h.port)); s.bind(4, h.guestId); s.bind(5, h.secret); s.bind(6, h.added);
    return s.run() ? sqlite3_last_insert_rowid(m_db) : 0;
}

QList<ShareHost> ProfileDb::shareHosts() const
{
    QList<ShareHost> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT id, name, address, port, guest_id, secret, added FROM share_host ORDER BY added, id");
    while (s.step() == SQLITE_ROW)
        out.append(ShareHost{s.i64(0), s.str(1), s.str(2), quint16(s.i32(3)), s.i64(4), s.str(5), s.i64(6)});
    return out;
}

bool ProfileDb::removeShareHost(qint64 id)
{
    if (!m_db) return false;
    Stmt s(m_db, "DELETE FROM share_host WHERE id = ?1");
    s.bind(1, id);
    return s.run();
}

bool ProfileDb::setShareHostAddress(qint64 id, const QString &address, quint16 port)
{
    if (!m_db || address.isEmpty() || port == 0) return false;
    Stmt s(m_db, "UPDATE share_host SET address = ?2, port = ?3 WHERE id = ?1");
    s.bind(1, id); s.bind(2, address); s.bind(3, int(port));
    return s.run();
}

qint64 ProfileDb::addShareGuest(const QString &name, const QString &secretHex, qint64 created)
{
    if (!m_db || secretHex.size() != 64) return 0;
    Stmt s(m_db, "INSERT INTO share_guest(name, secret, created) VALUES(?1, ?2, ?3)");
    s.bind(1, name.left(60)); s.bind(2, secretHex); s.bind(3, created);
    return s.run() ? sqlite3_last_insert_rowid(m_db) : 0;
}

QList<ShareGuest> ProfileDb::shareGuests() const
{
    QList<ShareGuest> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT id, name, created FROM share_guest ORDER BY created, id");
    while (s.step() == SQLITE_ROW) out.append(ShareGuest{s.i64(0), s.str(1), s.i64(2)});
    return out;
}

bool ProfileDb::removeShareGuest(qint64 id)
{
    if (!m_db) return false;
    Stmt g(m_db, "DELETE FROM share_grant WHERE guest_id = ?1");
    g.bind(1, id);
    if (!g.run()) return false;
    Stmt s(m_db, "DELETE FROM share_guest WHERE id = ?1");
    s.bind(1, id);
    return s.run();
}

QByteArray ProfileDb::shareGuestSecret(qint64 id) const
{
    if (!m_db || id <= 0) return {};
    Stmt s(m_db, "SELECT secret FROM share_guest WHERE id = ?1");
    s.bind(1, id);
    return s.step() == SQLITE_ROW ? QByteArray::fromHex(s.str(0).toLatin1()) : QByteArray();
}

bool ProfileDb::setShareGrants(qint64 guestId, const QStringList &paths, bool granted)
{
    if (!m_db || guestId <= 0) return false;
    if (paths.isEmpty()) return true;
    if (!exec("BEGIN")) return false;
    Stmt s(m_db, granted ? "INSERT OR IGNORE INTO share_grant(guest_id, path) VALUES(?1, ?2)"
                         : "DELETE FROM share_grant WHERE guest_id = ?1 AND path = ?2");
    for (const QString &p : paths) {
        s.bind(1, guestId); s.bind(2, p);
        if (s.step() != SQLITE_DONE) { exec("ROLLBACK"); return false; }
        s.reset();
    }
    return exec("COMMIT");
}

bool ProfileDb::isShared(qint64 guestId, const QString &path) const
{
    if (!m_db || guestId <= 0) return false;
    Stmt s(m_db, "SELECT 1 FROM share_grant WHERE guest_id = ?1 AND path = ?2");
    s.bind(1, guestId); s.bind(2, path);
    return s.step() == SQLITE_ROW;
}

QSet<QString> ProfileDb::shareGrants(qint64 guestId) const
{
    QSet<QString> out;
    if (!m_db || guestId <= 0) return out;
    Stmt s(m_db, "SELECT path FROM share_grant WHERE guest_id = ?1");
    s.bind(1, guestId);
    while (s.step() == SQLITE_ROW) out.insert(s.str(0));
    return out;
}

QList<VideoComment> ProfileDb::videoComments(const QString &videoPath) const
{
    QList<VideoComment> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT id, text, at FROM video_comment WHERE path = ?1 ORDER BY at DESC, id DESC");
    s.bind(1, videoPath);
    while (s.step() == SQLITE_ROW) out.append(VideoComment{s.i64(0), s.str(1), s.i64(2)});
    return out;
}

qint64 ProfileDb::addVideoComment(const QString &videoPath, const QString &text, qint64 at)
{
    if (!m_db || videoPath.isEmpty() || text.isEmpty()) return 0;
    Stmt s(m_db, "INSERT INTO video_comment(path, text, at) VALUES(?1, ?2, ?3)");
    s.bind(1, videoPath); s.bind(2, text); s.bind(3, at);
    return s.run() ? sqlite3_last_insert_rowid(m_db) : 0;
}

bool ProfileDb::removeVideoComment(qint64 id)
{
    if (!m_db) return false;
    Stmt s(m_db, "DELETE FROM video_comment WHERE id = ?1");
    s.bind(1, id);
    return s.run();
}

QSet<QString> ProfileDb::playedItems() const
{
    QSet<QString> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path FROM item_played");
    while (s.step() == SQLITE_ROW) out.insert(s.str(0));
    return out;
}

bool ProfileDb::setItemPlayed(const QString &path, bool played)
{
    if (!m_db || path.isEmpty()) return false;
    if (!played) {
        Stmt d(m_db, "DELETE FROM item_played WHERE path = ?1");
        d.bind(1, path);
        return d.run();
    }
    Stmt s(m_db, "INSERT INTO item_played(path, played_at) VALUES(?1, ?2) ON CONFLICT(path) DO NOTHING");
    s.bind(1, path); s.bind(2, qint64(QDateTime::currentSecsSinceEpoch()));
    return s.run();
}

QHash<QString, QString> ProfileDb::videoThumbOverrides() const
{
    QHash<QString, QString> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path, thumb FROM video_thumb_override");
    while (s.step() == SQLITE_ROW) out.insert(s.str(0), s.str(1));
    return out;
}

bool ProfileDb::setVideoThumbOverride(const QString &videoPath, const QString &thumbPath)
{
    if (!m_db || videoPath.isEmpty()) return false;
    if (thumbPath.isEmpty()) {
        Stmt d(m_db, "DELETE FROM video_thumb_override WHERE path = ?1");
        d.bind(1, videoPath);
        return d.run();
    }
    Stmt s(m_db, "INSERT INTO video_thumb_override(path, thumb) VALUES(?1, ?2) "
                 "ON CONFLICT(path) DO UPDATE SET thumb = ?2");
    s.bind(1, videoPath); s.bind(2, thumbPath);
    return s.run();
}

QHash<QString, QString> ProfileDb::gameMetas() const
{
    QHash<QString, QString> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path, json FROM game_meta");
    while (s.step() == SQLITE_ROW) out.insert(s.str(0), s.str(1));
    return out;
}

bool ProfileDb::setGameMeta(const QString &gamePath, const QString &json)
{
    if (!m_db || gamePath.isEmpty()) return false;
    if (json.isEmpty()) {
        Stmt d(m_db, "DELETE FROM game_meta WHERE path = ?1");
        d.bind(1, gamePath);
        return d.run();
    }
    Stmt s(m_db, "INSERT INTO game_meta(path, json) VALUES(?1, ?2) ON CONFLICT(path) DO UPDATE SET json = ?2");
    s.bind(1, gamePath); s.bind(2, json);
    return s.run();
}

QHash<QString, QString> ProfileDb::gameCoverOverrides() const
{
    QHash<QString, QString> out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path, cover FROM game_cover_override");
    while (s.step() == SQLITE_ROW) out.insert(s.str(0), s.str(1));
    return out;
}

bool ProfileDb::setGameCoverOverride(const QString &gamePath, const QString &coverPath)
{
    if (!m_db || gamePath.isEmpty()) return false;
    if (coverPath.isEmpty()) {
        Stmt d(m_db, "DELETE FROM game_cover_override WHERE path = ?1");
        d.bind(1, gamePath);
        return d.run();
    }
    Stmt s(m_db, "INSERT INTO game_cover_override(path, cover) VALUES(?1, ?2) "
                 "ON CONFLICT(path) DO UPDATE SET cover = ?2");
    s.bind(1, gamePath); s.bind(2, coverPath);
    return s.run();
}

QStringList ProfileDb::albumTrackOrder(const QString &ref) const
{
    QStringList out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path FROM album_track_order WHERE ref = ?1 ORDER BY pos");
    s.bind(1, ref);
    while (s.step() == SQLITE_ROW) out << s.str(0);
    return out;
}

bool ProfileDb::setAlbumTrackOrder(const QString &ref, const QStringList &paths)
{
    if (!m_db || ref.isEmpty()) return false;
    if (!exec("BEGIN")) return false;
    Stmt d(m_db, "DELETE FROM album_track_order WHERE ref = ?1");
    d.bind(1, ref);
    bool ok = d.run();
    Stmt ins(m_db, "INSERT INTO album_track_order(ref, pos, path) VALUES(?1, ?2, ?3)");
    for (int i = 0; ok && i < paths.size(); ++i) {
        ins.bind(1, ref); ins.bind(2, i); ins.bind(3, paths[i]);
        ok = ins.run();
        ins.reset();
    }
    if (!ok) { exec("ROLLBACK"); return false; }
    return exec("COMMIT");
}

// ---- whole-library song order ---------------------------------------------------------

QStringList ProfileDb::songOrder() const
{
    QStringList out;
    if (!m_db) return out;
    Stmt s(m_db, "SELECT path FROM song_order ORDER BY pos");
    while (s.step() == SQLITE_ROW) out << s.str(0);
    return out;
}

bool ProfileDb::setSongOrder(const QStringList &paths)
{
    if (!m_db) return false;
    if (!exec("BEGIN")) return false;
    bool ok = exec("DELETE FROM song_order");
    Stmt ins(m_db, "INSERT INTO song_order(pos, path) VALUES(?1, ?2)");
    for (int i = 0; ok && i < paths.size(); ++i) {
        ins.bind(1, i); ins.bind(2, paths[i]);
        ok = ins.run();
        ins.reset();
    }
    if (!ok) { exec("ROLLBACK"); return false; }
    return exec("COMMIT");
}

// ---- artist merges follow their albums' edits ------------------------------------------------

bool ProfileDb::copyArtistRefs(const QString &from, const QString &to)
{
    if (!m_db || from.isEmpty() || to.isEmpty() || from == to) return false;
    if (!exec("BEGIN")) return false;
    // refs are "<artist>\x1f<album>"; match the artist part exactly (no LIKE: names may hold % or _)
    const char *copy[] = {
        "INSERT OR IGNORE INTO album_override(ref, title, art) SELECT ?2 || substr(ref, length(?1) + 1), title, art "
        "FROM album_override WHERE substr(ref, 1, length(?1) + 1) = ?1 || char(31)",
        "INSERT OR IGNORE INTO album_track_order(ref, pos, path) SELECT ?2 || substr(ref, length(?1) + 1), pos, path "
        "FROM album_track_order WHERE substr(ref, 1, length(?1) + 1) = ?1 || char(31)",
        "INSERT OR IGNORE INTO pin(kind, ref, label, pos) SELECT kind, ?2 || substr(ref, length(?1) + 1), label, "
        "(SELECT COALESCE(MAX(pos), 0) FROM pin) + 1 FROM pin WHERE kind = 'album' AND substr(ref, 1, length(?1) + 1) = ?1 || char(31)",
        "INSERT OR IGNORE INTO pin(kind, ref, label, pos) SELECT 'artist', ?2, ?2, "
        "(SELECT COALESCE(MAX(pos), 0) FROM pin) + 1 FROM pin WHERE kind = 'artist' AND ref = ?1",
    };
    bool ok = true;
    for (const char *sql : copy) {
        Stmt s(m_db, sql);
        if (!s.ok()) { ok = false; break; }
        s.bind(1, from); s.bind(2, to);
        ok = s.run();
        if (!ok) break;
    }
    if (!ok) { exec("ROLLBACK"); return false; }
    return exec("COMMIT");
}

bool ProfileDb::copyAlbumRefs(const QString &fromRef, const QString &toRef)
{
    if (!m_db || fromRef.isEmpty() || toRef.isEmpty() || fromRef == toRef) return false;
    if (!exec("BEGIN")) return false;
    const char *copy[] = {
        "INSERT OR IGNORE INTO album_override(ref, title, art) SELECT ?2, title, art FROM album_override WHERE ref = ?1",
        "INSERT OR IGNORE INTO album_track_order(ref, pos, path) SELECT ?2, pos, path FROM album_track_order WHERE ref = ?1",
        "INSERT OR IGNORE INTO pin(kind, ref, label, pos) SELECT kind, ?2, label, (SELECT COALESCE(MAX(pos), 0) FROM pin) + 1 "
        "FROM pin WHERE kind = 'album' AND ref = ?1",
    };
    bool ok = true;
    for (const char *sql : copy) {
        Stmt s(m_db, sql);
        if (!s.ok()) { ok = false; break; }
        s.bind(1, fromRef); s.bind(2, toRef);
        ok = s.run();
        if (!ok) break;
    }
    if (!ok) { exec("ROLLBACK"); return false; }
    return exec("COMMIT");
}

// ---- export / import ----------------------------------------------------------------------

namespace {

// One entry per table in the profile file. Column kinds: 't' text, 'i' integer. Columns that
// hold a picture path on this device (album covers) are simply not listed, so they stay empty.
// Everything else in the profile database that is not listed here is never exported.
struct TableSpec {
    const char *name;
    const char *cols;      // e.g. "ti" = text, integer
    const char *names;     // comma separated column names, in the same order
};

const TableSpec kTables[] = {
    {"stats",             "tiiii", "path,play_count,skip_count,last_played,hearted"},
    {"history",           "ti",    "path,played_at"},
    {"playlist",          "itiit", "id,name,smart,created,rules"},
    {"playlist_item",     "iit",   "playlist_id,pos,path"},
    {"pin",               "ttti",  "kind,ref,label,pos"},
    {"video_progress",    "tiii",  "path,position_ms,duration_ms,updated_at"},
    {"album_override",    "tt",    "ref,title"},
    {"album_track_order", "tit",   "ref,pos,path"},
    {"song_order",        "it",    "pos,path"},
    {"item_played",       "ti",    "path,played_at"},
    {"video_meta",        "tt",    "path,json"},
    {"video_comment",     "tti",   "path,text,at"},
    {"game_meta",         "tt",    "path,json"},
};

constexpr int kMaxRowsPerTable = 2'000'000;
constexpr int kMaxTextLength = 200'000;

QStringList columnNames(const TableSpec &t) { return QString::fromLatin1(t.names).split(QLatin1Char(',')); }

} // namespace

QJsonObject ProfileDb::exportData() const
{
    QJsonObject out;
    if (!m_db) return out;
    for (const TableSpec &t : kTables) {
        const QStringList cols = columnNames(t);
        QJsonArray rows;
        Stmt s(m_db, qPrintable(QStringLiteral("SELECT %1 FROM %2").arg(cols.join(QLatin1Char(',')), QString::fromLatin1(t.name))));
        if (!s.ok()) continue;
        while (s.step() == SQLITE_ROW) {
            QJsonArray row;
            for (int i = 0; i < cols.size(); ++i)
                row.append(t.cols[i] == 't' ? QJsonValue(s.str(i)) : QJsonValue(double(s.i64(i))));
            rows.append(row);
        }
        out.insert(QString::fromLatin1(t.name), rows);
    }
    return out;
}

bool ProfileDb::importData(const QJsonObject &data, QString *error)
{
    auto fail = [&](const QString &why) { if (error) *error = why; return false; };
    if (!m_db) return fail(QStringLiteral("no profile database"));
    // Pass 1: validate everything before a single row is written.
    for (auto it = data.constBegin(); it != data.constEnd(); ++it) {
        bool known = false;
        for (const TableSpec &t : kTables) known = known || it.key() == QLatin1String(t.name);
        if (!known) return fail(QStringLiteral("the file has a section this version does not know (%1)").arg(it.key()));
    }
    for (const TableSpec &t : kTables) {
        const QJsonValue v = data.value(QLatin1String(t.name));
        if (v.isUndefined()) continue;
        if (!v.isArray()) return fail(QStringLiteral("the %1 section is not a list").arg(QLatin1String(t.name)));
        const QJsonArray rows = v.toArray();
        if (rows.size() > kMaxRowsPerTable) return fail(QStringLiteral("the %1 section is too large").arg(QLatin1String(t.name)));
        const int n = int(strlen(t.cols));
        for (const QJsonValue &rv : rows) {
            if (!rv.isArray() || rv.toArray().size() != n)
                return fail(QStringLiteral("a row in %1 is malformed").arg(QLatin1String(t.name)));
            const QJsonArray row = rv.toArray();
            for (int i = 0; i < n; ++i) {
                if (t.cols[i] == 't') {
                    if (!row[i].isString() || row[i].toString().size() > kMaxTextLength)
                        return fail(QStringLiteral("a row in %1 is malformed").arg(QLatin1String(t.name)));
                } else {
                    const double d = row[i].toDouble(-1e300);
                    if (!row[i].isDouble() || d != std::floor(d) || d < -9e15 || d > 9e15)
                        return fail(QStringLiteral("a row in %1 is malformed").arg(QLatin1String(t.name)));
                }
            }
        }
    }
    // playlist items must belong to a playlist in the same file
    QSet<qint64> ids;
    for (const QJsonValue &rv : data.value(QLatin1String("playlist")).toArray()) ids.insert(qint64(rv.toArray()[0].toDouble()));
    if (ids.size() != data.value(QLatin1String("playlist")).toArray().size())
        return fail(QStringLiteral("two playlists share an id"));
    for (const QJsonValue &rv : data.value(QLatin1String("playlist_item")).toArray())
        if (!ids.contains(qint64(rv.toArray()[0].toDouble()))) return fail(QStringLiteral("a playlist item has no playlist"));

    // Pass 2: write, all or nothing.
    if (!exec("BEGIN")) return fail(m_error);
    bool ok = true;
    for (const TableSpec &t : kTables) {
        const QJsonArray rows = data.value(QLatin1String(t.name)).toArray();
        if (rows.isEmpty()) continue;
        const QStringList cols = columnNames(t);
        QStringList marks;
        for (int i = 0; i < cols.size(); ++i) marks << QStringLiteral("?%1").arg(i + 1);
        Stmt ins(m_db, qPrintable(QStringLiteral("INSERT OR REPLACE INTO %1(%2) VALUES(%3)")
                                       .arg(QString::fromLatin1(t.name), cols.join(QLatin1Char(',')), marks.join(QLatin1Char(',')))));
        if (!ins.ok()) { ok = false; break; }
        for (const QJsonValue &rv : rows) {
            const QJsonArray row = rv.toArray();
            for (int i = 0; i < cols.size(); ++i) {
                if (t.cols[i] == 't') ins.bind(i + 1, row[i].toString());
                else ins.bind(i + 1, qint64(row[i].toDouble()));
            }
            ok = ins.run();
            ins.reset();
            if (!ok) break;
        }
        if (!ok) break;
    }
    if (!ok) { const QString why = m_error; exec("ROLLBACK"); return fail(why.isEmpty() ? QStringLiteral("could not write the profile data") : why); }
    return exec("COMMIT") ? true : fail(m_error);
}

} // namespace hop
