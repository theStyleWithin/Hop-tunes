// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "voice/MicCapture.h"

#ifdef HOPTUNES_HAVE_GST
#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <cmath>
#endif

#include <QMetaObject>
#include <QPointer>

namespace hop {

MicCapture::MicCapture(QObject *parent) : QObject(parent)
{
    m_watch.setInterval(500);
    connect(&m_watch, &QTimer::timeout, this, &MicCapture::watch);
}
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

namespace {
// the element for a chosen microphone, or null (the caller then lets the system choose)
GstElement *elementFor(const QString &id)
{
    if (id.isEmpty()) return nullptr;
    GstElement *out = nullptr;
    GstDeviceMonitor *mon = gst_device_monitor_new();
    gst_device_monitor_add_filter(mon, "Audio/Source", nullptr);
    if (gst_device_monitor_start(mon)) {
        GList *list = gst_device_monitor_get_devices(mon);
        for (GList *l = list; l && !out; l = l->next) {
            GstDevice *d = GST_DEVICE(l->data);
            gchar *name = gst_device_get_display_name(d);
            if (id == QString::fromUtf8(name)) out = gst_device_create_element(d, nullptr);
            g_free(name);
        }
        g_list_free_full(list, gst_object_unref);
        gst_device_monitor_stop(mon);
    }
    gst_object_unref(mon);
    return out;
}
} // namespace

QVariantList MicCapture::devices()
{
    QVariantList out;
    if (!gst_is_initialized()) gst_init(nullptr, nullptr);
    GstDeviceMonitor *mon = gst_device_monitor_new();
    gst_device_monitor_add_filter(mon, "Audio/Source", nullptr);
    if (gst_device_monitor_start(mon)) {
        GList *list = gst_device_monitor_get_devices(mon);
        for (GList *l = list; l; l = l->next) {
            GstDevice *d = GST_DEVICE(l->data);
            bool monitor = false;
            if (GstStructure *props = gst_device_get_properties(d)) {
                const gchar *cls = gst_structure_get_string(props, "device.class");
                monitor = cls && QByteArray(cls) == "monitor";
                gst_structure_free(props);
            }
            gchar *name = gst_device_get_display_name(d);
            const QString n = QString::fromUtf8(name);
            g_free(name);
            if (!monitor && !n.isEmpty() && !n.contains(QLatin1String("Monitor of"), Qt::CaseInsensitive)) out.append(QVariantMap{{QStringLiteral("id"), n}, {QStringLiteral("name"), n}});
        }
        g_list_free_full(list, gst_object_unref);
        gst_device_monitor_stop(mon);
    }
    gst_object_unref(mon);
    return out;
}

bool MicCapture::start(QString *why)
{
    if (m_pipeline) return true;
    if (!gst_is_initialized()) gst_init(nullptr, nullptr);
    GstElement *pipe = gst_pipeline_new("mic");
    GstElement *src = elementFor(m_device);
    if (!src) src = gst_element_factory_make("autoaudiosrc", nullptr);
    GstElement *conv = gst_element_factory_make("audioconvert", nullptr), *res = gst_element_factory_make("audioresample", nullptr);
    GstElement *caps = gst_element_factory_make("capsfilter", nullptr), *sink = gst_element_factory_make("appsink", "mic");
    if (!pipe || !src || !conv || !res || !caps || !sink) {
        if (why) *why = QStringLiteral("this computer's sound system has no microphone input Hop-tunes can use (GStreamer parts are missing)");
        for (GstElement *e : {pipe, src, conv, res, caps, sink}) if (e) gst_object_unref(e);
        return false;
    }
    GstCaps *c = gst_caps_from_string("audio/x-raw,format=S16LE,rate=16000,channels=1");
    g_object_set(caps, "caps", c, nullptr);
    gst_caps_unref(c);
    g_object_set(sink, "sync", FALSE, "max-buffers", 20, "drop", TRUE, "emit-signals", FALSE, nullptr);
    gst_bin_add_many(GST_BIN(pipe), src, conv, res, caps, sink, nullptr);
    if (!gst_element_link_many(src, conv, res, caps, sink, nullptr)) {
        gst_object_unref(pipe);
        if (why) *why = QStringLiteral("could not connect the microphone to the speech engine");
        return false;
    }
    GstAppSinkCallbacks cb{};
    cb.new_sample = &MicAccess::onSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(sink), &cb, this, nullptr);
    gst_object_ref(sink);
    if (gst_element_set_state(pipe, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        gst_element_set_state(pipe, GST_STATE_NULL);
        gst_object_unref(sink); gst_object_unref(pipe);
        if (why) *why = QStringLiteral("there is no microphone Hop-tunes can open (is one plugged in, and is Hop-tunes allowed to use it?)");
        return false;
    }
    m_pipeline = pipe; m_sink = sink;
    m_buffers = 0; m_ticks = 0; m_silentSaid = false;
    m_watch.start();
    return true;
}

// A microphone that fails after it started (or never gives any sound) says nothing by itself: this looks at the pipeline's own messages twice a
// second, and after four seconds without any sound at all says so.
void MicCapture::watch()
{
    if (!m_pipeline) { m_watch.stop(); return; }
    GstBus *bus = gst_element_get_bus(GST_ELEMENT(m_pipeline));
    if (GstMessage *msg = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR)) {
        GError *err = nullptr;
        gst_message_parse_error(msg, &err, nullptr);
        const QString text = err && err->message ? QString::fromUtf8(err->message) : QStringLiteral("the microphone stopped");
        if (err) g_error_free(err);
        gst_message_unref(msg);
        gst_object_unref(bus);
        stop();
        emit failed(text);
        return;
    }
    gst_object_unref(bus);
    if (++m_ticks == 8 && m_buffers == 0 && !m_silentSaid) { m_silentSaid = true; emit silent(); }
}

void MicCapture::stop()
{
    m_watch.stop();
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
    ++m_buffers;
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
QVariantList MicCapture::devices() { return {}; }
bool MicCapture::start(QString *why) { if (why) *why = QStringLiteral("this build cannot use the microphone yet"); return false; }
void MicCapture::watch() {}
void MicCapture::stop() {}
void MicCapture::deliver(const QByteArray &) {}
#endif

} // namespace hop
