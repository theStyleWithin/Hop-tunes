// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "core/Launcher.h"
#if !defined(Q_OS_WIN)
#include <unistd.h>
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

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
    struct P { const char *name; const char *systems; const char *program; const char *tmpl; const char *note; const char *match; };
    static const P table[] = {
        {"RetroArch", "nes snes gb gbc gba genesis mastersystem gamegear n64 psx pce atari2600 atari7800 ngp segacd saturn dreamcast", "retroarch",
         "-f -L /path/to/the_core.so \"{rom}\"", "RetroArch needs the path of a core for the system: replace /path/to/the_core.so", "retroarch"},
        {"mGBA", "gb gbc gba", "mgba-qt", "-f \"{rom}\"", "", "mgba"},
        {"Dolphin", "gamecube wii", "dolphin-emu", "-b -e \"{rom}\"", "", "dolphin"},
        {"PCSX2", "ps2", "pcsx2-qt", "-batch -fullscreen -- \"{rom}\"", "", "pcsx2"},
        {"DuckStation", "psx", "duckstation-qt", "-batch -fullscreen -- \"{rom}\"", "", "duckstation"},
        {"RPCS3", "ps3", "rpcs3", "\"{rom}\"", "", "rpcs3"},
        {"PPSSPP", "psp", "PPSSPPSDL", "\"{rom}\"", "", "ppsspp"},
        {"Cemu", "wiiu", "cemu", "-f -g \"{rom}\"", "", "cemu"},
        {"melonDS", "nds", "melonDS", "\"{rom}\"", "", "melonds"},
        {"Azahar / Citra", "3ds", "azahar", "\"{rom}\"", "the program may be called citra-qt or azahar", "azahar citra"},
        {"Ryujinx / Eden", "switch", "Ryujinx", "\"{rom}\"", "Nintendo Switch emulators differ a lot: check yours", "ryujinx eden"},
    };
    QList<QVariantMap> out;
    for (const P &p : table) {
        const QStringList sys = QString::fromLatin1(p.systems).split(QLatin1Char(' '));
        if (!system.isEmpty() && !sys.contains(system)) continue;
        out.append(QVariantMap{{QStringLiteral("match"), QString::fromLatin1(p.match)}, {QStringLiteral("name"), QString::fromLatin1(p.name)}, {QStringLiteral("systems"), sys}, {QStringLiteral("program"), QString::fromLatin1(p.program)},
                               {QStringLiteral("template"), QString::fromLatin1(p.tmpl)}, {QStringLiteral("note"), QString::fromLatin1(p.note)}});
    }
    return out;
}

bool Launcher::validFlatpakId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]+(\\.[A-Za-z0-9_-]+){2,6}$"));
    return id.size() <= 120 && re.match(id).hasMatch();
}

QStringList Launcher::menuDirectories()
{
    QStringList d = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);          // the user's own and every XDG data dir
    d << QStringLiteral("/var/lib/flatpak/exports/share/applications")
      << QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications");
    d.removeDuplicates();
    return d;
}

namespace {
// the words of a .desktop Exec line (quotes group; nothing else is interpreted), without the field codes (%f, %U ...)
QStringList execWords(const QString &exec)
{
    bool ok = false;
    QStringList w = Launcher::splitTemplate(exec + QStringLiteral(" {rom}"), QString(), &ok);
    if (!ok) return {};
    w.removeLast();
    QStringList out;
    static const QRegularExpression code(QStringLiteral("^%[A-Za-z]$"));
    for (QString x : w) { if (code.match(x).hasMatch()) continue; x.replace(QStringLiteral("%%"), QStringLiteral("%")); out << x; }
    return out;
}
} // namespace

