// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

namespace hop {

// The libretro cores Hop-tunes knows by name: for each of its game systems a short list of cores, best first. The facts (licence, whether a
// core draws with the graphics card, which BIOS files it wants) come from libretro's own core information files (libretro-core-info).
// Nothing here is downloaded or shipped: the person asks for a core, and it comes from libretro's build server.
struct CoreInfo {
    QString id;            // the file stem without "_libretro": "mgba"
    QString name;          // "mGBA"
    QString system;        // Hop-tunes' system key ("gba"); one core can serve several systems, so it is listed once per system
    QString licence;       // "MPLv2.0"
    bool freeLicence = true;   // false: "non-commercial" licences (fine to use at home, not free software)
    bool needsGpu = false; // draws with the graphics card: Hop-tunes cannot run it yet
    QString bios;          // plain words about the BIOS files it wants ("" when none)
    QString note;          // one line for the person
};

namespace CoreCatalog {
QList<CoreInfo> all();
QList<CoreInfo> forSystem(const QString &system);   // best first
const CoreInfo *byId(const QString &id);
QStringList systems();                              // the systems that have at least one core
// "linux/x86_64" "windows/x86_64" ... for this build, "" where libretro builds none for it (Android and others)
QString buildbotPlatform();
// https://buildbot.libretro.com/nightly/<platform>/latest/<id>_libretro.<so|dll>.zip, for ids that are in the catalog only
QUrl downloadUrl(const QString &id);
QString libraryFileName(const QString &id);         // "mgba_libretro.so"
}

} // namespace hop
