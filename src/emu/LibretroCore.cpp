// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/LibretroCore.h"

#include "libretro.h"

#include <QFile>
#include <QFileInfo>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace hop {

namespace {
LibretroCore *s_current = nullptr;                   // the libretro interface carries no user data: the core that is running

bool environmentCb(unsigned cmd, void *data) { return s_current && s_current->environment(cmd, data); }
void videoCb(const void *data, unsigned w, unsigned h, size_t pitch) { if (s_current) s_current->video(data, w, h, pitch); }
void audioOneCb(int16_t l, int16_t r) { const qint16 s[2] = {l, r}; if (s_current) s_current->audio(s, 1); }
size_t audioBatchCb(const int16_t *s, size_t frames) { if (s_current) s_current->audio(s, frames); return frames; }
void pollCb() {}
int16_t inputCb(unsigned port, unsigned device, unsigned index, unsigned id) { return s_current ? s_current->input(port, device, index, id) : 0; }
void logCb(enum retro_log_level level, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (s_current) s_current->log(int(level), QString::fromUtf8(buf).trimmed());
}
} // namespace

struct LibretroCore::Api {
    void (*setEnvironment)(retro_environment_t) = nullptr;
    void (*setVideo)(retro_video_refresh_t) = nullptr;
    void (*setAudio)(retro_audio_sample_t) = nullptr;
    void (*setAudioBatch)(retro_audio_sample_batch_t) = nullptr;
    void (*setPoll)(retro_input_poll_t) = nullptr;
    void (*setInput)(retro_input_state_t) = nullptr;
    void (*init)() = nullptr;
    void (*deinit)() = nullptr;
    unsigned (*version)() = nullptr;
    void (*systemInfo)(retro_system_info *) = nullptr;
    void (*avInfo)(retro_system_av_info *) = nullptr;
    void (*setPort)(unsigned, unsigned) = nullptr;
    void (*reset)() = nullptr;
    void (*run)() = nullptr;
    size_t (*stateSize)() = nullptr;
    bool (*serialize)(void *, size_t) = nullptr;
    bool (*unserialize)(const void *, size_t) = nullptr;
    bool (*loadGame)(const retro_game_info *) = nullptr;
    void (*unloadGame)() = nullptr;
    void *(*memoryData)(unsigned) = nullptr;
    size_t (*memorySize)(unsigned) = nullptr;
};

LibretroCore::LibretroCore() = default;
LibretroCore::~LibretroCore() { unloadCore(); }

bool LibretroCore::load(const QString &corePath, QString *why)
{
    auto no = [&](const QString &m) { if (why) *why = m; return false; };
    unloadCore();
    if (!QFileInfo(corePath).isFile()) return no(QStringLiteral("the core file is not there"));
    m_lib.setFileName(corePath);
    if (!m_lib.load()) return no(QStringLiteral("the core could not be opened (%1)").arg(m_lib.errorString()));
    auto api = new Api;
    api->setEnvironment = sym<void (*)(retro_environment_t)>("retro_set_environment");
    api->setVideo = sym<void (*)(retro_video_refresh_t)>("retro_set_video_refresh");
    api->setAudio = sym<void (*)(retro_audio_sample_t)>("retro_set_audio_sample");
    api->setAudioBatch = sym<void (*)(retro_audio_sample_batch_t)>("retro_set_audio_sample_batch");
    api->setPoll = sym<void (*)(retro_input_poll_t)>("retro_set_input_poll");
    api->setInput = sym<void (*)(retro_input_state_t)>("retro_set_input_state");
    api->init = sym<void (*)()>("retro_init");
    api->deinit = sym<void (*)()>("retro_deinit");
    api->version = sym<unsigned (*)()>("retro_api_version");
    api->systemInfo = sym<void (*)(retro_system_info *)>("retro_get_system_info");
    api->avInfo = sym<void (*)(retro_system_av_info *)>("retro_get_system_av_info");
    api->setPort = sym<void (*)(unsigned, unsigned)>("retro_set_controller_port_device");
    api->reset = sym<void (*)()>("retro_reset");
    api->run = sym<void (*)()>("retro_run");
    api->stateSize = sym<size_t (*)()>("retro_serialize_size");
    api->serialize = sym<bool (*)(void *, size_t)>("retro_serialize");
    api->unserialize = sym<bool (*)(const void *, size_t)>("retro_unserialize");
    api->loadGame = sym<bool (*)(const retro_game_info *)>("retro_load_game");
    api->unloadGame = sym<void (*)()>("retro_unload_game");
    api->memoryData = sym<void *(*)(unsigned)>("retro_get_memory_data");
    api->memorySize = sym<size_t (*)(unsigned)>("retro_get_memory_size");
    if (!api->setEnvironment || !api->setVideo || !api->setAudioBatch || !api->setPoll || !api->setInput || !api->init || !api->deinit || !api->version ||
        !api->systemInfo || !api->avInfo || !api->run || !api->loadGame || !api->unloadGame) {
        delete api;
        m_lib.unload();
        return no(QStringLiteral("that file is not a libretro core"));
    }
    if (api->version() != RETRO_API_VERSION) { delete api; m_lib.unload(); return no(QStringLiteral("the core is for a different version of the libretro interface")); }
    m_api = api;
    retro_system_info info{};
    m_api->systemInfo(&info);
    m_name = QString::fromUtf8(info.library_name);
    m_version = QString::fromUtf8(info.library_version);
    m_extensions = QString::fromUtf8(info.valid_extensions).toLower().split(QLatin1Char('|'), Qt::SkipEmptyParts);
    m_needFullpath = info.need_fullpath;
    m_log.clear();
    m_options.clear();
    m_optionValues.clear();
    m_pixelFormat = RETRO_PIXEL_FORMAT_0RGB1555;
    m_noGame = false;
    m_needsHardware = false;
    s_current = this;
    m_api->setEnvironment(environmentCb);
    m_api->init();
    m_api->setVideo(videoCb);
    if (m_api->setAudio) m_api->setAudio(audioOneCb);
    m_api->setAudioBatch(audioBatchCb);
    m_api->setPoll(pollCb);
    m_api->setInput(inputCb);
    m_loaded = true;
    return true;
}

