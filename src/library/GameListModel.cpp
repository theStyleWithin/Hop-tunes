// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "library/GameListModel.h"

#include <QCryptographicHash>
#include <QMap>
#include <QVariantMap>

#include <algorithm>

namespace hop {

GameListModel::GameListModel(QObject *parent) : QAbstractListModel(parent) {}

int GameListModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_shown.size()); }

QHash<int, QByteArray> GameListModel::roleNames() const
{
    return {{GameIdRole, "gameId"}, {TitleRole, "title"}, {PathRole, "path"}, {SystemRole, "system"}, {SystemNameRole, "systemName"},
            {SystemColorRole, "systemColor"}, {SourceRole, "source"}, {AppIdRole, "appId"}, {CoverRole, "cover"},
            {CustomCoverRole, "customCover"}, {RenamedRole, "renamed"}, {IconRole, "icon"}};
}

QVariant GameListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_shown.size()) return {};
    const Entry &e = m_all.at(m_shown.at(index.row()));
    switch (role) {
    case GameIdRole:      return e.game.id;
    case TitleRole:       return e.title;
    case PathRole:        return e.game.path;
    case SystemRole:      return e.game.system;
    case SystemNameRole:  return gameSystemName(e.game.system);
    case SystemColorRole: return gameSystemColor(e.game.system);
    case SourceRole:      return e.game.source;
    case AppIdRole:       return e.game.appId;
    case CoverRole:       return e.coverUrl;
    case CustomCoverRole: return e.customCover;
    case RenamedRole:     return e.renamed;
    case IconRole:        return e.iconUrl;
    }
    return {};
}

bool GameListModel::matches(const Entry &e) const
{
    if (!m_system.isEmpty() && e.game.system != m_system) return false;
    if (!m_tag.isEmpty() && !e.tags.contains(m_tag, Qt::CaseInsensitive)) return false;
    if (m_text.isEmpty() || e.title.contains(m_text, Qt::CaseInsensitive)) return true;
    for (const QString &t : e.tags) if (t.contains(m_text, Qt::CaseInsensitive)) return true;   // a word also finds the tags
    return false;
}

void GameListModel::setEntries(const QList<Entry> &entries)
{
    beginResetModel();
    m_all = entries;
    std::stable_sort(m_all.begin(), m_all.end(), [](const Entry &a, const Entry &b) {
        return QString::compare(a.title, b.title, Qt::CaseInsensitive) < 0;
    });
    m_shown.clear();
    rebuildSystems();
    rebuildTags();
    if (!m_system.isEmpty()) {
        bool present = false;
        for (const Entry &e : m_all) if (e.game.system == m_system) { present = true; break; }
        if (!present) { m_system.clear(); emit filterChanged(); }      // the chosen system has no games any more
    }
    for (int i = 0; i < m_all.size(); ++i) {
        const Entry &e = m_all.at(i);
        if (!matches(e)) continue;
        m_shown.append(i);
    }
    endResetModel();
    emit countChanged();
    emit systemsChanged();
}

void GameListModel::refilter()
{
    beginResetModel();
    m_shown.clear();
    for (int i = 0; i < m_all.size(); ++i) {
        const Entry &e = m_all.at(i);
        if (!matches(e)) continue;
        m_shown.append(i);
    }
    endResetModel();
    emit countChanged();
}

void GameListModel::rebuildSystems()
{
    QMap<QString, int> counts;
    for (const Entry &e : m_all) counts[e.game.system]++;
    QVariantList out;
    auto add = [&](const QString &key) {
        QVariantMap m;
        m.insert(QStringLiteral("key"), key);
        m.insert(QStringLiteral("name"), gameSystemName(key));
        m.insert(QStringLiteral("color"), gameSystemColor(key));
        m.insert(QStringLiteral("count"), counts.value(key));
        out.append(m);
    };
    if (counts.contains(QStringLiteral("pc"))) add(QStringLiteral("pc"));
    QStringList keys = counts.keys();
    keys.removeAll(QStringLiteral("pc"));
    std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) {
        return QString::compare(gameSystemName(a), gameSystemName(b), Qt::CaseInsensitive) < 0;
    });
    for (const QString &k : keys) add(k);
    m_systems = out;
}

void GameListModel::setSystemFilter(const QString &key)
{
    if (key == m_system) return;
    m_system = key;
    refilter();
    emit filterChanged();
}

void GameListModel::setTextFilter(const QString &text)
{
    const QString t = text.trimmed();
    if (t == m_text) return;
    m_text = t;
    refilter();
    emit filterChanged();
}

void GameListModel::setTagFilter(const QString &tag)
{
    const QString t = tag.trimmed();
    if (t == m_tag) return;
    m_tag = t;
    refilter();
    emit filterChanged();
}

void GameListModel::rebuildTags()
{
    QMap<QString, int> counts;          // by lower case, shown as first written
    QMap<QString, QString> shown;
    for (const Entry &e : m_all)
        for (const QString &t : e.tags) { counts[t.toLower()]++; shown.insert(t.toLower(), t); }
    QList<QPair<int, QString>> order;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) order.append({it.value(), shown.value(it.key())});
    std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first != b.first ? a.first > b.first : a.second.toLower() < b.second.toLower(); });
    QVariantList out;
    for (const auto &o : order) out.append(QVariantMap{{QStringLiteral("name"), o.second}, {QStringLiteral("count"), o.first}});
    if (out == m_tags) return;
    m_tags = out;
    if (!m_tag.isEmpty() && !counts.contains(m_tag.toLower())) m_tag.clear();   // the last game with that tag lost it: back to everything
    emit tagsChanged();
}

const GameListModel::Entry *GameListModel::entryForPath(const QString &path) const
{
    for (const Entry &e : m_all) if (e.game.path == path) return &e;
    return nullptr;
}

namespace {
QVariantMap shelfItem(const GameListModel::Entry &e)
{
    return QVariantMap{{QStringLiteral("id"), GameListModel::gameId(e.game.path)},
                       {QStringLiteral("path"), e.game.path}, {QStringLiteral("title"), e.title},
                       {QStringLiteral("systemName"), gameSystemName(e.game.system)}, {QStringLiteral("systemColor"), gameSystemColor(e.game.system)},
                       {QStringLiteral("cover"), e.coverUrl}, {QStringLiteral("icon"), e.iconUrl},
                       {QStringLiteral("tile"), e.tileUrl}, {QStringLiteral("zoom"), e.tileZoom},
                       {QStringLiteral("panX"), e.tilePanX}, {QStringLiteral("panY"), e.tilePanY}};
}
}

QString GameListModel::gameId(const QString &path)
{
    return QLatin1Char('g') + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
}

QVariantList GameListModel::shelfItems() const
{
    QVariantList out;
    out.reserve(m_shown.size());
    for (const int i : m_shown) out.append(shelfItem(m_all.at(i)));
    return out;
}

QVariantList GameListModel::allItems() const
{
    QVariantList out;
    out.reserve(m_all.size());
    for (const Entry &e : m_all) out.append(shelfItem(e));
    return out;
}

QString GameListModel::pathAt(int row) const { return (row >= 0 && row < m_shown.size()) ? m_all.at(m_shown.at(row)).game.path : QString(); }
QString GameListModel::titleAt(int row) const { return (row >= 0 && row < m_shown.size()) ? m_all.at(m_shown.at(row)).title : QString(); }

} // namespace hop
