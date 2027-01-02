// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QString>
#include <QStringList>

namespace hop {

// "play star wars episode 1", "play hello by adele": turning the words after "play" into something that can be looked up in the person's own
// files. Pure text (no library, no microphone, nothing stored), so it can be tested without either.
namespace MediaMatch {

struct Query {
    QStringList words;       // what to find ("star wars"), without the episode words and without the "by ..." part
    QStringList byWords;     // "by adele": the artist, if one was said
    int season = 0;          // "season 2" / "s2e3" (0 = not said)
    int episode = 0;         // "episode 1" / "episode one" / "e03" (0 = not said)
};

// lower case, accents dropped ("beyonce"), punctuation gone, apostrophes removed, "&" read as "and", spaces squeezed
QString fold(const QString &text);
// the words of a spoken or typed request, after the lead-in ("play", "watch", "listen to") has been taken off
Query parseQuery(const QString &said);
// 0 = does not fit; otherwise higher is a closer fit. Every query word must be in `text` (a plural "s" is forgiven); the fewer other words,
// the better, and an exact match scores most.
int score(const QStringList &queryWords, const QString &text);
// does a file or folder name say it is this episode ("Episode 1", "Episode I", "S01E01", "1x01", "E01", "Ep 3")? An unspecified hint matches everything.
bool episodeMatches(const QString &name, int season, int episode);

} // namespace MediaMatch
} // namespace hop
