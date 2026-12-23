// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QLibrary>
#include <QString>
#include <QStringList>

namespace hop {

// Hop-tunes as its own libretro front end: it loads the same "cores" RetroArch uses (one emulator per file, libretro.h is MIT)
// and runs them itself, so there is no RetroArch to install. A core is a shared library the person downloaded (never shipped
// in the program); this class only talks to it through the libretro C interface and never starts a process.
//
// Software-rendered cores (most of them: NES, SNES, Game Boy, GBA, Mega Drive, PlayStation, ...) work. Cores that need the
// graphics card to draw (a hardware-render core, e.g. Nintendo 64 with a GL plugin) say so plainly instead of failing quietly.
// The libretro interface has no "user data" pointer, so one core runs at a time and only from one thread.
class LibretroCore {
public:
    LibretroCore();
    ~LibretroCore();
    LibretroCore(const LibretroCore &) = delete;
    LibretroCore &operator=(const LibretroCore &) = delete;

    // The core's file (a .so, .dll or .dylib). False, and why, when it is not a libretro core Hop-tunes can use.
    bool load(const QString &corePath, QString *why);
    bool loaded() const { return m_loaded; }
    QString name() const { return m_name; }            // "Snes9x"
    QString version() const { return m_version; }
    QStringList extensions() const { return m_extensions; }   // lower case, no dots
    bool needsFullPath() const { return m_needFullpath; }
    bool canRunWithoutGame() const { return m_noGame; }

    // folders the core may use: BIOS files (system) and its save files
    void setDirectories(const QString &system, const QString &save);
    // Start a game (an empty path starts a core that needs none). False, and why.
    bool loadGame(const QString &gamePath, QString *why);
    bool gameLoaded() const { return m_gameLoaded; }
    void unloadGame();                                  // saves nothing by itself: see saveRam()

    double fps() const { return m_fps; }
    double sampleRate() const { return m_sampleRate; }
    QSize size() const { return m_frame.size(); }
    // One frame of game time. Afterwards frame() is the picture and takeAudio() the sound (16-bit stereo) made meanwhile.
    void run();
    QImage frame() const { return m_frame; }
    quint64 frameSerial() const { return m_frameSerial; }      // changes whenever the core drew a new picture
    QByteArray takeAudio();
    // The pad on port 0 or 1, as bits: 1 << RETRO_DEVICE_ID_JOYPAD_* (see padBit)
    void setPad(int port, quint32 bits) { if (port >= 0 && port < 2) m_pad[port] = bits; }
    static quint32 padBit(const QString &button);       // "up" "down" "left" "right" "a" "b" "x" "y" "l" "r" "l2" "r2" "l3" "r3" "start" "select"; 0 if unknown

    // save states and the game's own save memory (a battery save)
    QByteArray saveState() const;
    bool loadState(const QByteArray &state);
    QByteArray saveRam() const;
    void setSaveRam(const QByteArray &ram);
    void reset();

    QString lastLog() const { return m_log.join(QLatin1Char('\n')); }   // what the core said (the last lines), for the diagnostics log

    // used by the C callbacks
    bool environment(unsigned cmd, void *data);
    void video(const void *data, unsigned w, unsigned h, size_t pitch);
    void audio(const qint16 *samples, size_t frames);
    qint16 input(unsigned port, unsigned device, unsigned index, unsigned id) const;
    void log(int level, const QString &line);

private:
    void unloadCore();
    template <class F> F sym(const char *name) { return reinterpret_cast<F>(m_lib.resolve(name)); }

    QLibrary m_lib;
    bool m_loaded = false, m_gameLoaded = false, m_noGame = false, m_needFullpath = false, m_needsHardware = false;
    QString m_name, m_version, m_system, m_save, m_failure;
    QStringList m_extensions, m_log;
    QByteArray m_gameData, m_systemDir, m_saveDir, m_gamePathUtf8;
    QHash<QString, QByteArray> m_options;               // the core's settings (name -> value): its own defaults
    QHash<QString, QByteArray> m_optionValues;          // kept so the pointers handed to the core stay valid
    int m_pixelFormat = 0;                              // RETRO_PIXEL_FORMAT_*
    double m_fps = 60.0, m_sampleRate = 44100.0;
    QImage m_frame;
    quint64 m_frameSerial = 0;
    QByteArray m_audio;
    quint32 m_pad[2] = {0, 0};

    // the core's functions
    struct Api;
    Api *m_api = nullptr;
};

} // namespace hop
