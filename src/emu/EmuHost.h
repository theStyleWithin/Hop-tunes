// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QString>

namespace hop {

// A libretro core is somebody else's native code, so it never runs inside the Hop-tunes window: each game runs in a helper process (the
// same program, started with `--emulator-host`) that talks to the window over its standard input and output. If a core crashes or hangs,
// only the helper goes: the window says so, and the music, the library and everything else carry on.
//
// The messages are  [type: 1 byte][length: 4 bytes, little endian][payload]
namespace EmuProtocol {
// helper -> window
enum Out : quint8 { Ready = 1, Frame = 2, Audio = 3, Message = 4, Failed = 5, Alive = 6 };
//   Ready: fps (double), sampleRate (double)     Frame: width, height (u32 each), then width*height*4 bytes (RGB32)
//   Audio: 16-bit stereo samples                  Message / Failed: UTF-8 text      Alive: nothing (twice a second: a core stuck inside a frame sends none)
// window -> helper
enum In : quint8 { Pad = 1, Pause = 2, Command = 3, Quit = 4 };
//   Pad: bits (u32)   Pause: 0 or 1 (u8)   Command: 1 reset, 100+n save state n, 200+n load state n (u32)   Quit: nothing
QByteArray encode(quint8 type, const QByteArray &payload);
// Takes the complete messages off the front of `buffer`; false once there is a corrupt length (the caller drops the helper).
bool take(QByteArray &buffer, quint8 *type, QByteArray *payload, bool *corrupt);
constexpr quint32 kMaxPayload = 64u * 1024 * 1024;
}

// What `hop-tunes --emulator-host <core file> <core id> <game file>` does. Returns the process's exit code.
int runEmulatorHost(int argc, char **argv);

} // namespace hop
