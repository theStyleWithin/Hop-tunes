// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "core/NotesyModels.h"

#include "core/Paths.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>

namespace hop::NotesyModels {

const QList<Preset> &presets()
{
    static const QList<Preset> list = {
        {QStringLiteral("llama-3.2-1b"), QStringLiteral("Llama 3.2 1B"), QStringLiteral("Tiny and quick. Good for older laptops and a first try."),
         QStringLiteral("Llama-3.2-1B-Instruct-Q4_K_M.gguf"),
         QStringLiteral("https://huggingface.co/bartowski/Llama-3.2-1B-Instruct-GGUF/resolve/main/Llama-3.2-1B-Instruct-Q4_K_M.gguf"), 0.8, 4, 0, {}, {}},
        {QStringLiteral("llama-3.2-3b"), QStringLiteral("Llama 3.2 3B"), QStringLiteral("Balanced for most laptops and the Steam Deck."),
         QStringLiteral("Llama-3.2-3B-Instruct-Q4_K_M.gguf"),
         QStringLiteral("https://huggingface.co/bartowski/Llama-3.2-3B-Instruct-GGUF/resolve/main/Llama-3.2-3B-Instruct-Q4_K_M.gguf"), 2.0, 6, 0, {}, {}},
        {QStringLiteral("qwen-2.5-7b"), QStringLiteral("Qwen 2.5 7B"), QStringLiteral("Noticeably smarter replies. Best with 20 GB+ of memory or a graphics card."),
         QStringLiteral("Qwen2.5-7B-Instruct-Q4_K_M.gguf"),
         QStringLiteral("https://huggingface.co/bartowski/Qwen2.5-7B-Instruct-GGUF/resolve/main/Qwen2.5-7B-Instruct-Q4_K_M.gguf"), 4.7, 20, 0, {}, {}},
        {QStringLiteral("mistral-nemo-12b"), QStringLiteral("Mistral Nemo 12B"), QStringLiteral("Best writing of the set; needs a strong PC (28 GB+) or a graphics card."),
         QStringLiteral("Mistral-Nemo-Instruct-2407-Q4_K_M.gguf"),
         QStringLiteral("https://huggingface.co/bartowski/Mistral-Nemo-Instruct-2407-GGUF/resolve/main/Mistral-Nemo-Instruct-2407-Q4_K_M.gguf"), 7.5, 28, 0, {}, {}},
    };
    return list;
}

const Preset *presetById(const QString &id)
{
    for (const Preset &p : presets()) if (p.id == id) return &p;
    return nullptr;
}

QString recommendedFor(int ramGb)
{
    const QList<Preset> &l = presets();
    if (ramGb <= 0) return l.at(1).id;
    QString best = l.first().id;
    for (const Preset &p : l) if (ramGb >= p.minRamGb) best = p.id;
    return best;
}

int totalRamGb()
{
#ifdef Q_OS_LINUX
    QFile f(QStringLiteral("/proc/meminfo"));
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("MemTotal:")) return int(line.mid(9).trimmed().split(' ').value(0).toLongLong() / (1024 * 1024));
    }
#endif
    return 0;
}

QString dormsDir()
{
    const QString id = QStringLiteral("io.github.thestylewithin.dorms");
#if defined(Q_OS_WIN)
    const QString base = qEnvironmentVariable("APPDATA");           // Tauri's app data folder is the roaming one
#elif defined(Q_OS_MACOS)
    const QString base = QDir::homePath() + QStringLiteral("/Library/Application Support");
#else
    const QString base = qEnvironmentVariable("XDG_DATA_HOME").isEmpty() ? QDir::homePath() + QStringLiteral("/.local/share") : qEnvironmentVariable("XDG_DATA_HOME");
#endif
    if (base.isEmpty()) return {};
    return QDir::cleanPath(base + QLatin1Char('/') + id + QStringLiteral("/models"));
}

QString ownDir() { return Paths::dataDir() + QStringLiteral("/models"); }

QList<ModelFile> list(const QStringList &dirs)
{
    QList<ModelFile> out;
    QSet<QString> seen;
    for (const QString &dir : dirs) {
        if (dir.isEmpty()) continue;
        const QString where = QDir::cleanPath(dir) == QDir::cleanPath(dormsDir()) ? QStringLiteral("dorms")
                              : QDir::cleanPath(dir) == QDir::cleanPath(ownDir()) ? QStringLiteral("mine") : QStringLiteral("folder");
        const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.gguf"), QStringLiteral("*.GGUF")}, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo &fi : files) {
            if (fi.fileName().startsWith(QLatin1Char('.')) || seen.contains(fi.fileName().toLower())) continue;
            seen.insert(fi.fileName().toLower());
            out.append({fi.fileName(), fi.absoluteFilePath(), where, fi.size()});
        }
    }
    return out;
}

QStringList searchDirs(const QStringList &custom)
{
    QStringList dirs;
    if (QFileInfo(dormsDir()).isDir()) dirs << dormsDir();
    dirs << custom;
    dirs << ownDir();
    return dirs;
}

QString fileNameProblem(const QString &name)
{
    const QString n = name.trimmed();
    if (n.isEmpty() || n.contains(QLatin1Char('/')) || n.contains(QLatin1Char('\\')) || n.contains(QStringLiteral("..")) || n.startsWith(QLatin1Char('.')))
        return QStringLiteral("a model file name has no folders in it");
    if (!n.toLower().endsWith(QLatin1String(".gguf"))) return QStringLiteral("model files must end in .gguf");
    return {};
}

QString verify(const QString &path, qint64 bytes, const QString &sha1, bool *discard)
{
    if (discard) *discard = false;
    const qint64 len = QFileInfo(path).size();
    if (bytes != 0 && len < bytes)
        return QStringLiteral("The download stopped early (%1 of %2 GB). Press download again to carry on from where it got to.").arg(len / 1e9, 0, 'f', 1).arg(bytes / 1e9, 0, 'f', 1);
    if (bytes != 0 && len > bytes) { if (discard) *discard = true; return QStringLiteral("The file that came is bigger than it should be, so it was thrown away. Press download to try again."); }
    if (sha1.isEmpty()) return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("the downloaded file could not be read");
    QCryptographicHash h(QCryptographicHash::Sha1);
    if (!h.addData(&f)) return QStringLiteral("the downloaded file could not be read");
    if (QString::fromLatin1(h.result().toHex()) != sha1.toLower()) {
        if (discard) *discard = true;
        return QStringLiteral("The file did not match its checksum, so it was thrown away (it was damaged on the way). Press download to try again.");
    }
    return {};
}

} // namespace hop::NotesyModels
