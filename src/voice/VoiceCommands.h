// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace hop {

// Voice commands, the part that has no microphone in it: text in ("computer take me to the movies"), a plain description of what to do out.
// No network, nothing is stored: the words are looked at and forgotten. The speech engine (a later step) only has to turn sound into this text.
struct VoiceIntent {
    bool ok = false;
    QString action;          // goto | scroll | search | launch | playback | help | stop
    QVariantMap args;       // goto: view, tab, category | scroll: dir, times, edge | search: term | launch: app | playback: what
    QString said;            // the words after the wake word, as understood (shown as a caption)
    QString reply;           // what to tell the person ("going to movies", or why it did not work)
    bool heardWake = false;  // the wake word was there
};

namespace VoiceCommands {

// lower case, no punctuation, number words as digits ("scroll down two times" -> "scroll down 2 times"), spaces squeezed
QString normalise(const QString &heard);
// `wake` is the person's wake word ("computer" by default); without it at the start the phrase is ignored, unless `needWake` is false (push to talk)
VoiceIntent parse(const QString &heard, const QString &wake = QStringLiteral("computer"), bool needWake = true);
// every word the commands use, plus the wake word's words: the speech engine listens for these and nothing else
QStringList vocabulary(const QString &wake = QStringLiteral("computer"));
// one line per thing she can do, for the "what can I say" list
QStringList examples(const QString &wake = QStringLiteral("computer"));
// what fits the screen the person is on (music, videos, podcasts, audiobooks, ebooks, pictures, games, apps), then the everyday ones
// Every command, grouped, for the settings page: [{title, items: [{say, example, does}]}]. `say` shows the pattern ("play <name>"), `example` is a
// full phrase that really works (the tests parse every one), `does` says what happens. The wake word is put in front of `example`.
QVariantList catalog(const QString &wake = QStringLiteral("computer"));
QStringList examplesFor(const QString &tab, const QString &wake = QStringLiteral("computer"));

} // namespace VoiceCommands
} // namespace hop