void LibretroCore::unloadCore()
{
    if (m_loaded && m_api) {
        s_current = this;
        if (m_gameLoaded) m_api->unloadGame();
        m_api->deinit();
    }
    if (s_current == this) s_current = nullptr;
    delete m_api;
    m_api = nullptr;
    if (m_lib.isLoaded()) m_lib.unload();
    m_loaded = m_gameLoaded = false;
}

void LibretroCore::setDirectories(const QString &system, const QString &save)
{
    m_system = system;
    m_save = save;
    m_systemDir = QFile::encodeName(system);
    m_saveDir = QFile::encodeName(save);
}

bool LibretroCore::loadGame(const QString &gamePath, QString *why)
{
    auto no = [&](const QString &m) { if (why) *why = m; return false; };
    if (!m_loaded) return no(QStringLiteral("no core is loaded"));
    if (m_gameLoaded) unloadGame();
    s_current = this;
    retro_game_info gi{};
    if (!gamePath.isEmpty()) {
        if (!QFileInfo(gamePath).isFile()) return no(QStringLiteral("the game's file is not there"));
        m_gamePathUtf8 = QFile::encodeName(gamePath);
        gi.path = m_gamePathUtf8.constData();
        if (!m_needFullpath) {
            QFile f(gamePath);
            if (!f.open(QIODevice::ReadOnly)) return no(QStringLiteral("the game's file could not be read"));
            if (f.size() > (qint64(1) << 30)) return no(QStringLiteral("that game file is too big to load into memory"));
            m_gameData = f.readAll();
            gi.data = m_gameData.constData();
            gi.size = size_t(m_gameData.size());
        }
    } else if (!m_noGame) {
        return no(QStringLiteral("this core needs a game file"));
    }
    if (!m_api->loadGame(gamePath.isEmpty() ? nullptr : &gi)) {
        const QString said = m_log.isEmpty() ? QString() : QStringLiteral(": ") + m_log.last();
        if (m_needsHardware) return no(QStringLiteral("this core draws with the graphics card (hardware rendering), which Hop-tunes does not support yet"));
        return no(QStringLiteral("the core could not start this game (a missing BIOS file is the usual reason)") + said);
    }
    m_gameLoaded = true;
    retro_system_av_info av{};
    m_api->avInfo(&av);
    m_fps = av.timing.fps > 1 ? av.timing.fps : 60.0;
    m_sampleRate = av.timing.sample_rate > 1000 ? av.timing.sample_rate : 44100.0;
    m_frame = QImage();
    m_audio.clear();
    if (m_api->setPort) { m_api->setPort(0, RETRO_DEVICE_JOYPAD); m_api->setPort(1, RETRO_DEVICE_JOYPAD); }
    return true;
}

