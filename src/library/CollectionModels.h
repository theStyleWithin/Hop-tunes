// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "library/Track.h"

#include <QAbstractListModel>
#include <QHash>
#include <QList>

namespace hop {

// One album as shown in the collection: grouped by (album artist, album title).
struct Album {
    QString title;            // tag-derived; stable identity used for refs — never overridden
    QString artist;           // album artist, or track artist when no album artist is tagged
    int year = 0;
    QString art;              // first track's cover, if any
    QList<int> trackRows;     // indices into the library track list, in play order
    QString displayTitle;     // profile's custom title override, when set (empty: show title)
    QString displayArt;       // profile's custom cover override, when set (empty: show art)
};

struct Artist {
    QString name;
    QList<int> albumIndices; // indices into Collection::albums()
    int songCount = 0;
    QString art;
};

// This profile's fixes to artist names the scan got wrong. "merges" send every album of one
// artist to another ("16volt" -> "16Volt"), "albumMoves" send a single album. The artist on the
// receiving end takes over: its name is the one shown, and its cover wins when albums combine.
// Names are compared ignoring case; chains (A->B, B->C) are followed and loops are cut.
struct ArtistMap {
    QHash<QString, QString> merges;      // from (case-folded) -> to (as it should be shown)
    QHash<QString, QString> albumMoves;  // "artist\x1falbum" (both case-folded) -> to
    QHash<QString, QString> songMoves;   // one song, by its path -> the artist it was dragged to (it keeps its album title there)
    bool isEmpty() const { return merges.isEmpty() && albumMoves.isEmpty() && songMoves.isEmpty(); }
    QString resolve(const QString &artist, const QString &album) const;
};

// Groups an album-ordered track list into albums and artists (pure logic, unit-tested).
class Collection {
public:
    void build(const QList<Track> &tracks, const ArtistMap &map = {});
    const QList<Album> &albums() const { return m_albums; }
    const QList<Artist> &artists() const { return m_artists; }

private:
    QList<Album> m_albums;
    QList<Artist> m_artists;
};

class ArtistListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role { NameRole = Qt::UserRole + 1, AlbumCountRole, SongCountRole, ArtRole };
    explicit ArtistListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_items.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return m_items.size(); }
    void setArtists(const QList<Artist> &artists);
signals:
    void countChanged();
private:
    QList<Artist> m_items;
};

class AlbumListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role { TitleRole = Qt::UserRole + 1, ArtistRole, YearRole, ArtRole, SongCountRole };
    explicit AlbumListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_items.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return m_items.size(); }
    void setAlbums(const QList<Album> &albums);
    const Album *at(int row) const { return row >= 0 && row < m_items.size() ? &m_items[row] : nullptr; }
signals:
    void countChanged();
private:
    QList<Album> m_items;
};

} // namespace hop
