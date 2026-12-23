// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace hop {

// Where Notesy's models (plain .gguf files) are, and what can be downloaded. No network code lives here: the download itself is in
// src/apps (it goes through the gateway). The list and its checks follow the way Desktop College Dorms does it, so a model
// already downloaded by Dorms is used as it is and nothing is downloaded twice.
namespace NotesyModels {

struct Preset {
    QString id, label, blurb, file, url;
    double sizeGb = 0;
    int minRamGb = 0;
    qint64 bytes = 0;      // the exact size and SHA-1 when known (0 and "" if not): a download is checked against them before it is kept
    QString sha1;
    QString note;
};

// from the lightest to the heaviest
const QList<Preset> &presets();
const Preset *presetById(const QString &id);
// the biggest preset that fits this much memory (0 = unknown: the middle one)
QString recommendedFor(int ramGb);
int totalRamGb();                       // 0 when it cannot be read

// Desktop College Dorms' own models folder, where its app keeps them (identifier io.github.thestylewithin.dorms); it may not exist
QString dormsDir();
// the folder Hop-tunes uses only when there is no other place yet (made only when the person downloads a model)
QString ownDir();

struct ModelFile {
    QString file;          // the file name
    QString path;          // the whole path
    QString where;         // "dorms" | "mine" | "folder"
    qint64 bytes = 0;
};
// every .gguf in these folders (not in sub folders), the same file name only once (the first folder wins), by name
QList<ModelFile> list(const QStringList &dirs);
// the folders to look in: Dorms' (if it is there), the person's own folders, then Hop-tunes' own
QStringList searchDirs(const QStringList &custom);

// "" if the name is fine for a model file, otherwise why not (ends in .gguf, no folders, no leading dot)
QString fileNameProblem(const QString &name);
// "" if a finished download matches the list's size and checksum (when it has them); otherwise a plain sentence, and *discard says
// whether the file is damaged and should be thrown away (a file that only stopped early is kept so the download can carry on)
QString verify(const QString &path, qint64 bytes, const QString &sha1, bool *discard);

} // namespace NotesyModels
} // namespace hop
