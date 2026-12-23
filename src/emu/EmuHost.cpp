// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/EmuHost.h"

#include "emu/EmuPaths.h"
#include "emu/LibretroCore.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#if defined(Q_OS_WIN)
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace hop {

QByteArray EmuProtocol::encode(quint8 type, const QByteArray &payload)
{
    QByteArray m;
    m.reserve(5 + payload.size());
    m.append(char(type));
    const quint32 n = quint32(payload.size());
    for (int i = 0; i < 4; ++i) m.append(char((n >> (8 * i)) & 0xFF));
    m.append(payload);
    return m;
}

bool EmuProtocol::take(QByteArray &buf, quint8 *type, QByteArray *payload, bool *corrupt)
{
    if (buf.size() < 5) return false;
    quint32 n = 0;
    for (int i = 0; i < 4; ++i) n |= quint32(quint8(buf[1 + i])) << (8 * i);
    if (n > kMaxPayload) { if (corrupt) *corrupt = true; return false; }
    if (quint32(buf.size()) < 5 + n) return false;
    *type = quint8(buf[0]);
    *payload = buf.mid(5, int(n));
    buf.remove(0, int(5 + n));
    return true;
}

namespace {
int s_out = -1;                                              // the real standard output, kept for the protocol (a core's own printing goes to stderr)
std::mutex s_outLock;

bool writeAll(const QByteArray &b)
{
    std::lock_guard<std::mutex> l(s_outLock);
    int done = 0;
    while (done < b.size()) {
#if defined(Q_OS_WIN)
        const int n = _write(s_out, b.constData() + done, unsigned(b.size() - done));
#else
        const ssize_t n = ::write(s_out, b.constData() + done, size_t(b.size() - done));
#endif
        if (n <= 0) return false;                            // the window is gone
        done += int(n);
    }
    return true;
}
void send(quint8 type, const QByteArray &payload = {}) { writeAll(EmuProtocol::encode(type, payload)); }
void sendText(quint8 type, const QString &t) { send(type, t.toUtf8()); }
QByteArray readFile(const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
void writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly)) { f.write(bytes); f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner); f.commit(); }
}
} // namespace