void LibretroCore::unloadGame()
{
    if (!m_gameLoaded || !m_api) return;
    s_current = this;
    m_api->unloadGame();
    m_gameLoaded = false;
    m_gameData.clear();
}

void LibretroCore::run()
{
    if (!m_gameLoaded) return;
    s_current = this;
    m_api->run();
}

QByteArray LibretroCore::takeAudio()
{
    QByteArray a;
    a.swap(m_audio);
    return a;
}

quint32 LibretroCore::padBit(const QString &b)
{
    static const QHash<QString, unsigned> ids = {
        {QStringLiteral("b"), RETRO_DEVICE_ID_JOYPAD_B}, {QStringLiteral("y"), RETRO_DEVICE_ID_JOYPAD_Y}, {QStringLiteral("select"), RETRO_DEVICE_ID_JOYPAD_SELECT},
        {QStringLiteral("start"), RETRO_DEVICE_ID_JOYPAD_START}, {QStringLiteral("up"), RETRO_DEVICE_ID_JOYPAD_UP}, {QStringLiteral("down"), RETRO_DEVICE_ID_JOYPAD_DOWN},
        {QStringLiteral("left"), RETRO_DEVICE_ID_JOYPAD_LEFT}, {QStringLiteral("right"), RETRO_DEVICE_ID_JOYPAD_RIGHT}, {QStringLiteral("a"), RETRO_DEVICE_ID_JOYPAD_A},
        {QStringLiteral("x"), RETRO_DEVICE_ID_JOYPAD_X}, {QStringLiteral("l"), RETRO_DEVICE_ID_JOYPAD_L}, {QStringLiteral("r"), RETRO_DEVICE_ID_JOYPAD_R},
        {QStringLiteral("l2"), RETRO_DEVICE_ID_JOYPAD_L2}, {QStringLiteral("r2"), RETRO_DEVICE_ID_JOYPAD_R2}, {QStringLiteral("l3"), RETRO_DEVICE_ID_JOYPAD_L3},
        {QStringLiteral("r3"), RETRO_DEVICE_ID_JOYPAD_R3}};
    const auto it = ids.constFind(b);
    return it == ids.constEnd() ? 0u : (1u << *it);
}

QByteArray LibretroCore::saveState() const
{
    if (!m_gameLoaded || !m_api->stateSize || !m_api->serialize) return {};
    s_current = const_cast<LibretroCore *>(this);
    const size_t n = m_api->stateSize();
    if (!n) return {};
    QByteArray s(int(n), '\0');
    return m_api->serialize(s.data(), n) ? s : QByteArray();
}

bool LibretroCore::loadState(const QByteArray &state)
{
    if (!m_gameLoaded || !m_api->unserialize || state.isEmpty()) return false;
    s_current = this;
    return m_api->unserialize(state.constData(), size_t(state.size()));
}

QByteArray LibretroCore::saveRam() const
{
    if (!m_gameLoaded || !m_api->memoryData || !m_api->memorySize) return {};
    s_current = const_cast<LibretroCore *>(this);
    const size_t n = m_api->memorySize(RETRO_MEMORY_SAVE_RAM);
    const void *p = n ? m_api->memoryData(RETRO_MEMORY_SAVE_RAM) : nullptr;
    return p ? QByteArray(static_cast<const char *>(p), int(n)) : QByteArray();
}

void LibretroCore::setSaveRam(const QByteArray &ram)
{
    if (!m_gameLoaded || !m_api->memoryData || !m_api->memorySize || ram.isEmpty()) return;
    s_current = this;
    const size_t n = m_api->memorySize(RETRO_MEMORY_SAVE_RAM);
    void *p = n ? m_api->memoryData(RETRO_MEMORY_SAVE_RAM) : nullptr;
    if (p) std::memcpy(p, ram.constData(), qMin(size_t(ram.size()), n));
}

void LibretroCore::reset()
{
    if (m_gameLoaded && m_api->reset) { s_current = this; m_api->reset(); }
}

void LibretroCore::log(int level, const QString &line)
{
    if (line.isEmpty() || level < RETRO_LOG_INFO) return;                       // debug chatter is not worth keeping
    m_log << line;
    while (m_log.size() > 20) m_log.removeFirst();
}

