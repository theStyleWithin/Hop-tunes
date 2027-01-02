// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "net/AppNet.h"

#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace hop {

// The Lunduke news app: read the headlines of news.lunduke.com (its public RSS feed) and the articles themselves, through the gateway (net/AppNet),
// only while the app is open and only after the person allowed it. No account, no cookies, nothing to register, no pictures. Unofficial: Hop-tunes is
// not made or endorsed by Lunduke or his site; the articles are his, they are shown here and never saved.
// What the person keeps stays in their profile on this device and is never sent anywhere: articles saved for later, favourites, which articles are
// read, and the categories they hide. (Saved and favourite articles keep their title and address so they can be listed without the internet.)
class LundukeClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool isOpen READ isOpen NOTIFY openChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY viewChanged)                 // "all" | "unread" | "saved" | "favourites"
    Q_PROPERTY(QVariantList articles READ articles NOTIFY articlesChanged)              // what this view shows: {id, title, link, published, categories, summary, saved, favourite, read}
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY articlesChanged)                 // how many stories of the feed your hidden categories keep out of this view
    Q_PROPERTY(QVariantList categories READ categories NOTIFY articlesChanged)          // [{name, count, hidden}]: what the feed has, and what you hid
    Q_PROPERTY(QStringList hiddenCategories READ hiddenCategories NOTIFY listsChanged)
    Q_PROPERTY(QVariantMap article READ article NOTIFY articleChanged)                  // the opened article: {} when none; paragraphs: [{kind: "h"|"p"|"li", text}]
    Q_PROPERTY(bool articleLoading READ articleLoading NOTIFY articleChanged)
    Q_PROPERTY(QString articleError READ articleError NOTIFY articleChanged)
    Q_PROPERTY(int savedCount READ savedCount NOTIFY listsChanged)
    Q_PROPERTY(int favouriteCount READ favouriteCount NOTIFY listsChanged)
    Q_PROPERTY(int unreadCount READ unreadCount NOTIFY articlesChanged)
    Q_PROPERTY(bool readAloud READ readAloud WRITE setReadAloud NOTIFY listsChanged)    // the person's switch for the read-aloud button (off at the start)
public:
    static constexpr const char *kApp = "lunduke";
    static constexpr int kMaxKept = 500, kMaxRead = 3000, kMaxFeed = 200, kMaxHiddenCategories = 100;

    struct Article {
        QString id, title, link, summary;
        QStringList categories;
        qint64 published = 0;       // seconds since 1970, 0 when the feed gave no usable date
    };
    // the feed's items, newest first as the feed gives them; only articles whose address is on news.lunduke.com itself
    static QVector<Article> parseFeed(const QByteArray &xml);
    // the readable part of an article page: headings, paragraphs and list items of the story, as plain text ({} kinds are "h", "p", "li")
    static QVariantList parseArticle(const QByteArray &html);
    static bool validLink(const QString &link);
    static qint64 parseDate(const QString &text);        // a feed date as seconds since 1970, 0 when it is not one
    static QString plainText(const QString &html);         // tags removed, entities decoded, spaces tidied

    explicit LundukeClient(AppNet *net, QObject *parent = nullptr);

    bool isOpen() const { return m_open; }
    bool loading() const { return m_loading; }
    QString message() const { return m_message; }
    QString view() const { return m_view; }
    void setView(const QString &v);
    QVariantList articles() const { return m_shown; }
    int hiddenCount() const { return m_hiddenCount; }
    QVariantList categories() const { return m_categoryList; }
    QStringList hiddenCategories() const { return m_hiddenCategories; }
    QVariantMap article() const { return m_article; }
    bool articleLoading() const { return m_articleLoading; }
    QString articleError() const { return m_articleError; }
    int savedCount() const { return m_saved.size(); }
    int favouriteCount() const { return m_favs.size(); }
    int unreadCount() const;
    bool readAloud() const { return m_readAloud; }
    void setReadAloud(bool on);

    Q_INVOKABLE void open();                                  // connects (the permission was given) and loads the headlines
    Q_INVOKABLE void close();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openArticle(const QString &id);          // fetches the page; the article counts as read once it is opened
    Q_INVOKABLE void closeArticle();
    Q_INVOKABLE QString articleText() const;                  // the opened article as plain text, for the read-aloud button
    Q_INVOKABLE void toggleSaved(const QString &id);          // bookmark: keep for later
    Q_INVOKABLE void toggleFavourite(const QString &id);
    Q_INVOKABLE void setRead(const QString &id, bool read);
    Q_INVOKABLE void markAllRead();                           // every story of the feed that this view shows
    Q_INVOKABLE void hideCategory(const QString &name);
    Q_INVOKABLE void showCategory(const QString &name);
    Q_INVOKABLE bool isRead(const QString &id) const { return m_read.contains(id); }
    Q_INVOKABLE bool isSaved(const QString &id) const;
    Q_INVOKABLE bool isFavourite(const QString &id) const;

    QJsonObject listsJson() const;
    void setListsJson(const QJsonObject &o);                  // (an empty object for a guest)

signals:
    void openChanged();
    void changed();
    void viewChanged();
    void articlesChanged();
    void articleChanged();
    void listsChanged();
    void listsEdited();                                       // something worth saving in the profile changed

private:
    static QString clean(const QString &s, int max = 300);
    void setMessage(const QString &m);
    void rebuild();
    QVariantMap entry(const Article &a) const;
    const Article *find(const QString &id) const;
    QVariantMap stored(const QString &id) const;              // a saved or favourite article by id ({} when neither)
    bool hiddenByCategory(const Article &a) const;
    static bool toggleIn(QVariantList &list, const QVariantMap &item);
    static QVariantMap keep(const QVariantMap &m);

    AppNet *m_net;
    bool m_open = false, m_loading = false, m_articleLoading = false, m_readAloud = false;
    quint64 m_gen = 0, m_articleGen = 0;
    QString m_message, m_view = QStringLiteral("all"), m_articleError;
    QVector<Article> m_feed;
    QVariantList m_shown, m_categoryList, m_saved, m_favs;
    QStringList m_read, m_hiddenCategories;
    int m_hiddenCount = 0;
    QVariantMap m_article;
};

} // namespace hop
