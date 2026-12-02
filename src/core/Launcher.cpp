// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Launcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>

namespace hop {

QUrl Launcher::steamUrl(const QString &appId)
{
    if (appId.isEmpty() || appId.size() > 12) return {};
    for (const QChar c : appId) if (c < QLatin1Char('0') || c > QLatin1Char('9')) return {};
    return QUrl(QStringLiteral("steam://rungameid/") + appId);
}

QStringList Launcher::splitTemplate(const QString &tmpl, const QString &rom, bool *ok, QString *why)
{
    auto fail = [&](const QString &w) { if (ok) *ok = false; if (why) *why = w; return QStringList(); };
    QStringList out;
    QString cur;
    bool have = false, sawRom = false;
    QChar quote;                                              // the quote that is open ('\0' = none)
    const QString key = QStringLiteral("{rom}");
    for (int i = 0; i < tmpl.size(); ++i) {
        const QChar c = tmpl.at(i);
        if (!quote.isNull()) {
            if (c == quote) { quote = QChar(); continue; }
            if (c == QLatin1Char('\\') && quote == QLatin1Char('"') && i + 1 < tmpl.size() && (tmpl.at(i + 1) == QLatin1Char('"') || tmpl.at(i + 1) == QLatin1Char('\\'))) { cur += tmpl.at(++i); continue; }
        } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) { quote = c; have = true; continue; }
        else if (c.isSpace()) { if (have) { out << cur; cur.clear(); have = false; } continue; }
        else if (c == QLatin1Char('\\') && i + 1 < tmpl.size() && (tmpl.at(i + 1).isSpace() || tmpl.at(i + 1) == QLatin1Char('"') || tmpl.at(i + 1) == QLatin1Char('\'') || tmpl.at(i + 1) == QLatin1Char('\\'))) { cur += tmpl.at(++i); have = true; continue; }
        if (tmpl.mid(i, key.size()) == key) { cur += rom; i += key.size() - 1; sawRom = true; have = true; continue; }
        cur += c; have = true;
    }
    if (!quote.isNull()) return fail(QStringLiteral("a quote is not closed"));
    if (have) out << cur;
    if (!sawRom) return fail(QStringLiteral("the arguments need {rom} where the game's file goes"));
    if (out.size() > 40) return fail(QStringLiteral("that is a lot of arguments (40 at most)"));
    if (ok) *ok = true;
    if (why) why->clear();
    return out;
}

QList<QVariantMap> Launcher::emulatorPresets(const QString &system)
{
    struct P { const char *name; const char *systems; const char *program; const char *tmpl; const char *note; };
    static const P table[] = {
        {"RetroArch", "nes snes gb gbc gba genesis mastersystem gamegear n64 psx pce atari2600 atari7800 ngp segacd saturn dreamcast", "retroarch",
         "-f -L /path/to/the_core.so \"{rom}\"", "RetroArch needs the path of a core for the system: replace /path/to/the_core.so"},
        {"mGBA", "gb gbc gba", "mgba-qt", "-f \"{rom}\"", ""},
        {"Dolphin", "gamecube wii", "dolphin-emu", "-b -e \"{rom}\"", ""},
        {"PCSX2", "ps2", "pcsx2-qt", "-batch -fullscreen -- \"{rom}\"", ""},
        {"DuckStation", "psx", "duckstation-qt", "-batch -fullscreen -- \"{rom}\"", ""},
        {"RPCS3", "ps3", "rpcs3", "\"{rom}\"", ""},
        {"PPSSPP", "psp", "PPSSPPSDL", "\"{rom}\"", ""},
        {"Cemu", "wiiu", "cemu", "-f -g \"{rom}\"", ""},
        {"melonDS", "nds", "melonDS", "\"{rom}\"", ""},
        {"Azahar / Citra", "3ds", "azahar", "\"{rom}\"", "the program may be called citra-qt or azahar"},
        {"Ryujinx / Eden", "switch", "Ryujinx", "\"{rom}\"", "Nintendo Switch emulators differ a lot: check yours"},
    };
    QList<QVariantMap> out;
    for (const P &p : table) {
        const QStringList sys = QString::fromLatin1(p.systems).split(QLatin1Char(' '));
        if (!system.isEmpty() && !sys.contains(system)) continue;
        out.append(QVariantMap{{QStringLiteral("name"), QString::fromLatin1(p.name)}, {QStringLiteral("systems"), sys}, {QStringLiteral("program"), QString::fromLatin1(p.program)},
                               {QStringLiteral("template"), QString::fromLatin1(p.tmpl)}, {QStringLiteral("note"), QString::fromLatin1(p.note)}});
    }
    return out;
}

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
