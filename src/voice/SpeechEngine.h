// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QObject>
#include <QStringList>

namespace hop {

// Sound in, words out, all on this computer. A SpeechEngine gets 16 kHz, mono, 16-bit samples and says what was spoken when a sentence ends.
// Nothing is written anywhere: the sound lives in memory until the sentence is understood and is then thrown away. Tests give a fake one.
class SpeechEngine : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual QString name() const = 0;
    virtual bool load(const QString &modelDir, QString *why) = 0;            // false (and why, in a sentence) when the engine or its model is not there
    virtual bool loaded() const = 0;
    // The words the commands use (and the wake word). The engine listens only for these, which is much more accurate than free speech.
    virtual void setVocabulary(const QStringList &words) = 0;
    // True when the engine's speech model knows the word at all: a word it does not know can never be heard (a made-up name, say).
    virtual bool knowsWord(const QString &word) const = 0;
    virtual void feed(const QByteArray &pcm16) = 0;                           // may emit heard()
    virtual void reset() = 0;                                                 // forget the sentence in progress
    // Dictation (talking to Notesy): hear any words, not only the command words, and report every sentence as it is. Off again afterwards.
    virtual void setFreeSpeech(bool) {}
    // The engine's other guesses for the sentence just reported by heard() (best first, the reported one left out). Empty when it gives none.
    virtual QStringList alternatives() const { return {}; }
signals:
    void heard(const QString &text);                                          // a finished sentence ("computer take me to the movies")
};

namespace SpeechModel {
// where a speech model folder is looked for: HOPTUNES_SPEECH_MODEL, then beside the program, then the shared data folders. "" when none is there.
QString locate();
// where the engine library (libvosk) is looked for, best first, as names for QLibrary (no ".so"): beside the program, in the library folders of the install
// the program sits in (lib, and the multiarch folder a distribution's build puts it in: lib/x86_64-linux-gnu, which is where the AppImage has it),
// the Flatpak's, and finally the system's own search. `appDir` is the folder of the program.
QStringList libraryCandidates(const QString &appDir);
}

} // namespace hop
