// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QObject>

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
signals:
    void audio(const QByteArray &pcm16);
    void levelChanged();
private:
    void *m_pipeline = nullptr;
    void *m_sink = nullptr;
    double m_level = 0;
    friend struct MicAccess;
    void deliver(const QByteArray &pcm);
};

} // namespace hop