int runEmulatorHost(int argc, char **argv)
{
    // argv: program --emulator-host <core file> <core id> <game file>
    if (argc < 5) return 2;
#if defined(Q_OS_WIN)
    _setmode(0, _O_BINARY); _setmode(1, _O_BINARY);
    s_out = _dup(1);
    _dup2(2, 1);
#else
    s_out = ::dup(1);
    ::dup2(2, 1);
#endif
    const QString corePath = QString::fromLocal8Bit(argv[2]), coreId = QString::fromLocal8Bit(argv[3]), game = QString::fromLocal8Bit(argv[4]);

    LibretroCore core;
    QString why;
    QDir().mkpath(EmuPaths::biosFolder());
    QDir().mkpath(EmuPaths::saveFolder() + QLatin1Char('/') + coreId);
    if (!core.load(corePath, &why)) { sendText(EmuProtocol::Failed, why); return 3; }
    core.setDirectories(EmuPaths::biosFolder(), EmuPaths::saveFolder() + QLatin1Char('/') + coreId);
    if (!core.loadGame(game, &why)) { sendText(EmuProtocol::Failed, why); return 4; }
    const QString ramPath = EmuPaths::savePathFor(coreId, game, QStringLiteral(".srm"));
    core.setSaveRam(readFile(ramPath));
    {
        QByteArray ready(16, '\0');
        const double fps = core.fps(), rate = core.sampleRate();
        std::memcpy(ready.data(), &fps, 8);
        std::memcpy(ready.data() + 8, &rate, 8);
        send(EmuProtocol::Ready, ready);
    }

    std::atomic<quint32> pad{0};
    std::atomic<bool> paused{false}, quit{false};
    std::atomic<int> command{0};
    std::thread reader([&] {                                  // the window's messages; no more of them (the window closed or died) means stop
        QByteArray buf;
        char chunk[4096];
        for (;;) {
#if defined(Q_OS_WIN)
            const int n = _read(0, chunk, sizeof chunk);
#else
            const ssize_t n = ::read(0, chunk, sizeof chunk);
#endif
            if (n <= 0) break;
            buf.append(chunk, int(n));
            quint8 type; QByteArray payload; bool corrupt = false;
            while (EmuProtocol::take(buf, &type, &payload, &corrupt)) {
                if (type == EmuProtocol::Pad && payload.size() >= 4) { quint32 v; std::memcpy(&v, payload.constData(), 4); pad = v; }
                else if (type == EmuProtocol::Pause && !payload.isEmpty()) paused = payload[0] != 0;
                else if (type == EmuProtocol::Command && payload.size() >= 4) { quint32 v; std::memcpy(&v, payload.constData(), 4); command = int(v); }
                else if (type == EmuProtocol::Quit) { quit = true; return; }
            }
            if (corrupt) break;
        }
        quit = true;
    });

    QElapsedTimer clock;
    clock.start();
    double next = 0;
    quint64 lastSerial = 0;
    QByteArray lastRam = core.saveRam();
    qint64 lastRamCheck = 0, lastAlive = 0;
    bool alive = true;
    while (!quit && alive) {
        const int cmd = command.exchange(0);
        if (cmd == 1) core.reset();
        else if (cmd >= 100 && cmd < 110) {
            const QByteArray st = core.saveState();
            if (st.isEmpty()) sendText(EmuProtocol::Message, QStringLiteral("this core cannot save states"));
            else { writeFile(EmuPaths::savePathFor(coreId, game, QStringLiteral(".state%1").arg(cmd - 100)), st); sendText(EmuProtocol::Message, QStringLiteral("state %1 saved").arg(cmd - 100)); }
        } else if (cmd >= 200 && cmd < 210) {
            const QByteArray st = readFile(EmuPaths::savePathFor(coreId, game, QStringLiteral(".state%1").arg(cmd - 200)));
            sendText(EmuProtocol::Message, st.isEmpty() ? QStringLiteral("no state %1 yet").arg(cmd - 200)
                                                         : core.loadState(st) ? QStringLiteral("state %1 loaded").arg(cmd - 200) : QStringLiteral("could not load state %1").arg(cmd - 200));
        }
        if (paused) { QThread::msleep(20); next = double(clock.nsecsElapsed()); if (clock.elapsed() - lastAlive > 500) { lastAlive = clock.elapsed(); alive = writeAll(EmuProtocol::encode(EmuProtocol::Alive, {})); } continue; }
        core.setPad(0, pad);
        core.run();
        if (core.frameSerial() != lastSerial && !core.frame().isNull()) {
            lastSerial = core.frameSerial();
            const QImage f = core.frame().convertToFormat(QImage::Format_RGB32);
            QByteArray p;
            p.reserve(8 + int(f.sizeInBytes()));
            const quint32 w = quint32(f.width()), h = quint32(f.height());
            p.append(reinterpret_cast<const char *>(&w), 4);
            p.append(reinterpret_cast<const char *>(&h), 4);
            for (int y = 0; y < f.height(); ++y) p.append(reinterpret_cast<const char *>(f.constScanLine(y)), f.width() * 4);
            alive = writeAll(EmuProtocol::encode(EmuProtocol::Frame, p));
        }
        const QByteArray a = core.takeAudio();
        if (!a.isEmpty() && alive) alive = writeAll(EmuProtocol::encode(EmuProtocol::Audio, a));
        if (clock.elapsed() - lastAlive > 500) { lastAlive = clock.elapsed(); alive = writeAll(EmuProtocol::encode(EmuProtocol::Alive, {})) && alive; }
        next += 1e9 / core.fps();
        const double now = double(clock.nsecsElapsed());
        if (next - now > 1e6) QThread::usleep(ulong((next - now) / 1000.0));
        else if (now - next > 2e8) next = now;                   // far behind (a slow computer): do not try to catch up all of it
        if (clock.elapsed() - lastRamCheck > 15000) {            // keep the game's own save every so often, when it changed
            lastRamCheck = clock.elapsed();
            const QByteArray ram = core.saveRam();
            if (!ram.isEmpty() && ram != lastRam) { writeFile(ramPath, ram); lastRam = ram; }
        }
    }
    const QByteArray ram = core.saveRam();
    if (!ram.isEmpty() && ram != lastRam) writeFile(ramPath, ram);
    core.unloadGame();
    quit = true;
    if (reader.joinable()) { reader.detach(); }                // it may be waiting for input that never comes: the process ends anyway
    return 0;
}

} // namespace hop
