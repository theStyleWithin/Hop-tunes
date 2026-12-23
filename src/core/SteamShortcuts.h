// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace hop {

// Adds Hop-tunes to Steam as a "non-Steam game" by writing one entry into Steam's own shortcuts file (userdata/<id>/config/shortcuts.vdf, a small
// binary format). Only that file is touched, only by adding an entry (the others are kept as they were), a copy of the file as it was is kept next to
// it first, and nothing is written while Steam is running (Steam rewrites the file when it closes, which would undo or damage the change).
// Nothing here uses the network.
namespace SteamShortcuts {

struct Entry {
    QString name;          // "Hop-tunes"
    QString exe;           // absolute path of the program (a path with spaces is quoted for Steam)
    QString startDir;      // its folder
    QString icon;          // an image file, or ""
    QString launchOptions;
};

// Steam's id for a shortcut (what its cover and controller settings are filed under): crc32 of the quoted exe and the name, top bit set
quint32 shortcutAppId(const QString &exe, const QString &name);

// The shortcut files of every Steam account found under the given Steam folders (`config/shortcuts.vdf`, existing or not yet created).
// With no folders given, the usual places: ~/.local/share/Steam, ~/.steam/steam, the Flatpak Steam, and on Windows the Steam install folder.
QStringList shortcutFiles(const QStringList &steamRoots = {});
QStringList defaultSteamRoots();

// true when a program called "steam" (or Steam's Windows program) is running on this computer
bool steamRunning();

// Adds the entry to one shortcuts file (creating it if missing). "" = added; otherwise a plain sentence for the person.
// `*already` is set when an entry with the same program and name exists (nothing is written then).
QString addTo(const QString &file, const Entry &e, bool *already = nullptr);

// Reading, for tests and for "is it there already": the entries of a shortcuts file as {name, exe, startDir, launchOptions}
QList<QVariantMap> read(const QByteArray &data, bool *ok = nullptr);

} // namespace SteamShortcuts
} // namespace hop
