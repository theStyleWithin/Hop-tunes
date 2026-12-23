// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QString>

namespace hop {

// Putting a downloaded core where Hop-tunes keeps them. libretro serves a core as a small zip holding one library file.
namespace CoreInstall {
// Where cores live on this computer (inside Hop-tunes' own data folder, never in a profile or an export)
QString folder();
// The single library file inside a zip (stored or deflated, checked against its CRC). *name is its plain file name; "" and why on a problem:
// not a zip, no library in it, a name with folders, too big, damaged.
QByteArray libraryFromZip(const QByteArray &zip, QString *name, QString *why);
// Check a library is something to load: for a core in the catalog its file name must be that core's, and it must look like a program of this system
// (ELF on Linux, MZ on Windows). "" when fine, else why not.
QString problemWithLibrary(const QString &id, const QByteArray &library, const QString &fileName);
// Keep the zip's library as <folder>/<id>_libretro.<so|dll> (written to a temporary name and renamed). "" when done, else why not.
QString install(const QString &id, const QByteArray &zip, const QString &dir = {});
QString installedPath(const QString &id, const QString &dir = {});   // "" when not installed
QStringList installedIds(const QString &dir = {});
bool remove(const QString &id, const QString &dir = {});
}

} // namespace hop
