// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Launcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>

namespace hop {

bool Launcher::inSandbox()
{
#if defined(Q_OS_ANDROID)
    return true;                                               // a phone cannot start desktop programs
#else
    return QFileInfo::exists(QStringLiteral("/.flatpak-info")) || !qEnvironmentVariable("FLATPAK_ID").isEmpty();
#endif
}

QString Launcher::sandboxMessage()
{
#if defined(Q_OS_ANDROID)
    return QStringLiteral("a phone cannot start desktop programs");
#else
    return QStringLiteral("this build of hop-tunes runs inside a sandbox (Flatpak) and cannot start other programs. use the AppImage or the native build to launch programs from here");
#endif
}

QString Launcher::problemWith(const QString &program)
{
    if (program.isEmpty() || QDir::isRelativePath(program)) return QStringLiteral("the program's location is not a full path");
    const QFileInfo fi(program);
    if (!fi.exists()) return QStringLiteral("that program is not there any more (moved, renamed or on a drive that is not plugged in)");
    if (!fi.isFile()) return QStringLiteral("that is a folder, not a program");
    if (!fi.isExecutable()) {
#if defined(Q_OS_WIN)
        return QStringLiteral("windows does not treat that file as a program");
#else
        return QStringLiteral("that file is not marked as a program yet: allow executing it (in your file manager: properties, permissions, \"allow executing as a program\"), then try again. hop-tunes does not change your files");
#endif
    }
    return {};
}

QStringList Launcher::cleanEnvironment(const QStringList &env, const QString &appDir)
{
    if (appDir.isEmpty()) return env;
    static const QStringList runtimeOnly = {QStringLiteral("APPIMAGE"), QStringLiteral("APPDIR"), QStringLiteral("ARGV0"), QStringLiteral("OWD")};
    const QString sep(QDir::listSeparator());
    const QString prefix = QDir::cleanPath(appDir);
    QStringList out;
    for (const QString &entry : env) {
        const int eq = entry.indexOf(QLatin1Char('='));
        if (eq <= 0) { out << entry; continue; }
        const QString key = entry.left(eq), value = entry.mid(eq + 1);
        if (runtimeOnly.contains(key)) continue;
        if (!value.contains(prefix)) { out << entry; continue; }
        QStringList kept;
        for (const QString &part : value.split(sep)) {
            const QString clean = QDir::cleanPath(part);
            if (clean == prefix || clean.startsWith(prefix + QLatin1Char('/'))) continue;     // a path inside the AppImage
            kept << part;
        }
        if (!kept.isEmpty() && !(kept.size() == 1 && kept.first().isEmpty())) out << key + QLatin1Char('=') + kept.join(sep);
        // (a variable that held only AppImage paths goes away completely)
    }
    return out;
}

namespace {

bool startForReal(const Launcher::Request &r, QString *error)
{
    QProcess p;
    p.setProgram(r.program);
    p.setArguments(r.args);
    p.setWorkingDirectory(r.workDir.isEmpty() ? QFileInfo(r.program).absolutePath() : r.workDir);
    const QStringList clean = Launcher::cleanEnvironment(QProcessEnvironment::systemEnvironment().toStringList(), qEnvironmentVariable("APPDIR"));
    QProcessEnvironment env;
    for (const QString &e : clean) {
        const int eq = e.indexOf(QLatin1Char('='));
        if (eq > 0) env.insert(e.left(eq), e.mid(eq + 1));
    }
    p.setProcessEnvironment(env);
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    if (!p.startDetached()) {
        if (error) *error = QStringLiteral("it did not start: %1").arg(p.errorString());
        return false;
    }
    return true;
}

} // namespace

QString Launcher::launch(const Request &request, const Backend &backend)
{
    if (inSandbox() && !backend) return sandboxMessage();
    const QString why = problemWith(request.program);
    if (!why.isEmpty()) return why;
    QString error;
    const bool ok = backend ? backend(request, &error) : startForReal(request, &error);
    if (ok) return {};
    return error.isEmpty() ? QStringLiteral("it did not start") : error;
}

} // namespace hop
