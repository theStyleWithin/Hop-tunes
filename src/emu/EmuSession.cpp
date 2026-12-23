// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/EmuSession.h"

#include "core/DiagLog.h"
#include "emu/EmuHost.h"
#include "emu/LibretroCore.h"

#ifdef HOPTUNES_HAVE_GST
#include <gst/app/gstappsrc.h>
#include <gst/gst.h>
#endif

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>

#include <cstring>

namespace hop {

#ifdef HOPTUNES_HAVE_GST
// the sound card, fed with whatever the core makes
class AudioOut {
public:
    ~AudioOut() { close(); }
    bool open(double rate)
    {
        if (!gst_is_initialized()) gst_init(nullptr, nullptr);
        GError *err = nullptr;
        m_bin = gst_parse_launch("appsrc name=emu is-live=true format=time block=false ! audioconvert ! audioresample ! autoaudiosink sync=false", &err);
        if (err) g_error_free(err);
        if (!m_bin) return false;
        m_src = gst_bin_get_by_name(GST_BIN(m_bin), "emu");
        GstCaps *caps = gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, "S16LE", "layout", G_TYPE_STRING, "interleaved", "channels", G_TYPE_INT, 2, "rate", G_TYPE_INT, int(rate), nullptr);
        gst_app_src_set_caps(GST_APP_SRC(m_src), caps);
        gst_caps_unref(caps);
        gst_app_src_set_max_bytes(GST_APP_SRC(m_src), 1 << 17);
        if (gst_element_set_state(m_bin, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) { close(); return false; }
        return true;
    }
    void push(const QByteArray &pcm)
    {
        if (!m_src || pcm.isEmpty()) return;
        if (gst_app_src_get_current_level_bytes(GST_APP_SRC(m_src)) > (1u << 16)) return;       // far behind: drop, so the sound does not lag the picture
        GstBuffer *b = gst_buffer_new_allocate(nullptr, gsize(pcm.size()), nullptr);
        gst_buffer_fill(b, 0, pcm.constData(), gsize(pcm.size()));
        gst_app_src_push_buffer(GST_APP_SRC(m_src), b);
    }
    void close()
    {
        if (m_bin) gst_element_set_state(m_bin, GST_STATE_NULL);
        if (m_src) { gst_object_unref(m_src); m_src = nullptr; }
        if (m_bin) { gst_object_unref(m_bin); m_bin = nullptr; }
    }
private:
    GstElement *m_bin = nullptr, *m_src = nullptr;
};
#else
class AudioOut {
public:
    bool open(double) { return false; }
    void push(const QByteArray &) {}
    void close() {}
};
#endif

EmuSession::EmuSession(QObject *parent) : QObject(parent)
{
    m_watch.setInterval(250);
    connect(&m_watch, &QTimer::timeout, this, [this] {          // a core stuck inside a frame sends nothing: close it instead of leaving a frozen picture
        if (!m_running || !m_proc || m_paused || !m_lastSign.isValid() || m_lastSign.elapsed() < m_watchdogMs) return;
        m_ended = QStringLiteral("the emulator core stopped responding, so the game was closed. Hop-tunes is fine: try another core for this system, or an emulator program");
        DiagLog::note(QStringLiteral("emulator: the core stopped responding"));
        m_stopping = true;
        m_proc->kill();
        m_proc->waitForFinished(2000);
        m_proc->deleteLater();
        m_proc = nullptr;
        m_running = false;
        m_watch.stop();
        if (m_audio) m_audio->close();
        emit stateChanged();
    });
}
EmuSession::~EmuSession() { stop(); delete m_audio; }

QString EmuSession::start(const QString &corePath, const QString &coreId, const QString &gamePath, const QString &title, const QString &helper)
{
    stop();
    m_buffer.clear(); m_failure.clear(); m_ended.clear(); m_frame = QImage();
    m_ready = false; m_stopping = false; m_pad = 0; m_paused = false;
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &EmuSession::readOut);
    connect(m_proc, &QProcess::finished, this, &EmuSession::finished);
    connect(m_proc, &QProcess::readyReadStandardError, this, [this] { m_proc->readAllStandardError(); });      // what a core prints: nobody wants it
    const QString program = !helper.isEmpty() ? helper : !m_helper.isEmpty() ? m_helper : QCoreApplication::applicationFilePath();
    m_proc->start(program, {QStringLiteral("--emulator-host"), corePath, coreId, gamePath});
    if (!m_proc->waitForStarted(5000)) {
        const QString why = QStringLiteral("could not start the emulator helper");
        m_proc->deleteLater(); m_proc = nullptr;
        return why;
    }
    // wait for the helper to say it is ready (or why not), without freezing the window
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(m_proc, &QProcess::finished, &loop, &QEventLoop::quit);
    connect(this, &EmuSession::stateChanged, &loop, &QEventLoop::quit);
    timeout.start(30000);
    while (!m_ready && m_failure.isEmpty() && m_proc && m_proc->state() != QProcess::NotRunning && timeout.isActive()) loop.exec();
    if (!m_ready) {
        QString why = !m_failure.isEmpty() ? m_failure : timeout.isActive() ? QStringLiteral("the emulator stopped before the game started (the core may not work on this computer)")
                                                                           : QStringLiteral("the game did not start in time");
        m_stopping = true;
        if (m_proc) { m_proc->kill(); m_proc->waitForFinished(2000); m_proc->deleteLater(); m_proc = nullptr; }
        DiagLog::note(QStringLiteral("emulator: could not start (%1)").arg(why));
        return why;
    }
    m_title = title;
    m_running = true;
    m_lastSign.start();
    m_watch.start();
    DiagLog::note(QStringLiteral("emulator: started a game in the built-in core %1").arg(coreId));
    emit stateChanged();
    return {};
}

