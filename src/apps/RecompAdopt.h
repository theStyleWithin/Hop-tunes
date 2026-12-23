// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace hop {

// Recomps that RecompLauncher already installed on this computer, so they are not downloaded again. RecompLauncher keeps what it installed in
// library.json in its own data folder. Only the list of installed recomps is read from that file (id, folder, program, release): its settings, accounts
// and play history are never looked at, kept or sent anywhere. The recomps stay where they are (nothing is copied or moved), and Hop-tunes never deletes
// those folders.
namespace RecompAdopt {

struct Found {
    QString id, name, repo, tag, asset, sha256;
    QString folder;                  // absolute, an existing folder
    QString exe;                     // relative to folder ("" when no program was found)
    bool verified = false;
};

// Where RecompLauncher keeps its library.json on this computer (normal, Flatpak, macOS and Windows places): only the files that exist. The arguments are
// given by tests; the real places when empty.
QStringList libraryFiles(const QString &home = QString(), const QString &dataHome = QString(), const QString &appData = QString());
// The installed recomps in one library.json (at most 64 MB), each checked: a safe id, a real folder, a release name that is a plain name, a program that
// is inside the folder. Entries that are not usable are left out. `why` says what is wrong with the file itself ("" when it was read).
QList<Found> readLibrary(const QString &file, QString *why = nullptr);

// Only the folder RecompLauncher installed one game into (from its library.json), without looking inside it: "" when the file does not name it, the
// path is not a plain absolute folder, or the folder is missing or a link. Cheap enough to ask when a page opens.
QString folderOfGame(const QString &libraryJson, const QString &id);

} // namespace RecompAdopt
} // namespace hop
