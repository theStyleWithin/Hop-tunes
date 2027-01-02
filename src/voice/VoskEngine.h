// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "voice/SpeechEngine.h"

#include <QLibrary>

namespace hop {

// Vosk (Apache-2.0, https://alphacephei.com/vosk): a small offline speech recognizer. It is loaded by name when the person turns voice commands
// on (libvosk beside the program or on the system), so Hop-tunes builds and runs without it and says so plainly when it is missing.
// Commands are heard with the vocabulary limited to the command words; a search phrase is then heard a second time without the limit,
// from the sentence's own sound still in memory, so any words can be searched for.
class VoskEngine : public SpeechEngine {
    Q_OBJECT
public:
    explicit VoskEngine(QObject *parent = nullptr);
    ~VoskEngine() override;
    QString name() const override { return QStringLiteral("vosk"); }
    bool load(const QString &modelDir, QString *why) override;
    bool loaded() const override { return m_model != nullptr; }
    void setVocabulary(const QStringList &words) override;
    QStringList alternatives() const override { return m_alts; }
    bool knowsWord(const QString &word) const override;
    void feed(const QByteArray &pcm16) override;
    void reset() override;
    void setFreeSpeech(bool on) override;

private:
    QString free(const QByteArray &pcm);
    void makeGrammarRecognizer();
    void drop();

    QLibrary m_lib;
    void *m_model = nullptr, *m_rec = nullptr, *m_recFreeStream = nullptr;
    bool m_free = false;                                                      // dictation: every word allowed, every sentence reported
    QStringList m_words;
    QByteArray m_sentence;                                                    // the sound of the sentence so far (memory only)
    // the C functions of libvosk
    void *(*m_modelNew)(const char *) = nullptr;
    void (*m_modelFree)(void *) = nullptr;
    int (*m_findWord)(void *, const char *) = nullptr;
    void *(*m_recNew)(void *, float) = nullptr;
    void *(*m_recGrm)(void *, float, const char *) = nullptr;
    int (*m_accept)(void *, const char *, int) = nullptr;
    const char *(*m_final)(void *) = nullptr;
    void (*m_recFree)(void *) = nullptr;
    void (*m_recReset)(void *) = nullptr;
    void (*m_setAlts)(void *, int) = nullptr;     // optional: older libraries may not have it
    void (*m_logLevel)(int) = nullptr;
    QStringList m_alts;                            // the other guesses for the sentence just reported
};

} // namespace hop