QList<QVariantMap> Launcher::installedEmulators(const QString &system, const QStringList &dirsIn)
{
    QList<QVariantMap> out;
#ifdef Q_OS_WIN
    Q_UNUSED(system) Q_UNUSED(dirsIn)
    return out;                                               // Windows has no .desktop files: the person picks the program (.exe)
#else
    const QStringList dirs = dirsIn.isEmpty() ? menuDirectories() : dirsIn;
    const QList<QVariantMap> presets = emulatorPresets(system);
    if (presets.isEmpty()) return out;
    QSet<QString> seen;
    for (const QString &dir : dirs) {
        const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.desktop")}, QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo &fi : files) {
            if (fi.size() > 64 * 1024) continue;
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly)) continue;
            QString name, exec, flatpak;
            bool inEntry = false, hidden = false;
            for (const QByteArray &raw : f.readAll().split('\n')) {
                const QString line = QString::fromUtf8(raw).trimmed();
                if (line.startsWith(QLatin1Char('['))) { inEntry = (line == QLatin1String("[Desktop Entry]")); continue; }
                if (!inEntry) continue;
                if (line.startsWith(QLatin1String("Name=")) && name.isEmpty()) name = line.mid(5);
                else if (line.startsWith(QLatin1String("Exec="))) exec = line.mid(5);
                else if (line.startsWith(QLatin1String("X-Flatpak="))) flatpak = line.mid(10);
                else if (line.startsWith(QLatin1String("Hidden=true")) || line.startsWith(QLatin1String("NoDisplay=true"))) hidden = true;
            }
            if (hidden || exec.isEmpty()) continue;
            const QString hay = (name + QLatin1Char(' ') + exec + QLatin1Char(' ') + flatpak).toLower();
            for (const QVariantMap &p : presets) {
                bool hit = false;
                for (const QString &k : p.value(QStringLiteral("match")).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts)) if (hay.contains(k)) hit = true;
                if (!hit) continue;
                QString program;
                QStringList args;
                QString kind = QStringLiteral("menu");
                if (!flatpak.isEmpty()) {                                           // a Flatpak app: started by Flatpak, by its id
                    if (!validFlatpakId(flatpak)) break;
                    program = QStandardPaths::findExecutable(QStringLiteral("flatpak"));
                    args = {QStringLiteral("run"), flatpak};
                    kind = QStringLiteral("flatpak");
                } else {
                    const QStringList w = execWords(exec);
                    if (w.isEmpty()) break;
                    program = QDir::isAbsolutePath(w.first()) ? w.first() : QStandardPaths::findExecutable(w.first());
                    args = w.mid(1);
                    if (w.first() == QLatin1String("env") || w.first() == QLatin1String("sh") || w.first() == QLatin1String("bash")) break;   // a wrapper: not something to guess at
                }
                if (program.isEmpty() || !problemWith(program).isEmpty()) break;
                const QString key = program + QLatin1Char('\n') + args.join(QLatin1Char('\n'));
                if (seen.contains(key)) break;
                seen.insert(key);
                out.append(QVariantMap{{QStringLiteral("name"), name.isEmpty() ? p.value(QStringLiteral("name")).toString() : name}, {QStringLiteral("kind"), kind},
                                       {QStringLiteral("program"), program}, {QStringLiteral("args"), args},
                                       {QStringLiteral("label"), (name.isEmpty() ? p.value(QStringLiteral("name")).toString() : name) + (kind == QLatin1String("flatpak") ? QStringLiteral(" (Flatpak)") : QString())},
                                       {QStringLiteral("flatpakId"), flatpak}, {QStringLiteral("preset"), p.value(QStringLiteral("name"))},
                                       {QStringLiteral("template"), p.value(QStringLiteral("template"))}});
                break;                                                              // one preset per launcher
            }
        }
    }
    return out;
#endif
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

bool Launcher::needsExecBit(const QString &program)
{
#if defined(Q_OS_WIN)
    Q_UNUSED(program)
    return false;
#else
    const QFileInfo fi(program);
    return !program.isEmpty() && !QDir::isRelativePath(program) && fi.exists() && fi.isFile() && !fi.isExecutable();
#endif
}

