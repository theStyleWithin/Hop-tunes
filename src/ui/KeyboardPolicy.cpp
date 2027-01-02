// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "ui/KeyboardPolicy.h"

#include "game/Gamepad.h"

#include <QFile>
#include <QGuiApplication>
#include <QInputMethod>
#include <QQuickItem>

namespace hop {

KeyboardPolicy::KeyboardPolicy(QObject *parent) : QObject(parent), m_deck(detectDeck()) { m_lastOwn = useOwn(); }

bool KeyboardPolicy::detectDeck()
{
#ifdef Q_OS_LINUX
    if (qEnvironmentVariable("SteamDeck") == QLatin1String("1")) return true;
    if (qEnvironmentVariableIsSet("GAMESCOPE_WAYLAND_DISPLAY")) return true;
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").compare(QLatin1String("gamescope"), Qt::CaseInsensitive) == 0) return true;
    QFile f(QStringLiteral("/etc/os-release"));
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray all = f.readAll().toLower();
        if (all.contains("\nid=steamos") || all.startsWith("id=steamos")) return true;
    }
#endif
    return false;
}

void KeyboardPolicy::setDeckForTest(bool deck) { m_deck = deck; reapply(); }

void KeyboardPolicy::setMode(const QString &m)
{
    const QString v = (m == QLatin1String("mine") || m == QLatin1String("system")) ? m : QStringLiteral("auto");
    if (v == m_mode) return;
    m_mode = v;
    emit modeChanged();
    reapply();
}

void KeyboardPolicy::setGamepad(Gamepad *g)
{
    m_pad = g;
    if (g) connect(g, &Gamepad::connectedChanged, this, &KeyboardPolicy::reapply);
}

bool KeyboardPolicy::useOwn() const
{
#ifdef Q_OS_ANDROID
    return false;                                                  // a phone's own keyboard is the right one
#else
    if (m_mode == QLatin1String("mine")) return true;
    if (m_mode == QLatin1String("system")) return false;
    return m_deck || (m_pad && m_pad->connected());
#endif
}

void KeyboardPolicy::reapply()
{
    const bool own = useOwn();
    for (auto it = m_fields.begin(); it != m_fields.end();) {
        if (!*it) { it = m_fields.erase(it); continue; }
        (*it)->setFlag(QQuickItem::ItemAcceptsInputMethod, !own);   // (off: the field never asks the system for a keyboard)
        ++it;
    }
    if (own != m_lastOwn) {
        m_lastOwn = own;
        if (QGuiApplication::inputMethod()) {
            if (own) QGuiApplication::inputMethod()->hide();           // one that is already up goes away
            QGuiApplication::inputMethod()->update(Qt::ImEnabled);
        }
        emit useOwnChanged();
    }
}

void KeyboardPolicy::attach(QQuickItem *field)
{
    if (!field) return;
    for (const auto &f : std::as_const(m_fields)) if (f == field) return;
    m_fields.append(field);
    field->setFlag(QQuickItem::ItemAcceptsInputMethod, !useOwn());
}

bool KeyboardPolicy::wantsOwnFor(QQuickItem *field) const { return field && useOwn(); }

void KeyboardPolicy::show(QQuickItem *field)
{
    if (!field || !useOwn()) return;
    if (QGuiApplication::inputMethod()) QGuiApplication::inputMethod()->hide();
    emit showRequested(field);
}

} // namespace hop
