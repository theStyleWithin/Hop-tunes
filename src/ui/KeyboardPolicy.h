// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

class QQuickItem;

namespace hop {

class Gamepad;

// Who shows the on-screen keyboard. On a Steam Deck (and with a controller in hand) two keyboards used to pop up together: the desktop's (KDE's) and
// Steam's. The cause is every text field telling the system "a keyboard is wanted" when it gets focus. This decides, in one place, whether Hop-tunes
// answers that itself:
//   "mine"   Hop-tunes' own keyboard (made for a controller and for touch); text fields do not ask the system for one, so nothing else pops up.
//   "system" leave it to the system (KDE's keyboard, Steam's, a phone's keyboard).
//   "auto"   mine on a Steam Deck or with a controller connected, the system's otherwise. A phone always uses the system's.
// A physical keyboard is never affected: typing with one works in every mode. (Input methods for composed text, such as Japanese, need "system".)
class KeyboardPolicy : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(bool useOwn READ useOwn NOTIFY useOwnChanged)
    Q_PROPERTY(bool deck READ deck CONSTANT)                       // a Steam Deck (or Gaming Mode) was recognised
public:
    explicit KeyboardPolicy(QObject *parent = nullptr);

    QString mode() const { return m_mode; }
    void setMode(const QString &m);                                // "auto" | "mine" | "system" (anything else is "auto")
    bool useOwn() const;
    bool deck() const { return m_deck; }
    void setGamepad(Gamepad *g);
    void setDeckForTest(bool deck);

    // Every text field calls this once (EditMenu.qml): the system keyboard flag follows the policy from then on.
    Q_INVOKABLE void attach(QQuickItem *field);
    // Ask for Hop-tunes' keyboard on this field (a tap with a finger, the A button); does nothing when the system's keyboard is the one in use.
    Q_INVOKABLE void show(QQuickItem *field);
    Q_INVOKABLE bool wantsOwnFor(QQuickItem *field) const;

    static bool detectDeck();

signals:
    void modeChanged();
    void useOwnChanged();
    void showRequested(QQuickItem *field);

private:
    void reapply();
    QString m_mode = QStringLiteral("auto");
    bool m_deck = false;
    bool m_lastOwn = false;
    QPointer<Gamepad> m_pad;
    QList<QPointer<QQuickItem>> m_fields;
};

} // namespace hop
