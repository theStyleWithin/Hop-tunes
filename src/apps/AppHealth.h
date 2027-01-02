// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "net/AppNet.h"

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QVariantList>

namespace hop {

// The three health lights above the apps grid: Internet Archive, Kick, DeviantArt (in that order), so a person can see which sites are up
// before choosing an app. Each light is one tiny question to the app's own public site (nothing of the person's is sent), asked only while
// the apps screen is on show and only for an app the person has allowed to use the internet: an app that is not allowed shows a grey
// "internet is off" light and is never asked. States: "good", "slow", "down", "unknown" (allowed, no answer yet) and "off" (not allowed).
class AppHealth : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)       // [{id, name, state, text}] in the order above
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
public:
    explicit AppHealth(AppNet *net, QObject *parent = nullptr);

    QVariantList items() const;
    bool watching() const { return m_watching; }
    void setWatching(bool on);
    Q_INVOKABLE void refresh();                  // ask again now (rate limited to once every few seconds)
    QString stateOf(const QString &app) const;

    void setIntervalMs(int ms) { m_intervalMs = ms; }      // tests
    static int classify(const NetReply &r, qint64 ms);     // 0 fine, 1 slow or refusing for now, 2 nothing came back / the site itself failed
    static QString stateFrom(const QList<int> &last);      // "" until there is an answer; "down" only after three failures in a row

signals:
    void changed();
    void watchingChanged();

private:
    struct Entry { QString id, name, url; QList<int> last; bool pending = false; quint64 gen = 0; };
    Entry *entry(const QString &app);
    void probe(Entry &e);
    void schedule();
    void tick();

    AppNet *m_net;
    QList<Entry> m_entries;
    QTimer m_timer;
    QElapsedTimer m_lastAsk;
    bool m_watching = false;
    int m_intervalMs = 60000;
};

}  // namespace hop
