// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "ui/PadNav.h"

#include "game/Gamepad.h"

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtMath>

#include <algorithm>

namespace hop {

namespace {

bool isTextInput(const QQuickItem *it)
{
    for (const QMetaObject *m = it ? it->metaObject() : nullptr; m; m = m->superClass()) {
        const QByteArray n(m->className());
        if (n == "QQuickTextInput" || n == "QQuickTextEdit") return true;
    }
    return false;
}

// a scrolling area (Flickable, ListView, GridView...): found by its properties (its class is private to Qt Quick)
bool isFlick(const QQuickItem *it)
{
    return it->property("contentY").isValid() && it->property("contentHeight").isValid() && it->property("contentItem").isValid();
}

bool realVisible(const QQuickItem *it)
{
    for (const QQuickItem *p = it; p; p = p->parentItem())
        if (!p->isVisible() || p->opacity() < 0.02) return false;
    return true;
}

// the part of the item that can be seen: inside the window and inside every clipping parent (a scrolled list's edge)
bool onScreen(QQuickItem *it, QQuickWindow *w, QRectF *sceneOut)
{
    const QRectF scene = it->mapRectToScene(QRectF(0, 0, it->width(), it->height()));
    QRectF seen = scene.intersected(QRectF(0, 0, w->width(), w->height()));
    for (QQuickItem *p = it->parentItem(); p && !seen.isEmpty(); p = p->parentItem()) {
        if (!p->clip()) continue;
        seen = seen.intersected(p->mapRectToScene(QRectF(0, 0, p->width(), p->height())));
    }
    if (seen.width() < 4 || seen.height() < 4) return false;
    if (sceneOut) *sceneOut = scene;
    return true;
}

QQuickItem *openPopupRoot(QQuickWindow *w)
{
    // a popup that is open (a menu, a dialog) holds the controller: only what is inside it can be reached
    QQuickItem *found = nullptr;
    const auto top = w->contentItem()->childItems();
    for (QQuickItem *c : top) {
        if (QByteArray(c->metaObject()->className()).contains("Overlay")) {
            for (QQuickItem *p : c->childItems()) if (p->isVisible() && p->width() > 0) found = p;
        }
    }
    return found;
}

void collect(QQuickItem *root, QQuickWindow *w, QList<QQuickItem *> &out)
{
    if (!root->isVisible() || root->opacity() < 0.02) return;
    if (root->isEnabled() && root->activeFocusOnTab() && root->width() > 1 && root->height() > 1 && realVisible(root) && onScreen(root, w, nullptr)) out << root;
    for (QQuickItem *c : root->childItems()) collect(c, w, out);
}

} // namespace

PadNav::PadNav(QObject *parent) : QObject(parent)
{
    if (qApp) qApp->installEventFilter(this);
}

void PadNav::setEnabled(bool on)
{
    if (on == m_enabled) return;
    m_enabled = on;
    apply();
    emit enabledChanged();
}

void PadNav::setScope(QQuickItem *s)
{
    if (s == m_scope.data()) return;
    m_scope = s;
    m_last = nullptr;
    emit scopeChanged();
}

QQuickItem *PadNav::rootFor(QQuickWindow *w) const
{
    if (QQuickItem *p = openPopupRoot(w)) return p;
    if (m_scope && m_scope->isVisible()) return m_scope;
    return w->contentItem();
}

void PadNav::setCaptured(bool on)
{
    if (on == m_captured) return;
    m_captured = on;
    emit capturedChanged();
}

void PadNav::setGamepad(Gamepad *g)
{
    m_pad = g;
    if (g) connect(g, &Gamepad::pressed, this, [this](const QString &a) { handle(a); });
    apply();
}

void PadNav::apply()
{
#ifndef Q_OS_ANDROID
    if (m_pad) m_pad->setNavigation(m_enabled);
#endif
}

void PadNav::setLastInput(const QString &v)
{
    if (v == m_lastInput) return;
    m_lastInput = v;
    emit lastInputChanged();
}

bool PadNav::eventFilter(QObject *, QEvent *e)
{
    if (m_synth) return false;
    switch (e->type()) {
    case QEvent::MouseMove: case QEvent::MouseButtonPress: setLastInput(QStringLiteral("mouse")); break;
    case QEvent::KeyPress: setLastInput(QStringLiteral("key")); break;
    case QEvent::TouchBegin: setLastInput(QStringLiteral("touch")); break;
    default: break;
    }
    return false;
}

QQuickWindow *PadNav::window() const
{
    QQuickWindow *best = nullptr;
    for (QWindow *w : QGuiApplication::allWindows()) {
        auto *q = qobject_cast<QQuickWindow *>(w);
        if (!q || !q->isVisible() || q->contentItem()->childItems().isEmpty()) continue;
        if (q->isActive()) return q;
        if (!best) best = q;
    }
    return best;
}

bool PadNav::sendKey(QQuickWindow *w, int key)
{
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    press.setAccepted(false);
    m_synth = true;
    QCoreApplication::sendEvent(w, &press);
    const bool handled = press.isAccepted();
    QCoreApplication::sendEvent(w, &release);
    m_synth = false;
    return handled;
}

// only the control that has the focus gets the arrow (a slider, a list that moves its own selection): a parent that scrolls pages must not swallow it
bool PadNav::sendKeyTo(QQuickItem *item, int key)
{
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    press.setAccepted(false);
    m_synth = true;
    QCoreApplication::sendEvent(item, &press);
    const bool handled = press.isAccepted();
    QCoreApplication::sendEvent(item, &release);
    m_synth = false;
    return handled;
}

void PadNav::reveal(QQuickItem *item)
{
    for (QQuickItem *p = item->parentItem(); p; p = p->parentItem()) {
        if (!isFlick(p)) continue;
        auto *content = p->property("contentItem").value<QQuickItem *>();
        if (!content) continue;
        const QRectF r = item->mapRectToItem(content, QRectF(0, 0, item->width(), item->height()));
        const qreal oy = p->property("originY").toReal(), ox = p->property("originX").toReal();
        qreal y = p->property("contentY").toReal(), x = p->property("contentX").toReal();
        const qreal margin = 24;
        if (r.top() - margin < y) y = r.top() - margin;
        else if (r.bottom() + margin > y + p->height()) y = r.bottom() + margin - p->height();
        if (r.left() - margin < x) x = r.left() - margin;
        else if (r.right() + margin > x + p->width()) x = r.right() + margin - p->width();
        const qreal maxY = qMax<qreal>(oy, p->property("contentHeight").toReal() - p->height() + oy);
        const qreal maxX = qMax<qreal>(ox, p->property("contentWidth").toReal() - p->width() + ox);
        p->setProperty("contentY", qBound<qreal>(oy, y, maxY));
        p->setProperty("contentX", qBound<qreal>(ox, x, maxX));
    }
}

bool PadNav::scrollFor(QQuickItem *from, const QString &dir)
{
    for (QQuickItem *p = from; p; p = p->parentItem()) {
        if (!isFlick(p)) continue;
        const bool vertical = dir == QLatin1String("up") || dir == QLatin1String("down");
        const qreal sign = (dir == QLatin1String("up") || dir == QLatin1String("left")) ? -1 : 1;
        const char *prop = vertical ? "contentY" : "contentX";
        const qreal origin = p->property(vertical ? "originY" : "originX").toReal();
        const qreal extent = p->property(vertical ? "contentHeight" : "contentWidth").toReal() - (vertical ? p->height() : p->width()) + origin;
        if (extent <= origin) continue;
        const qreal now = p->property(prop).toReal();
        const qreal to = qBound<qreal>(origin, now + sign * (vertical ? p->height() : p->width()) * 0.6, extent);
        if (qAbs(to - now) < 1) continue;
        p->setProperty(prop, to);
        return true;
    }
    return false;
}

bool PadNav::focusFirst(QQuickWindow *w)
{
    if (m_last && m_last->isVisible() && m_last->isEnabled() && onScreen(m_last, w, nullptr)) {
        m_last->forceActiveFocus(Qt::TabFocusReason);
        return true;
    }
    QList<QQuickItem *> items;
    collect(rootFor(w), w, items);
    if (items.isEmpty()) return false;
    QRectF best;
    QQuickItem *pick = nullptr;
    for (QQuickItem *it : std::as_const(items)) {
        QRectF r;
        onScreen(it, w, &r);
        if (!pick || r.top() < best.top() - 8 || (qAbs(r.top() - best.top()) <= 8 && r.left() < best.left())) { pick = it; best = r; }
    }
    pick->forceActiveFocus(Qt::TabFocusReason);
    reveal(pick);
    m_last = pick;
    return true;
}

bool PadNav::move(QQuickWindow *w, const QString &dir)
{
    QQuickItem *cur = w->activeFocusItem();
    QList<QQuickItem *> items;
    collect(rootFor(w), w, items);
    // a control that handles the arrow itself (a slider, a list that moves its own selection, a text cursor) gets the key first
    if (cur && cur != w->contentItem() && (cur->isEnabled())) {
        const int key = dir == QLatin1String("up") ? Qt::Key_Up : dir == QLatin1String("down") ? Qt::Key_Down : dir == QLatin1String("left") ? Qt::Key_Left : Qt::Key_Right;
        const bool textField = isTextInput(cur);
        if (!textField && sendKeyTo(cur, key)) return true;
    }
    const bool curOk = cur && cur != w->contentItem() && items.contains(cur);
    if (!curOk) return focusFirst(w);
    QRectF cr;
    onScreen(cur, w, &cr);
    const QPointF cc = cr.center();
    QQuickItem *best = nullptr;
    qreal bestScore = 1e18;
    for (QQuickItem *it : std::as_const(items)) {
        if (it == cur) continue;
        QRectF r;
        onScreen(it, w, &r);
        const QPointF c = r.center();
        qreal primary = 0, secondary = 0;
        if (dir == QLatin1String("right")) { primary = r.left() - cr.right(); secondary = c.y() - cc.y(); if (c.x() <= cc.x()) continue; }
        else if (dir == QLatin1String("left")) { primary = cr.left() - r.right(); secondary = c.y() - cc.y(); if (c.x() >= cc.x()) continue; }
        else if (dir == QLatin1String("down")) { primary = r.top() - cr.bottom(); secondary = c.x() - cc.x(); if (c.y() <= cc.y()) continue; }
        else { primary = cr.top() - r.bottom(); secondary = c.x() - cc.x(); if (c.y() >= cc.y()) continue; }
        primary = qMax<qreal>(primary, 0);                       // overlapping neighbours count as touching
        const qreal along = (dir == QLatin1String("left") || dir == QLatin1String("right")) ? qAbs(c.x() - cc.x()) : qAbs(c.y() - cc.y());
        if (qAbs(secondary) > along * 2.5 + 40) continue;        // not roughly in that direction
        const qreal score = primary + qAbs(secondary) * 2.5 + along * 0.1;
        if (score < bestScore) { bestScore = score; best = it; }
    }
    if (!best) return scrollFor(cur, dir);
    best->forceActiveFocus(Qt::TabFocusReason);
    reveal(best);
    m_last = best;
    return true;
}

bool PadNav::handle(const QString &action)
{
    if (!m_enabled || m_captured) return false;
    if (m_pad && m_pad->gameActive()) return false;
    QQuickWindow *w = window();
    if (!w) return false;
    if (m_requireActive && !w->isActive()) return false;
    setLastInput(QStringLiteral("pad"));
    if (QQuickItem *f = w->activeFocusItem(); f && f != w->contentItem() && !realVisible(f)) w->contentItem()->forceActiveFocus();   // what had the focus is gone from the screen
    if (action == QLatin1String("up") || action == QLatin1String("down") || action == QLatin1String("left") || action == QLatin1String("right"))
        return move(w, action);
    if (action == QLatin1String("a")) {
        QQuickItem *cur = w->activeFocusItem();
        if (!cur || cur == w->contentItem()) return focusFirst(w);
        if (isTextInput(cur)) { emit editRequested(cur); return true; }
        if (sendKey(w, Qt::Key_Return)) return true;
        return sendKey(w, Qt::Key_Space);
    }
    if (action == QLatin1String("b")) {
        if (sendKey(w, Qt::Key_Escape)) return true;
        emit backRequested();
        return true;
    }
    if (action == QLatin1String("lb")) { emit shoulder(-1); return true; }
    if (action == QLatin1String("rb")) { emit shoulder(1); return true; }
    if (action == QLatin1String("start") || action == QLatin1String("back") || action == QLatin1String("x") || action == QLatin1String("y")) { emit button(action); return true; }
    return false;
}

} // namespace hop
