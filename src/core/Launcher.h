// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QString>
#include <QUrl>
#include <QVariantMap>
#include <QList>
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
        QStringList env;       // extra "NAME=value" entries added to the clean environment (names: capital letters, digits, _)
    };
    // What actually starts the program: replaced in tests so nothing is really run. Returns false and fills `error` on failure.
    using Backend = std::function<bool(const Request &, QString *error)>;

    // steam://rungameid/<digits> for a Steam game's id, or an empty URL when the id is not plain digits (nothing else is ever put into the address)
    static QUrl steamUrl(const QString &appId);
    // An emulator's arguments from a template like `-f "{rom}" --fullscreen`: split like a shell would split words and quotes, but nothing else a shell
    // does ($, ;, |, `...`, ~, globs, redirects) happens: those characters stay plain characters of one argument. "{rom}" becomes the game's file
    // wherever it stands (a path with spaces stays one argument). `ok` is false (and the list empty) for a template without {rom}, with an unclosed
    // quote, or with more than 40 arguments.
    static QStringList splitTemplate(const QString &tmpl, const QString &rom, bool *ok, QString *why = nullptr);
    // Known emulators as starting points: {name, systems, program (what to look for), template, note}. Guesses from each emulator's documentation:
    // the person checks them against their version.
    static QList<QVariantMap> emulatorPresets(const QString &system);
    // Emulators already on this computer, found the way the system lists programs: the applications menu's launchers (.desktop files: normal packages,
    // AppImages that were integrated, and Flatpak apps, which are started as `flatpak run <id>`). Only emulators Hop-tunes knows by name are listed.
    // [{name, kind: "flatpak"|"menu", program (absolute), args (what goes before the game's arguments), label, preset (the matching preset's name), template}]
    // `dirs` is where to look (the real ones unless a test gives its own); nothing is run or read except those small text files.
    static QList<QVariantMap> installedEmulators(const QString &system, const QStringList &dirs = {});
    static QStringList menuDirectories();
    // "flatpak run <id>" needs a valid application id
    static bool validFlatpakId(const QString &id);
    // A file the person picked that is a program but is not marked as one yet (a download from a browser has no "run" permission): true when the only thing
    // missing is that mark. Never true on Windows (there the file's kind decides).
    static bool needsExecBit(const QString &program);
    // Marks that one file as runnable by its owner (nobody else), because the person said so. Only a regular file they own that really is a program
    // (a compiled program or a script that names its interpreter): anything else is refused. "" = done, else a plain sentence.
    static QString makeRunnable(const QString &program);
    static bool inSandbox();                                   // running inside Flatpak (or another sandbox that has no host access)
    static QString sandboxMessage();                           // a plain sentence for the person when inSandbox()
    // "" when `program` can be launched, else a plain sentence saying why not (what the person should do about it)
    static QString problemWith(const QString &program);
    // The environment a launched program gets: `env` ("KEY=value" strings) without what the AppImage runtime added (APPIMAGE, APPDIR, ARGV0, OWD,
    // and every path under `appDir` in the other variables). With an empty `appDir` nothing is removed.
    static QStringList cleanEnvironment(const QStringList &env, const QString &appDir);
    // Checks the request, then hands it to the backend (the real one unless a test gave another). "" on success, else why not.
    static QString launch(const Request &request, const Backend &backend = {});
    // The same checks and the same clean environment, but it waits until the program ends and gives its exit code (a game Steam started through
    // `hop-tunes --play-recomp` must stay alive while the game runs, or Steam thinks the game has ended). "" when it ran (whatever its exit code),
    // else why it could not start. Never used from the window: only by the command-line mode that has no window at all.
    static QString runAndWait(const Request &request, int *exitCode);
};

} // namespace hop