void EmuSession::stop()
{
    if (!m_proc) { if (!m_ended.isEmpty()) { m_ended.clear(); emit stateChanged(); } return; }       // (closing the page that says why a game ended)
    m_stopping = true;
    m_proc->write(EmuProtocol::encode(EmuProtocol::Quit, {}));
    m_proc->closeWriteChannel();
    if (!m_proc->waitForFinished(3000)) { m_proc->kill(); m_proc->waitForFinished(2000); }          // it saves the game's own save when it can
    m_proc->deleteLater();
    m_proc = nullptr;
    if (m_audio) { m_audio->close(); }
    m_watch.stop();
    const bool was = m_running || !m_ended.isEmpty();
    m_running = false;
    m_ended.clear();                          // (stopping is the person's answer to a game that ended by itself, too)
    if (was) emit stateChanged();
}

void EmuSession::setPaused(bool p)
{
    if (m_paused == p) return;
    m_paused = p;
    if (m_proc) m_proc->write(EmuProtocol::encode(EmuProtocol::Pause, QByteArray(1, p ? 1 : 0)));
    emit stateChanged();
}

void EmuSession::press(const QString &button, bool down)
{
    const quint32 bit = LibretroCore::padBit(button);
    if (!bit || !m_proc) return;
    const quint32 now = down ? (m_pad | bit) : (m_pad & ~bit);
    if (now == m_pad) return;
    m_pad = now;
    m_proc->write(EmuProtocol::encode(EmuProtocol::Pad, QByteArray(reinterpret_cast<const char *>(&m_pad), 4)));
}

void EmuSession::sendCommand(int c)
{
    if (!m_proc || !m_running) return;
    const quint32 v = quint32(c);
    m_proc->write(EmuProtocol::encode(EmuProtocol::Command, QByteArray(reinterpret_cast<const char *>(&v), 4)));
}

void EmuSession::say(const QString &m) { m_message = m; emit messageChanged(); }

void EmuSession::readOut()
{
    if (!m_proc) return;
    m_buffer += m_proc->readAllStandardOutput();
    quint8 type; QByteArray payload; bool corrupt = false;
    while (EmuProtocol::take(m_buffer, &type, &payload, &corrupt)) handle(type, payload);
    if (corrupt) { m_failure = QStringLiteral("the emulator sent something Hop-tunes did not understand"); m_proc->kill(); }
}

void EmuSession::handle(quint8 type, const QByteArray &p)
{
    m_lastSign.start();
    switch (type) {
    case EmuProtocol::Ready:
        if (p.size() >= 16) {
            double rate = 44100;
            std::memcpy(&m_fps, p.constData(), 8);
            std::memcpy(&rate, p.constData() + 8, 8);
            if (!(m_fps > 1 && m_fps < 500)) m_fps = 60;
            if (!m_audio) m_audio = new AudioOut;
            if (!m_audio->open(rate)) DiagLog::note(QStringLiteral("emulator: no sound output (the game runs without sound)"));
        }
        m_ready = true;
        emit stateChanged();                 // (wakes start())
        break;
    case EmuProtocol::Frame:
        if (p.size() >= 8) {
            quint32 w, h;
            std::memcpy(&w, p.constData(), 4);
            std::memcpy(&h, p.constData() + 4, 4);
            if (w && h && w <= 8192 && h <= 8192 && quint64(p.size()) == 8 + quint64(w) * h * 4) {
                m_frame = QImage(reinterpret_cast<const uchar *>(p.constData() + 8), int(w), int(h), int(w * 4), QImage::Format_RGB32).copy();
                emit frameReady();
            }
        }
        break;
    case EmuProtocol::Audio: if (m_audio) m_audio->push(p); break;
    case EmuProtocol::Message: say(QString::fromUtf8(p)); break;
    case EmuProtocol::Failed: m_failure = QString::fromUtf8(p); emit stateChanged(); break;
    default: break;
    }
}

void EmuSession::finished(int code, QProcess::ExitStatus status)
{
    if (m_stopping) return;
    const bool crashed = status == QProcess::CrashExit;
    if (m_ready) {                            // the game was running and the helper went away by itself
        m_ended = crashed ? QStringLiteral("the emulator core crashed, so the game was closed. Hop-tunes is fine: try another core for this system, or an emulator program")
                          : QStringLiteral("the emulator stopped (code %1)").arg(code);
        DiagLog::note(QStringLiteral("emulator: the helper ended by itself (%1)").arg(m_ended));
        m_running = false;
        m_watch.stop();
        if (m_audio) m_audio->close();
        emit stateChanged();
    }
}

} // namespace hop
