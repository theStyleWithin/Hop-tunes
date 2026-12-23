// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "voice/VoskEngine.h"

#include "voice/VoiceCommands.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace hop {

namespace SpeechModel {
QString locate()
{
    QStringList dirs;
    const QByteArray env = qgetenv("HOPTUNES_SPEECH_MODEL");
    if (!env.isEmpty()) dirs << QString::fromLocal8Bit(env);
    const QString app = QCoreApplication::applicationDirPath();
    dirs << app + QStringLiteral("/speech-model") << app + QStringLiteral("/../share/hop-tunes/speech-model") << QStringLiteral("/usr/share/hop-tunes/speech-model")
         << QStringLiteral("/app/share/hop-tunes/speech-model");
    for (const QString &d : dirs)
        if (QFileInfo(d + QStringLiteral("/am")).isDir() || QFileInfo(d + QStringLiteral("/final.mdl")).isFile()) return QFileInfo(d).absoluteFilePath();
    return {};
}
QStringList libraryCandidates(const QString &appDir)
{
    QStringList out;
    out << appDir + QStringLiteral("/libvosk");
    const QString libRoot = QDir::cleanPath(appDir + QStringLiteral("/../lib"));
    out << libRoot + QStringLiteral("/libvosk");
    for (const QString &sub : QDir(libRoot).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))        // lib/x86_64-linux-gnu, lib/aarch64-linux-gnu, lib64 ...
        out << libRoot + QLatin1Char('/') + sub + QStringLiteral("/libvosk");
    out << QStringLiteral("/app/lib/libvosk") << QStringLiteral("vosk");
    return out;
}
} // namespace SpeechModel

VoskEngine::VoskEngine(QObject *parent) : SpeechEngine(parent) {}
VoskEngine::~VoskEngine() { drop(); }

void VoskEngine::drop()
{
    if (m_rec && m_recFree) m_recFree(m_rec);
    if (m_recFreeStream && m_recFree) m_recFree(m_recFreeStream);
    if (m_model && m_modelFree) m_modelFree(m_model);
    m_rec = m_model = m_recFreeStream = nullptr;
    m_free = false;
}

bool VoskEngine::load(const QString &modelDir, QString *why)
{
    auto no = [&](const QString &m) { if (why) *why = m; return false; };
    drop();
    if (!QFileInfo(modelDir).isDir()) return no(QStringLiteral("the speech model folder is not there"));
    if (!m_lib.isLoaded()) {
        const QString app = QCoreApplication::applicationDirPath();
        bool ok = false;
        for (const QString &n : SpeechModel::libraryCandidates(app)) {
            m_lib.setFileName(n);
            if ((ok = m_lib.load())) break;
        }
        if (!ok) return no(QStringLiteral("the speech engine library (libvosk) is not installed"));
    }
    m_modelNew = reinterpret_cast<void *(*)(const char *)>(m_lib.resolve("vosk_model_new"));
    m_modelFree = reinterpret_cast<void (*)(void *)>(m_lib.resolve("vosk_model_free"));
    m_findWord = reinterpret_cast<int (*)(void *, const char *)>(m_lib.resolve("vosk_model_find_word"));
    m_recNew = reinterpret_cast<void *(*)(void *, float)>(m_lib.resolve("vosk_recognizer_new"));
    m_recGrm = reinterpret_cast<void *(*)(void *, float, const char *)>(m_lib.resolve("vosk_recognizer_new_grm"));
    m_accept = reinterpret_cast<int (*)(void *, const char *, int)>(m_lib.resolve("vosk_recognizer_accept_waveform"));
    m_final = reinterpret_cast<const char *(*)(void *)>(m_lib.resolve("vosk_recognizer_final_result"));
    m_recFree = reinterpret_cast<void (*)(void *)>(m_lib.resolve("vosk_recognizer_free"));
    m_recReset = reinterpret_cast<void (*)(void *)>(m_lib.resolve("vosk_recognizer_reset"));
    m_logLevel = reinterpret_cast<void (*)(int)>(m_lib.resolve("vosk_set_log_level"));
    m_setAlts = reinterpret_cast<void (*)(void *, int)>(m_lib.resolve("vosk_recognizer_set_max_alternatives"));
    if (!m_modelNew || !m_modelFree || !m_findWord || !m_recNew || !m_recGrm || !m_accept || !m_final || !m_recFree || !m_recReset)
        return no(QStringLiteral("the speech engine library is not a version Hop-tunes can use"));
    if (m_logLevel) m_logLevel(-1);                                           // quiet
    m_model = m_modelNew(QFile::encodeName(modelDir).constData());
    if (!m_model) return no(QStringLiteral("the speech model could not be loaded"));
    makeGrammarRecognizer();
    return true;
}

