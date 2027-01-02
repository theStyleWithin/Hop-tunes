// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QString>
#include <QList>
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
    QString suggest;         // action "suggest": the command to run if the person says yes ("take me to the anime"); `args` holds from/to for "remember that"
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
// The person's own wording, a back-up for words the speech engine will not hear right. `from` is what the engine heard (one word or several), `to` what it
// should be taken to mean: a word ("animay" -> "anime") or a whole command ("movie time" -> "take me to the movies"). `group` is the list heading it sits under.
// An alias can only point at things that already exist: it is replaced in the heard text before the sentence is understood, so it can never start anything new.
struct Alias { QString from, to, group; };
// "{wake}" in `from` or `to` is a target, not a word: it always means whatever the wake word is right now, so renaming the wake word never breaks one.
QString applyAliases(const QString &heard, const QList<Alias> &aliases, const QString &wake = QStringLiteral("computer"));
// the text with the wake word's current spelling put where the {wake} target is; and the other way, for saving (the wake word becomes the target)
QString resolveWake(const QString &text, const QString &wake);
QString targetWake(const QString &text, const QString &wake);
// "" when `word` can be the wake word, else why not (it is one of the words her commands use, so every command would be ambiguous)
QString checkWake(const QString &word);                    // the heard text with the person's wording put in
// "" when it can be added, else the plain reason it can not
QString checkAlias(const QString &from, const QString &to, const QString &wake);   // ({wake} targets are allowed in both)
// the command words plus the words the person's wording needs the engine to listen for
QStringList vocabularyWith(const QString &wake, const QList<Alias> &aliases);
// Which of the engine's guesses to act on: the best one if it is a command; otherwise one of the other guesses, but only when every other guess that is a
// command says the same thing (so a guess is never picked from among several different ones).
QString pickHeard(const QString &top, const QStringList &alternatives, const QString &wake = QStringLiteral("computer"));
// what fits the screen the person is on (music, videos, podcasts, audiobooks, ebooks, pictures, games, apps), then the everyday ones
// Every command, grouped, for the settings page: [{title, items: [{say, example, does}]}]. `say` shows the pattern ("play <name>"), `example` is a
// full phrase that really works (the tests parse every one), `does` says what happens. The wake word is put in front of `example`.
QVariantList catalog(const QString &wake = QStringLiteral("computer"));
QStringList examplesFor(const QString &tab, const QString &wake = QStringLiteral("computer"));

} // namespace VoiceCommands
} // namespace hop
