// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>

namespace hop {

class EmuSession;

// The picture of the running emulator game: draws the newest frame, as large as fits, keeping the shape of the game's screen.
class EmuScreen : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(bool smooth READ smooth WRITE setSmooth NOTIFY smoothChanged)      // soften the pixels (off: sharp pixels, the way the console shows them)
public:
    explicit EmuScreen(QQuickItem *parent = nullptr);
    QObject *session() const;
    void setSession(QObject *s);
    bool smooth() const { return m_smooth; }
    void setSmooth(bool b) { if (m_smooth != b) { m_smooth = b; emit smoothChanged(); update(); } }
    void paint(QPainter *p) override;
signals:
    void sessionChanged();
    void smoothChanged();
private:
    QPointer<EmuSession> m_session;
    QImage m_frame;
    bool m_smooth = false;
};

void registerEmuQmlTypes();

} // namespace hop
