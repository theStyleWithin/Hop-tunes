// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "library/Game.h"

#include <QAbstractListModel>
#include <QList>
#include <QVariantList>

namespace hop {

// The shelf's model: every game found, filtered by system and a search word, ordered by title. App fills it (with the user's own titles and covers
// laid over what the scan found); the shelf only shows it.
class GameListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)               // shown (after the filter)
    Q_PROPERTY(int total READ total NOTIFY countChanged)               // all games
    Q_PROPERTY(QVariantList systems READ systems NOTIFY systemsChanged) // [{key, name, color, count}] for the filter chips, steam first
    Q_PROPERTY(QString systemFilter READ systemFilter WRITE setSystemFilter NOTIFY filterChanged)
    Q_PROPERTY(QString textFilter READ textFilter WRITE setTextFilter NOTIFY filterChanged)
    Q_PROPERTY(QVariantList tags READ tags NOTIFY tagsChanged)           // [{name, count}] every tag in use, most used first
    Q_PROPERTY(QString tagFilter READ tagFilter WRITE setTagFilter NOTIFY filterChanged)   // "" = every game
public:
    enum Role {
        GameIdRole = Qt::UserRole + 1,
        TitleRole,        // the user's own title when they gave one
        PathRole,
        SystemRole,       // key
        SystemNameRole,
        SystemColorRole,
        SourceRole,       // "steam" | "rom"
        AppIdRole,
        CoverRole,        // file:// URL of a picture to show, or ""
        CustomCoverRole,  // the cover is the user's own pick
        RenamedRole,      // the title is the user's own
        IconRole,         // file:// URL of an app icon (a game installed on a phone), shown on the drawn cover when there is no cover picture
    };

    struct Entry { Game game; QString title; QString coverUrl; QString iconUrl; bool customCover = false; bool renamed = false;
                   QString tileUrl; double tileZoom = 1.0, tilePanX = 0.0, tilePanY = 0.0;
                   QStringList tags; };   // the person's own tags (shelf filter and search)   // the menu view's own picture for the game (if any) and how its art is framed

    explicit GameListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_shown.size(); }
    int total() const { return m_all.size(); }
    QVariantList systems() const { return m_systems; }
    QString systemFilter() const { return m_system; }
    QString textFilter() const { return m_text; }
    void setSystemFilter(const QString &key);
    void setTextFilter(const QString &text);
    QVariantList tags() const { return m_tags; }
    QString tagFilter() const { return m_tag; }
    void setTagFilter(const QString &tag);

    void setEntries(const QList<Entry> &entries);
    void clear() { setEntries({}); }
    const Entry *entryForPath(const QString &path) const;   // among all, filter or not

    Q_INVOKABLE QVariantList shelfItems() const;   // the shown games as [{path, title, systemName, systemColor, cover}], for the bookshelf display
    Q_INVOKABLE QVariantList allItems() const;     // every game (the filter ignored), same shape as shelfItems(): the arranged menu is laid out over all of them
    static QString gameId(const QString &path);    // a short stable id for a game ("g" + 12 hex digits of its path's hash), the key of the games layout
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE QString titleAt(int row) const;

signals:
    void countChanged();
    void systemsChanged();
    void filterChanged();
    void tagsChanged();

private:
    void refilter();
    void rebuildSystems();
    void rebuildTags();
    bool matches(const Entry &e) const;

    QList<Entry> m_all;
    QList<int> m_shown;        // indexes into m_all
    QVariantList m_systems;
    QString m_system;          // "" = all
    QString m_text;
    QString m_tag;             // "" = all
    QVariantList m_tags;
};

} // namespace hop