void VoskEngine::setVocabulary(const QStringList &words)
{
    m_words = words;
    if (m_model) makeGrammarRecognizer();
}

bool VoskEngine::knowsWord(const QString &word) const
{
    return m_model && m_findWord && m_findWord(m_model, word.toLower().toUtf8().constData()) >= 0;
}

void VoskEngine::makeGrammarRecognizer()
{
    if (m_rec) { m_recFree(m_rec); m_rec = nullptr; }
    QJsonArray arr;
    for (const QString &w : m_words) arr.append(w);
    arr.append(QStringLiteral("[unk]"));
    m_rec = m_recGrm(m_model, 16000.0f, QJsonDocument(arr).toJson(QJsonDocument::Compact).constData());
    if (m_rec && m_setAlts) m_setAlts(m_rec, 5);                               // the best five guesses, so a better one can be used when the first is no command
    m_sentence.clear();
}

QString VoskEngine::free(const QByteArray &pcm)
{
    void *r = m_recNew(m_model, 16000.0f);
    if (!r) return {};
    m_accept(r, pcm.constData(), int(pcm.size()));
    const QString t = QJsonDocument::fromJson(QByteArray(m_final(r))).object().value(QStringLiteral("text")).toString();
    m_recFree(r);
    return t;
}

void VoskEngine::reset()
{
    m_sentence.clear();
    if (m_rec) m_recReset(m_rec);
    if (m_recFreeStream) m_recReset(m_recFreeStream);
}

void VoskEngine::setFreeSpeech(bool on)
{
    if (on == m_free) return;
    m_free = on;
    m_sentence.clear();
    if (m_recFreeStream) { m_recFree(m_recFreeStream); m_recFreeStream = nullptr; }
    if (on && m_model) m_recFreeStream = m_recNew(m_model, 16000.0f);
    if (m_rec) m_recReset(m_rec);
}

void VoskEngine::feed(const QByteArray &pcm16)
{
    if (m_free && m_recFreeStream && !pcm16.isEmpty()) {                       // dictation: whatever is said, sentence by sentence
        if (!m_accept(m_recFreeStream, pcm16.constData(), int(pcm16.size()))) return;
        const QString said = QJsonDocument::fromJson(QByteArray(m_final(m_recFreeStream))).object().value(QStringLiteral("text")).toString().trimmed();
        if (!said.isEmpty()) emit heard(said);
        return;
    }
    if (!m_rec || pcm16.isEmpty()) return;
    m_sentence.append(pcm16);
    if (m_sentence.size() > 16000 * 2 * 20) { reset(); return; }               // a sentence is never twenty seconds: forget a long stretch of noise
    if (!m_accept(m_rec, pcm16.constData(), int(pcm16.size()))) return;        // not at the end of a sentence yet
    // with alternatives on, the result lists them ({"alternatives": [{"text": ...}, ...]}) instead of a single "text"
    QStringList guesses;
    { const QJsonObject o = QJsonDocument::fromJson(QByteArray(m_final(m_rec))).object();
      if (o.contains(QStringLiteral("alternatives"))) { for (const QJsonValue &v : o.value(QStringLiteral("alternatives")).toArray()) { const QString g = v.toObject().value(QStringLiteral("text")).toString().trimmed(); if (!g.isEmpty() && !guesses.contains(g)) guesses << g; } }
      else { const QString g = o.value(QStringLiteral("text")).toString().trimmed(); if (!g.isEmpty()) guesses << g; } }
    QString text = guesses.value(0);
    m_alts = guesses.mid(1);
    const QByteArray sound = m_sentence;
    m_sentence.clear();
    if (text.isEmpty()) return;
    static const QRegularExpression searchLead(QStringLiteral("\\b(?:search (?:for|four|4)|look up|play|watch|listen to|put on)\\b"));   // ("four" is how "for" is often written)
    if (searchLead.match(VoiceCommands::normalise(text)).hasMatch()) {         // a search or a "play ...": hear it again, with every word allowed (a title or an artist is not in the command words)
        const QString again = free(sound).trimmed();
        if (searchLead.match(VoiceCommands::normalise(again)).hasMatch()) { text = again; m_alts.clear(); }
    }
    emit heard(text);
}

} // namespace hop
