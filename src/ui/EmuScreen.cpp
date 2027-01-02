// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "ui/EmuScreen.h"

#include "emu/EmuSession.h"

#include <QPainter>
#include <QtQml>

namespace hop {

EmuScreen::EmuScreen(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
    setOpaquePainting(true);
}

QObject *EmuScreen::session() const { return m_session; }

void EmuScreen::setSession(QObject *o)
{
    auto *s = qobject_cast<EmuSession *>(o);
    if (s == m_session) return;
    if (m_session) disconnect(m_session, nullptr, this, nullptr);
    m_session = s;
    if (m_session) connect(m_session, &EmuSession::frameReady, this, [this] { m_frame = m_session->frame(); update(); });
    emit sessionChanged();
}

void EmuScreen::paint(QPainter *p)
{
    p->fillRect(boundingRect(), Qt::black);
    if (m_frame.isNull()) return;
    const QSizeF box = size();
    const double scale = qMin(box.width() / m_frame.width(), box.height() / m_frame.height());
    if (scale <= 0) return;
    const QSizeF shown(m_frame.width() * scale, m_frame.height() * scale);
    const QRectF target((box.width() - shown.width()) / 2, (box.height() - shown.height()) / 2, shown.width(), shown.height());
    p->setRenderHint(QPainter::SmoothPixmapTransform, m_smooth);
    p->drawImage(target, m_frame);
}

void registerEmuQmlTypes() { qmlRegisterType<EmuScreen>("HopTunes.Emu", 1, 0, "EmuScreen"); }

} // namespace hop
