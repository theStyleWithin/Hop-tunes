# Third-party notices

Hop-tunes is licensed under the GNU General Public License v3.0 or later (see `LICENSE`).
It uses, and the AppImage and Flatpak builds include, the following open-source software.
All are used unmodified, as shared libraries or bundled assets.

| Component | License | Use | Source |
|---|---|---|---|
| Qt 6 (Core, Gui, Qml, Quick, Quick Controls 2, DBus, Wayland and XCB platform plugins) | LGPL-3.0 | user interface | https://code.qt.io |
| GStreamer 1.x and gst-plugins-base / good / ugly, gst-libav | LGPL-2.1-or-later | audio decoding and playback | https://gstreamer.freedesktop.org |
| FFmpeg (through gst-libav) | LGPL-2.1-or-later | AAC, WMA and other decoders | https://ffmpeg.org |
| libmpv (mpv) | LGPL-2.1-or-later or GPL-2.0-or-later, depending on how it was built | primary video playback engine | https://mpv.io |
| llama.cpp (`llama-server`, built unmodified, CPU only) | MIT | Notesy's offline chat engine, run as a separate program beside the app and spoken to on this computer only | https://github.com/ggml-org/llama.cpp |
| Vosk (`libvosk`) and the small English speech model vosk-model-small-en-us-0.15 | Apache-2.0 | voice commands: turns what you say into words on this computer, in memory, with nothing recorded or sent | https://alphacephei.com/vosk |
| TagLib | LGPL-2.1 / MPL-1.1 | reading tags and cover art | https://taglib.org |
| SQLite | Public domain | track index and profile data | https://sqlite.org |
| GLib / GIO | LGPL-2.1-or-later | MPRIS over D-Bus | https://gitlab.gnome.org/GNOME/glib |
| Jost font (300, 400, 500) | SIL Open Font License 1.1 (`assets/fonts/OFL.txt`) | interface font | https://github.com/indestructible-type/Jost |

The AppImage also contains the shared libraries these depend on (for example libpng,
libjpeg, FreeType, HarfBuzz, libxcb). Each keeps its own license; the AppImage's
`usr/share/doc` folder, where present, carries their copyright files. LGPL libraries are
dynamically linked, so they can be replaced: extract the AppImage with
`--appimage-extract` and swap the `.so` files in `usr/lib`.

## Trademarks

Zune and Microsoft are trademarks of Microsoft Corporation. Hop-tunes is an independent,
clean-room project inspired by how the Zune software organised music. It contains no
Microsoft code, artwork, fonts or other assets and is not affiliated with or endorsed by
Microsoft.

## libwebp

Kick sends its pictures as WebP. Hop-tunes reads them with [libwebp](https://developers.google.com/speed/webp) (Google, BSD 3-clause licence),
linked from the system on desktop and built statically into the Android app, so the pictures do not depend on Qt's optional WebP plugin.

## OpenSSL on Android

The Android app bundles OpenSSL 3 (`libssl_3.so`, `libcrypto_3.so`), Apache License 2.0, built from the OpenSSL project's source (or
the equivalent from [KDAB/android_openssl](https://github.com/KDAB/android_openssl)), so that Qt can make secure connections for
the networked apps. Builds without the networked apps do not contain it.

## Kick app: references

The Kick app (an app inside Hop-tunes that browses and watches live streams on kick.com) contains no code from other projects. Its
understanding of kick.com's website addresses and of how its live chat is delivered comes from reading, and from testing against, the
GPL-3.0 projects [kickNX](https://github.com/j2k-lab/kickNX) by j2k, [twiNX](https://github.com/DomazinUS/twiNX) by DomazinUS and
[Switchfin](https://github.com/dragonflylee/switchfin) by dragonflylee, which we thank. Hop-tunes is an independent project and is not
affiliated with or endorsed by Kick.

## SteamGridDB

The game shelf can, only when the person allows it and gives their own key, search [SteamGridDB](https://www.steamgriddb.com) for cover pictures and keep
the one they pick as a copy on their own computer. SteamGridDB is a trademark of its owners; Hop-tunes is an independent project and is not
affiliated with or endorsed by SteamGridDB, Valve, Steam or GOG. The covers belong to their artists and are shown and kept only for the person's own
shelf. Hop-tunes contains no code from SteamGridDB.

## RetroArch controller profiles and libretro core information (data, not code)
The button layouts that Hop-tunes uses for DualShock 4, DualSense, Switch Pro, the Bluetooth Xbox Wireless Controller and the 8BitDo Pro 3 on Linux
(`src/game/Gamepad.h`) were worked out from the RetroArch joypad profiles (the `retroarch-joypad-autoconfig` project, MIT licence, by the libretro and
RetroArch contributors). The extra game file types Hop-tunes recognises (for example SNES `.swc`, Game Boy `.dmg`, GBA `.agb`) were taken from libretro's
core information files. Only small tables of facts (button numbers, file extensions) are used; no files from those projects are included, and Hop-tunes is
not affiliated with or endorsed by libretro or RetroArch. The licence text of those projects was not available while this notice was written, so
it still has to be checked against their repositories before release.

## libretro.h (third_party/libretro/libretro.h)
The libretro interface header, MIT licence, Copyright (C) 2010-2024 The RetroArch team. Hop-tunes uses it to load libretro cores
(the emulators RetroArch uses). The cores themselves are separate programs with their own licences (some are not free for commercial
use); Hop-tunes ships none: the person downloads the ones they want.
