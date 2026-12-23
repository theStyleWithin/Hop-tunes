// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "core/SteamShortcuts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <memory>
#include <utility>
#include <vector>

namespace hop {
namespace SteamShortcuts {

namespace {

// Steam's binary "VDF": 0x00 name 0x00 <children> 0x08 for a table, 0x01 name 0x00 text 0x00 for a string, 0x02 name 0x00 <int32 little endian>.
struct Node {
    quint8 type = 0;                                 // 0 table, 1 string, 2 int32
    QByteArray key;
    QByteArray text;
    quint32 number = 0;
    std::vector<Node> kids;
};

struct Reader {
    const QByteArray &d;
    int pos = 0;
    bool bad = false;
    explicit Reader(const QByteArray &data) : d(data) {}
    bool atEnd() const { return pos >= d.size(); }
    QByteArray cstr()
    {
        const int z = d.indexOf('\0', pos);
        if (z < 0) { bad = true; pos = d.size(); return {}; }
        const QByteArray s = d.mid(pos, z - pos);
        pos = z + 1;
        return s;
    }
    // the children of a table, up to and including its 0x08 end mark
    std::vector<Node> table(int depth)
    {
        std::vector<Node> out;
        if (depth > 8) { bad = true; return out; }
        while (!bad) {
            if (atEnd()) { bad = true; break; }
            const quint8 t = quint8(d.at(pos++));
            if (t == 0x08) break;
            Node n;
            n.type = t;
            n.key = cstr();
            if (t == 0x00) n.kids = table(depth + 1);
            else if (t == 0x01) n.text = cstr();
            else if (t == 0x02) {
                if (pos + 4 > d.size()) { bad = true; break; }
                n.number = quint32(quint8(d[pos])) | quint32(quint8(d[pos + 1])) << 8 | quint32(quint8(d[pos + 2])) << 16 | quint32(quint8(d[pos + 3])) << 24;
                pos += 4;
            } else bad = true;                           // a kind this reader does not know: the file is left alone
            out.push_back(std::move(n));
        }
        return out;
    }
};

void writeNode(QByteArray *out, const Node &n)
{
    out->append(char(n.type));
    out->append(n.key); out->append('\0');
    if (n.type == 0x00) { for (const Node &k : n.kids) writeNode(out, k); out->append(char(0x08)); }
    else if (n.type == 0x01) { out->append(n.text); out->append('\0'); }
    else { for (int i = 0; i < 4; ++i) out->append(char((n.number >> (8 * i)) & 0xff)); }
}

Node str(const char *k, const QString &v) { Node n; n.type = 1; n.key = k; n.text = v.toUtf8(); return n; }
Node num(const char *k, quint32 v) { Node n; n.type = 2; n.key = k; n.number = v; return n; }

QString quoted(const QString &exe) { return QLatin1Char('"') + exe + QLatin1Char('"'); }

const Node *child(const Node &n, const char *key)
{
    for (const Node &k : n.kids) if (k.key.compare(key, Qt::CaseInsensitive) == 0) return &k;
    return nullptr;
}

quint32 crc32(const QByteArray &data)
{
    quint32 table[256];
    for (quint32 i = 0; i < 256; ++i) { quint32 c = i; for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; table[i] = c; }
    quint32 c = 0xFFFFFFFFu;
    for (char b : data) c = table[(c ^ quint8(b)) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

QString stripQuotes(QString s)
{
    s = s.trimmed();
    if (s.size() >= 2 && s.startsWith(QLatin1Char('"')) && s.endsWith(QLatin1Char('"'))) s = s.mid(1, s.size() - 2);
    return s;
}

} // namespace

quint32 shortcutAppId(const QString &exe, const QString &name)
{
    return crc32((quoted(exe) + name).toUtf8()) | 0x80000000u;
}

QStringList defaultSteamRoots()
{
    QStringList r;
#if defined(Q_OS_WIN)
    for (const char *var : {"ProgramFiles(x86)", "ProgramFiles"}) {
        const QString base = qEnvironmentVariable(var);
        if (!base.isEmpty()) r << base + QStringLiteral("/Steam");
    }
#else
    const QString home = QDir::homePath();
    r << home + QStringLiteral("/.local/share/Steam") << home + QStringLiteral("/.steam/steam") << home + QStringLiteral("/.steam/root")
      << home + QStringLiteral("/.var/app/com.valvesoftware.Steam/.local/share/Steam");
#endif
    return r;
}

QStringList shortcutFiles(const QStringList &roots)
{
    QStringList out, seen;
    for (const QString &root : roots.isEmpty() ? defaultSteamRoots() : roots) {
        const QString canon = QFileInfo(root).canonicalFilePath();
        if (canon.isEmpty() || seen.contains(canon)) continue;
        seen << canon;
        const QDir users(canon + QStringLiteral("/userdata"));
        for (const QString &id : users.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            bool numeric = false;
            const quint32 n = id.toUInt(&numeric);
            if (!numeric || n == 0) continue;                          // "0" is Steam's placeholder, not an account
            out << users.filePath(id) + QStringLiteral("/config/shortcuts.vdf");
        }
    }
    return out;
}

bool steamRunning()
{
#if defined(Q_OS_LINUX)
    const QDir proc(QStringLiteral("/proc"));
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool num = false; pid.toInt(&num);
        if (!num) continue;
        QFile f(proc.filePath(pid) + QStringLiteral("/comm"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray comm = f.readAll().trimmed();
        if (comm == "steam" || comm == "steamwebhelper") return true;
    }
    return false;
#else
    return false;                                                      // not checked here: the message to the person says to close Steam first
#endif
}

QList<QVariantMap> read(const QByteArray &data, bool *ok)
{
    QList<QVariantMap> out;
    if (ok) *ok = false;
    if (data.isEmpty()) { if (ok) *ok = true; return out; }
    Reader r(data);
    if (r.atEnd() || quint8(data.at(0)) != 0x00) return out;
    r.pos = 1;
    const QByteArray top = r.cstr();
    if (top.compare("shortcuts", Qt::CaseInsensitive) != 0) return out;
    const std::vector<Node> list = r.table(0);
    if (r.bad) return out;
    for (const Node &e : list) {
        if (e.type != 0x00) continue;
        QVariantMap m;
        auto text = [&](const char *k) { const Node *n = child(e, k); return n && n->type == 1 ? QString::fromUtf8(n->text) : QString(); };
        m.insert(QStringLiteral("name"), text("AppName"));
        m.insert(QStringLiteral("exe"), text("Exe"));
        m.insert(QStringLiteral("startDir"), text("StartDir"));
        m.insert(QStringLiteral("launchOptions"), text("LaunchOptions"));
        out.append(m);
    }
    if (ok) *ok = true;
    return out;
}

QString addTo(const QString &file, const Entry &e, bool *already)
{
    if (already) *already = false;
    if (e.name.isEmpty() || e.exe.isEmpty() || QDir::isRelativePath(e.exe)) return QStringLiteral("Hop-tunes does not know where its own program file is");

    QByteArray data;
    const bool existed = QFileInfo::exists(file);
    if (existed) {
        QFile in(file);
        if (!in.open(QIODevice::ReadOnly)) return QStringLiteral("Steam's shortcuts file cannot be read (%1)").arg(in.errorString());
        data = in.readAll();
    }
    std::vector<Node> entries;
    if (!data.isEmpty()) {
        Reader r(data);
        if (data.at(0) != 0x00) return QStringLiteral("Steam's shortcuts file is in a form this version does not understand, so it was left alone");
        r.pos = 1;
        if (r.cstr().compare("shortcuts", Qt::CaseInsensitive) != 0) return QStringLiteral("Steam's shortcuts file is in a form this version does not understand, so it was left alone");
        entries = r.table(0);
        if (r.bad) return QStringLiteral("Steam's shortcuts file is in a form this version does not understand, so it was left alone");
        for (const Node &n : entries) {
            const Node *ex = child(n, "Exe"), *nm = child(n, "AppName");
            if (ex && nm && stripQuotes(QString::fromUtf8(ex->text)) == e.exe && QString::fromUtf8(nm->text) == e.name) { if (already) *already = true; return {}; }
        }
    }

    Node entry; entry.type = 0;
    int next = 0;
    for (const Node &n : entries) { bool ok = false; const int i = QString::fromUtf8(n.key).toInt(&ok); if (ok && i >= next) next = i + 1; }
    entry.key = QByteArray::number(next);
    entry.kids.push_back(num("appid", shortcutAppId(e.exe, e.name)));
    entry.kids.push_back(str("AppName", e.name));
    entry.kids.push_back(str("Exe", quoted(e.exe)));
    entry.kids.push_back(str("StartDir", quoted(e.startDir.isEmpty() ? QFileInfo(e.exe).absolutePath() : e.startDir)));
    entry.kids.push_back(str("icon", e.icon));
    entry.kids.push_back(str("ShortcutPath", QString()));
    entry.kids.push_back(str("LaunchOptions", e.launchOptions));
    entry.kids.push_back(num("IsHidden", 0));
    entry.kids.push_back(num("AllowDesktopConfig", 1));
    entry.kids.push_back(num("AllowOverlay", 1));
    entry.kids.push_back(num("OpenVR", 0));
    entry.kids.push_back(num("Devkit", 0));
    entry.kids.push_back(str("DevkitGameID", QString()));
    entry.kids.push_back(num("DevkitOverrideAppID", 0));
    entry.kids.push_back(num("LastPlayTime", 0));
    entry.kids.push_back(str("FlatpakAppID", QString()));
    Node tags; tags.type = 0; tags.key = "tags";
    entry.kids.push_back(std::move(tags));
    entries.push_back(std::move(entry));

    QByteArray out;
    out.append(char(0x00)); out.append("shortcuts"); out.append('\0');
    for (const Node &n : entries) writeNode(&out, n);
    out.append(char(0x08)); out.append(char(0x08));

    if (!QDir().mkpath(QFileInfo(file).absolutePath())) return QStringLiteral("the folder for Steam's shortcuts could not be made");
    if (existed) {                                                     // a copy of the file as it was, kept next to it (one, replaced each time it changes)
        const QString backup = file + QStringLiteral(".hoptunes-backup");
        QFile::remove(backup);
        if (!QFile::copy(file, backup)) return QStringLiteral("a copy of Steam's shortcuts file could not be kept, so nothing was changed");
    }
    QSaveFile sf(file);
    if (!sf.open(QIODevice::WriteOnly)) return QStringLiteral("Steam's shortcuts file cannot be written (%1)").arg(sf.errorString());
    sf.write(out);
    if (!sf.commit()) return QStringLiteral("Steam's shortcuts file could not be saved (%1)").arg(sf.errorString());
    return {};
}

} // namespace SteamShortcuts
} // namespace hop
