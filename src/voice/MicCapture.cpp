// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice/MicCapture.h"

#ifdef HOPTUNES_HAVE_GST
#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <cmath>
#endif

#include <QMetaObject>
#include <QPointer>

namespace hop {

MicCapture::MicCapture(QObject *parent) : QObject(parent) {}
MicCapture::~MicCapture() { stop(); }

#ifdef HOPTUNES_HAVE_GST
bool MicCapture::available() { return true; }

struct MicAccess {
    static GstFlowReturn onSample(GstAppSink *sink, gpointer user)
    {
        GstSample *s = gst_app_sink_pull_sample(sink);
        if (!s) return GST_FLOW_OK;
        GstBuffer *b = gst_sample_get_buffer(s);
        GstMapInfo m;
        if (b && gst_buffer_map(b, &m, GST_MAP_READ)) {
            QByteArray pcm(reinterpret_cast<const char *>(m.data), int(m.size));
            gst_buffer_unmap(b, &m);
            QPointer<MicCapture> self(static_cast<MicCapture *>(user));
            QMetaObject::invokeMethod(self.data(), [self, pcm] { if (self) self->deliver(pcm); }, Qt::QueuedConnection);
        }
        gst_sample_unref(s);
        return GST_FLOW_OK;
    }
};

bool MicCapture::start(QString *why)
{
    if (m_pipeline) return true;
    if (!gst_is_initialized()) gst_init(nullptr, nullptr);
    GError *err = nullptr;
    GstElement *bin = gst_parse_launch("autoaudiosrc ! audioconvert ! audioresample ! audio/x-raw,format=S16LE,rate=16000,channels=1 ! appsink name=mic sync=false max-buffers=20 drop=true", &err);
    if (!bin) { if (why) *why = QStringLiteral("could not open the microphone"); if (err) g_error_free(err); return false; }
    g_clear_error(&err);                                                           // (a pipeline can come back together with a soft warning: it is not kept)
    GstElement *sink = gst_bin_get_by_name(GST_BIN(bin), "mic");
    if (!sink) { gst_object_unref(bin); if (why) *why = QStringLiteral("could not open the microphone"); return false; }
    GstAppSinkCallbacks cb{};
    cb.new_sample = &MicAccess::onSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(sink), &cb, this, nullptr);
    if (gst_element_set_state(bin, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        gst_element_set_state(bin, GST_STATE_NULL);
        gst_object_unref(sink); gst_object_unref(bin);
        if (why) *why = QStringLiteral("there is no microphone Hop-tunes can open");
        return false;
    }
    m_pipeline = bin; m_sink = sink;
    return true;
}

void MicCapture::stop()
{
    if (!m_pipeline) return;
    gst_element_set_state(GST_ELEMENT(m_pipeline), GST_STATE_NULL);               // waits for the sound thread to stop: no callback comes after this
    gst_object_unref(m_sink);
    gst_object_unref(m_pipeline);
    m_pipeline = m_sink = nullptr;
    m_level = 0;
    emit levelChanged();
}

void MicCapture::deliver(const QByteArray &pcm)
{
    if (!m_pipeline) return;
    const auto *s = reinterpret_cast<const qint16 *>(pcm.constData());
    const int n = int(pcm.size() / 2);
    double sum = 0;
    for (int i = 0; i < n; ++i) sum += double(s[i]) * s[i];
    const double rms = n ? std::sqrt(sum / n) / 32768.0 : 0;
    m_level = qMin(1.0, rms * 6);
    emit levelChanged();
    emit audio(pcm);
}
#else
bool MicCapture::available() { return false; }
bool MicCapture::start(QString *why) { if (why) *why = QStringLiteral("this build cannot use the microphone yet"); return false; }
void MicCapture::stop() {}
void MicCapture::deliver(const QByteArray &) {}
#endif

} // namespace hop
