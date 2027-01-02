// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hop {

// Putting a media file into another profile's "received" folder without a second copy on disk:
//   copy = a hard link (a second name for the same file: no extra space, and it survives if the original is deleted),
//   move = a rename (the same bytes, still one file).
// Where the two places are on different drives (or the file system cannot link), nothing is guessed: `needsConfirm` is set and the caller may
// ask again with allowRealCopy, which makes a real copy (a move then removes the original only after the copy is checked to be the same size).
// Never overwrites a file: a name that is taken gets " (2)", " (3)" ... unless it already is the very same file.
class MediaShare {
public:
    struct Result {
        int done = 0;                 // files put in place
        int already = 0;              // files that were already there (the very same file)
        int failed = 0;               // files that could not be put in place (see message)
        int pendingReal = 0;          // files that need a real copy to go on (different drive): ask the person
        QString message;              // the first plain-language reason something failed
        QVector<QPair<QString, QString>> placed;   // original path -> path in the destination (what was done, also what already was there)
    };
    // `destFor` gives the folder each source file goes into (kept apart so a show or an album stays together).
    static Result place(const QStringList &sources, const QStringList &destDirs, bool copy, bool allowRealCopy);
    // Files that belong to a video and travel with it (subtitles with the same name).
    static QStringList sidecarsOfVideo(const QString &videoPath);
};

} // namespace hop