QString Launcher::makeRunnable(const QString &program)
{
#if defined(Q_OS_WIN)
    Q_UNUSED(program)
    return QStringLiteral("this is not needed on Windows");
#else
    const QFileInfo fi(program);
    if (program.isEmpty() || QDir::isRelativePath(program) || !fi.exists()) return QStringLiteral("that file is not there");
    if (!fi.isFile() || fi.isSymLink()) return QStringLiteral("that is not a plain file");
    if (fi.isExecutable()) return {};
    if (fi.ownerId() != uint(getuid())) return QStringLiteral("that file belongs to someone else, so Hop-tunes will not change it");
    QFile f(program);
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("that file cannot be read");
    const QByteArray head = f.read(4);
    f.close();
    const bool program_ = head == QByteArray("\x7f" "ELF", 4) || head.startsWith("#!");
    if (!program_) return QStringLiteral("that does not look like a program (it is not a compiled program or a script), so Hop-tunes will not make it one");
    if (!QFile::setPermissions(program, fi.permissions() | QFileDevice::ExeOwner)) return QStringLiteral("the file's permissions could not be changed (is it on a drive that is read only?)");
    return {};
#endif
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

QProcessEnvironment environmentFor(const Launcher::Request &r)
{
    const QStringList clean = Launcher::cleanEnvironment(QProcessEnvironment::systemEnvironment().toStringList(), qEnvironmentVariable("APPDIR"));
    QProcessEnvironment env;
    for (const QString &e : clean) {
        const int eq = e.indexOf(QLatin1Char('='));
        if (eq > 0) env.insert(e.left(eq), e.mid(eq + 1));
    }
    for (const QString &e : r.env) {
        const int eq = e.indexOf(QLatin1Char('='));
        if (eq > 0) env.insert(e.left(eq), e.mid(eq + 1));
    }
    return env;
}

bool startForReal(const Launcher::Request &r, QString *error)
{
    QProcess p;
    p.setProgram(r.program);
    p.setArguments(r.args);
    p.setWorkingDirectory(r.workDir.isEmpty() ? QFileInfo(r.program).absolutePath() : r.workDir);
    p.setProcessEnvironment(environmentFor(r));
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    if (!p.startDetached()) {
        if (error) *error = QStringLiteral("it did not start: %1").arg(p.errorString());
        return false;
    }
    return true;
}

// The same checks for every way of starting a program: "" when the request is fine, else why not
QString checkRequest(const Launcher::Request &request)
{
    const QString why = Launcher::problemWith(request.program);
    if (!why.isEmpty()) return why;
    static const QRegularExpression okName(QStringLiteral("^[A-Z][A-Z0-9_]{0,40}$"));
    for (const QString &e : request.env) {
        const int eq = e.indexOf(QLatin1Char('='));
        if (eq < 1 || !okName.match(e.left(eq)).hasMatch() || e.contains(QLatin1Char('\0')) || e.size() > 4096) return QStringLiteral("an environment entry is not allowed");
    }
    return {};
}

} // namespace

QString Launcher::launch(const Request &request, const Backend &backend)
{
    if (inSandbox() && !backend) return sandboxMessage();
    const QString why = checkRequest(request);
    if (!why.isEmpty()) return why;
    QString error;
    const bool ok = backend ? backend(request, &error) : startForReal(request, &error);
    if (ok) return {};
    return error.isEmpty() ? QStringLiteral("it did not start") : error;
}

QString Launcher::runAndWait(const Request &request, int *exitCode)
{
    if (exitCode) *exitCode = 1;
    if (inSandbox()) return sandboxMessage();
    const QString why = checkRequest(request);
    if (!why.isEmpty()) return why;
    QProcess p;
    p.setProgram(request.program);
    p.setArguments(request.args);
    p.setWorkingDirectory(request.workDir.isEmpty() ? QFileInfo(request.program).absolutePath() : request.workDir);
    p.setProcessEnvironment(environmentFor(request));
    p.setStandardInputFile(QProcess::nullDevice());
    p.setProcessChannelMode(QProcess::ForwardedChannels);       // whatever the game prints goes where Steam (or the terminal) can see it
    p.start();
    if (!p.waitForStarted(15000)) return QStringLiteral("it did not start: %1").arg(p.errorString());
    p.waitForFinished(-1);
    if (exitCode) *exitCode = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : 1;
    return {};
}

} // namespace hop
