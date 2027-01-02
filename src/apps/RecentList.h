// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace hop {

// "Lately opened" lists the apps keep in the profile for quickplay's tabs: newest first, each thing once, a few dozen at most.
// Stored text only (names, titles, ids): nothing here is ever sent anywhere.
namespace RecentList {
constexpr int kMax = 40;

inline QString text(const QVariant &v, int limit = 200) { return v.toString().simplified().left(limit); }

// puts `entry` first (an older entry with the same `key` goes); `fields` are the text fields kept; "at" is stamped now
inline void note(QVariantList &list, const QVariantMap &entry, const QString &key, const QStringList &fields)
{
    const QString id = text(entry.value(key));
    if (id.isEmpty()) return;
    for (int i = 0; i < list.size(); ++i) if (list[i].toMap().value(key).toString() == id) { list.removeAt(i); break; }
    QVariantMap m;
    for (const QString &f : fields) m.insert(f, text(entry.value(f)));
    m.insert(key, id);
    m.insert(QStringLiteral("at"), qint64(QDateTime::currentSecsSinceEpoch()));
    list.prepend(m);
    while (list.size() > kMax) list.removeLast();
}

inline QJsonArray toJson(const QVariantList &list, const QStringList &fields)
{
    QJsonArray a;
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        QJsonObject o{{QStringLiteral("at"), double(m.value(QStringLiteral("at")).toLongLong())}};
        for (const QString &f : fields) o.insert(f, m.value(f).toString());
        a.append(o);
    }
    return a;
}

// anything not well formed is left out
inline QVariantList fromJson(const QJsonValue &v, const QString &key, const QStringList &fields)
{
    QVariantList list;
    for (const QJsonValue &x : v.toArray()) {
        if (list.size() >= kMax) break;
        const QJsonObject o = x.toObject();
        if (text(o.value(key).toString()).isEmpty()) continue;
        QVariantMap m;
        for (const QString &f : fields) m.insert(f, text(o.value(f).toString()));
        m.insert(QStringLiteral("at"), qint64(o.value(QStringLiteral("at")).toDouble()));
        list.append(m);
    }
    return list;
}
} // namespace RecentList

} // namespace hop