qint16 LibretroCore::input(unsigned port, unsigned device, unsigned, unsigned id) const
{
    if (port > 1 || (device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return qint16(m_pad[port] & 0xFFFF);
    return id < 16 && (m_pad[port] >> id & 1) ? 1 : 0;
}

void LibretroCore::audio(const qint16 *samples, size_t frames)
{
    if (m_audio.size() < 1 << 22) m_audio.append(reinterpret_cast<const char *>(samples), int(frames * 4));      // 16-bit stereo; a stuck listener cannot fill memory
}

void LibretroCore::video(const void *data, unsigned w, unsigned h, size_t pitch)
{
    if (!data || data == RETRO_HW_FRAME_BUFFER_VALID || !w || !h || w > 8192 || h > 8192) return;   // no new picture: keep the last one
    const uchar *p = static_cast<const uchar *>(data);
    ++m_frameSerial;
    switch (m_pixelFormat) {
    case RETRO_PIXEL_FORMAT_XRGB8888:
        m_frame = QImage(p, int(w), int(h), int(pitch), QImage::Format_RGB32).copy();
        break;
    case RETRO_PIXEL_FORMAT_RGB565:
        m_frame = QImage(p, int(w), int(h), int(pitch), QImage::Format_RGB16).convertToFormat(QImage::Format_RGB32);
        break;
    default:
        m_frame = QImage(p, int(w), int(h), int(pitch), QImage::Format_RGB555).convertToFormat(QImage::Format_RGB32);
        break;
    }
}

bool LibretroCore::environment(unsigned cmdIn, void *data)
{
    const unsigned cmd = cmdIn & ~(unsigned(RETRO_ENVIRONMENT_EXPERIMENTAL) | unsigned(RETRO_ENVIRONMENT_PRIVATE));
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *static_cast<bool *>(data) = true; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        const int f = *static_cast<const int *>(data);
        if (f != RETRO_PIXEL_FORMAT_0RGB1555 && f != RETRO_PIXEL_FORMAT_XRGB8888 && f != RETRO_PIXEL_FORMAT_RGB565) return false;
        m_pixelFormat = f;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *static_cast<const char **>(data) = m_systemDir.isEmpty() ? nullptr : m_systemDir.constData(); return !m_systemDir.isEmpty();
    case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY: *static_cast<const char **>(data) = m_systemDir.isEmpty() ? nullptr : m_systemDir.constData(); return !m_systemDir.isEmpty();
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *static_cast<const char **>(data) = m_saveDir.isEmpty() ? nullptr : m_saveDir.constData(); return !m_saveDir.isEmpty();
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: static_cast<retro_log_callback *>(data)->log = logCb; return true;
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME: m_noGame = *static_cast<const bool *>(data); return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE: *static_cast<unsigned *>(data) = RETRO_LANGUAGE_ENGLISH; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *static_cast<bool *>(data) = false; return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES:                                       // "Name; first|second": the first is the default
        for (const retro_variable *v = static_cast<const retro_variable *>(data); v && v->key; ++v) {
            const QString spec = QString::fromUtf8(v->value);
            const int semi = spec.indexOf(QLatin1Char(';'));
            const QString first = spec.mid(semi + 1).trimmed().section(QLatin1Char('|'), 0, 0).trimmed();
            m_options.insert(QString::fromUtf8(v->key), first.toUtf8());
        }
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto *v = static_cast<retro_variable *>(data);
        const QString key = QString::fromUtf8(v->key);
        if (!m_options.contains(key)) { v->value = nullptr; return false; }
        m_optionValues[key] = m_options.value(key);
        v->value = m_optionValues[key].constData();
        return true;
    }
    case RETRO_ENVIRONMENT_SET_GEOMETRY: return true;
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
        const auto *av = static_cast<const retro_system_av_info *>(data);
        if (av->timing.fps > 1) m_fps = av->timing.fps;
        if (av->timing.sample_rate > 1000) m_sampleRate = av->timing.sample_rate;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_HW_RENDER: m_needsHardware = true; return false;       // drawing with the graphics card: not supported yet
    case RETRO_ENVIRONMENT_SET_ROTATION:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
    case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
    case RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE:
        return true;
    default: return false;                                                      // anything else is "not supported": cores handle that
    }
}

} // namespace hop
