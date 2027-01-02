// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <QQuickItem>
class QQuickWindow;

namespace hop {

class Gamepad;

// Moves around Hop-tunes with a game controller: the d-pad or stick moves the focus to the nearest control in that direction (and scrolls when there
// is none), A presses what has the focus (on a text field it asks for the keyboard), B steps back, LB/RB switch the main tab, start and the other
// buttons are passed on as signals. It only reacts while the Hop-tunes window is the active one (a game started from here keeps its controller to
// itself) and never while a game on screen is listening or the on-screen keyboard has the controller.
class PadNav : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool captured READ captured WRITE setCaptured NOTIFY capturedChanged)   // the on-screen keyboard (or something else) handles the controller now
    Q_PROPERTY(QQuickItem *scope READ scope WRITE setScope NOTIFY scopeChanged)         // a full-screen layer (big picture's home): only what is inside it can be reached
    Q_PROPERTY(QString lastInput READ lastInput NOTIFY lastInputChanged)                // "pad" | "mouse" | "key" | "touch"
public:
    explicit PadNav(QObject *parent = nullptr);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    bool captured() const { return m_captured; }
    void setCaptured(bool on);
    QQuickItem *scope() const { return m_scope; }
    void setScope(QQuickItem *s);
    QString lastInput() const { return m_lastInput; }
    void setGamepad(Gamepad *g);
    void setRequireActive(bool on) { m_requireActive = on; }     // tests (an offscreen window is never "active")

    // One controller action ("up" "down" "left" "right" "a" "b" "x" "y" "lb" "rb" "start" "back"); true when it did something.
    Q_INVOKABLE bool handle(const QString &action);

    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void enabledChanged();
    void capturedChanged();
    void lastInputChanged();
    void scopeChanged();
    void editRequested(QQuickItem *field);     // A on a text field: show the keyboard for it
    void backRequested();                      // B, and nothing handled Escape
    void shoulder(int direction);              // LB (-1) and RB (+1)
    void button(const QString &name);          // start, back, x, y

private:
    QQuickWindow *window() const;
    bool move(QQuickWindow *w, const QString &dir);
    bool sendKey(QQuickWindow *w, int key);
    bool sendKeyTo(QQuickItem *item, int key);
    bool focusFirst(QQuickWindow *w);
    bool scrollFor(QQuickItem *from, const QString &dir);
    static void reveal(QQuickItem *item);
    void setLastInput(const QString &v);
    void apply();

    bool m_enabled = true, m_captured = false, m_requireActive = true, m_synth = false;
    QString m_lastInput = QStringLiteral("mouse");
    QPointer<Gamepad> m_pad;
    QPointer<QQuickItem> m_last, m_scope;
    QQuickItem *rootFor(QQuickWindow *w) const;
};

} // namespace hop
