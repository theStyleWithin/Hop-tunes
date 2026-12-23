// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QProcess>
#include <QElapsedTimer>
#include <QString>
#include <QTimer>

namespace hop {

class AudioOut;

// One running game in the built-in libretro front end, seen from the Hop-tunes window. The game itself runs in a helper process (see EmuHost.h),
// so a core that crashes or hangs cannot take the window, the music or the library with it. This class starts the helper, shows its pictures,
// plays its sound (GStreamer, where this build has it), sends it the buttons, and says plainly when it stopped.
class EmuSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY stateChanged)
    Q_PROPERTY(QString title READ title NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)     // a short line for the screen ("state saved", "the game stopped")
    Q_PROPERTY(QString endedBecause READ endedBecause NOTIFY stateChanged)   // why a game ended by itself ("" for a normal stop)
public:
    explicit EmuSession(QObject *parent = nullptr);
    ~EmuSession() override;

    // Start a game in an installed core. "" on success, else why not (the core refuses the game, needs the graphics card, the helper did not
    // answer in time ...). Waits for the helper's answer without freezing the window. `helper` is the program to start (a test passes its own).
    void setHelper(const QString &program) { m_helper = program; }    // tests start their own helper program
    QString start(const QString &corePath, const QString &coreId, const QString &gamePath, const QString &title, const QString &helper = {});
    Q_INVOKABLE void stop();

    bool running() const { return m_running; }
    bool paused() const { return m_paused; }
    void setPaused(bool p);
    QString title() const { return m_title; }
    QString message() const { return m_message; }
    QString endedBecause() const { return m_ended; }
    QImage frame() const { return m_frame; }
    double fps() const { return m_fps; }
    void setWatchdogMs(int ms) { m_watchdogMs = ms; }       // how long a silent helper is trusted before it is closed (tests make it short)

    // a button of a libretro pad: "up" "down" "left" "right" "a" "b" "x" "y" "l" "r" "l2" "r2" "l3" "r3" "start" "select"
    Q_INVOKABLE void press(const QString &button, bool down);
    Q_INVOKABLE void saveState(int slot) { sendCommand(100 + qBound(0, slot, 9)); }
    Q_INVOKABLE void loadState(int slot) { sendCommand(200 + qBound(0, slot, 9)); }
    Q_INVOKABLE void reset() { sendCommand(1); }

signals:
    void frameReady();
    void stateChanged();
    void messageChanged();

private:
    void readOut();
    void finished(int code, QProcess::ExitStatus status);
    void handle(quint8 type, const QByteArray &payload);
    void sendCommand(int c);
    void say(const QString &m);

    QProcess *m_proc = nullptr;
    AudioOut *m_audio = nullptr;
    QByteArray m_buffer;
    QString m_title, m_message, m_ended, m_failure, m_helper;
    QImage m_frame;
    bool m_running = false, m_paused = false, m_ready = false, m_stopping = false;
    quint32 m_pad = 0;
    double m_fps = 60.0;
    QTimer m_watch;
    QElapsedTimer m_lastSign;
    int m_watchdogMs = 8000;
};

} // namespace hop
