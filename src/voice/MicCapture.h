// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

namespace hop {

// The microphone, through GStreamer (desktop). It runs only while it is started, hands the sound on as 16 kHz mono 16-bit pieces and keeps none of it.
class MicCapture : public QObject {
    Q_OBJECT
public:
    explicit MicCapture(QObject *parent = nullptr);
    ~MicCapture() override;
    static bool available();                       // this build can capture at all
    bool start(QString *why);                      // false (and why) when there is no microphone
    void stop();
    bool running() const { return m_pipeline != nullptr; }
    double level() const { return m_level; }       // 0..1, how loud it is right now (for a meter)
    // The microphones this computer has ({id, name}); "monitor" inputs (what the speakers play) are left out. `id` "" is "the system's choice".
    static QVariantList devices();
    void setDevice(const QString &id) { m_device = id; }
    QString device() const { return m_device; }
    bool gotSound() const { return m_buffers > 0; }
signals:
    void audio(const QByteArray &pcm16);
    void levelChanged();
    void failed(const QString &why);               // the microphone stopped working while on (unplugged, taken away, permission refused)
    void silent();                                 // it was opened, but no sound at all has arrived for a few seconds
private:
    void watch();                                  // looks at the pipeline's messages and whether sound is arriving
    QTimer m_watch;
    QString m_device;
    int m_buffers = 0, m_ticks = 0;
    bool m_silentSaid = false;
    void *m_pipeline = nullptr;
    void *m_sink = nullptr;
    double m_level = 0;
    friend struct MicAccess;
    void deliver(const QByteArray &pcm);
};

} // namespace hop
