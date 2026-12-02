// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>
#include <functional>

namespace hop {

// Starts another program on this computer for the person (a program they dragged onto the apps page; later, games). The rules are the same
// everywhere, so they live here and nowhere else:
//   * never through a shell: the program and its arguments go to the system exactly as given, so a name with ";" or "$(...)" in it is only a name;
//   * the program must be an absolute path to an existing file that can be run (nothing is searched on PATH, nothing is made executable for them);
//   * the program does not inherit what Hop-tunes' own AppImage added to the environment (its libraries and plugin paths would break the other
//     program);
//   * it is started detached: closing Hop-tunes does not close it, and Hop-tunes does not read its output.
// A sandbox (Flatpak) cannot start programs outside itself: inSandbox() says so, and callers do not offer what cannot work.
class Launcher {
public:
    struct Request {
        QString program;       // absolute path
        QStringList args;
        QString workDir;       // "" = the program's own folder
    };
    // What actually starts the program: replaced in tests so nothing is really run. Returns false and fills `error` on failure.
    using Backend = std::function<bool(const Request &, QString *error)>;

    static bool inSandbox();                                   // running inside Flatpak (or another sandbox that has no host access)
    static QString sandboxMessage();                           // a plain sentence for the person when inSandbox()
    // "" when `program` can be launched, else a plain sentence saying why not (what the person should do about it)
    static QString problemWith(const QString &program);
    // The environment a launched program gets: `env` ("KEY=value" strings) without what the AppImage runtime added (APPIMAGE, APPDIR, ARGV0, OWD,
    // and every path under `appDir` in the other variables). With an empty `appDir` nothing is removed.
    static QStringList cleanEnvironment(const QStringList &env, const QString &appDir);
    // Checks the request, then hands it to the backend (the real one unless a test gave another). "" on success, else why not.
    static QString launch(const Request &request, const Backend &backend = {});
};

} // namespace hop
