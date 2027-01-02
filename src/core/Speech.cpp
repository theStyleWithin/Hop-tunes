// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "core/Speech.h"
#include "core/Launcher.h"

#include <QStandardPaths>

namespace hop {

SpeechService::SpeechService(QObject *parent) : QObject(parent) { m_engine = findEngine(); }

SpeechService::~SpeechService() { stop(); }

SpeechService::Engine SpeechService::findEngine()
{
    if (Launcher::inSandbox()) return {};
    struct Candidate { const char *name; const char *program; QStringList args; };
    const QList<Candidate> list = {
        {"espeak-ng", "espeak-ng", {QStringLiteral("--stdin")}},
        {"espeak", "espeak", {QStringLiteral("--stdin")}},
#ifdef Q_OS_MACOS
        {"say", "say", {QStringLiteral("-f"), QStringLiteral("-")}},
#endif
#ifdef Q_OS_WIN
        {"windows speech", "powershell", {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"),
            QStringLiteral("[Console]::InputEncoding=[Text.Encoding]::UTF8; Add-Type -AssemblyName System.Speech; "
                           "(New-Object System.Speech.Synthesis.SpeechSynthesizer).Speak([Console]::In.ReadToEnd())")}},
#endif
    };
    for (const Candidate &c : list) {
        const QString path = QStandardPaths::findExecutable(QString::fromLatin1(c.program));
        if (!path.isEmpty()) return {QString::fromLatin1(c.name), path, c.args};
    }
    return {};
}

QString SpeechService::unavailableReason() const
{
    if (m_engine.valid()) return QString();
    if (Launcher::inSandbox()) return QStringLiteral("read aloud is not available in the Flatpak version: a sandbox cannot start a speech program on this computer");
    return QStringLiteral("read aloud needs a speech program that is already installed on this computer: espeak-ng (most Linux software stores have it), or the speech "
                          "that comes with macOS or Windows. hop-tunes installs no voice of its own, and nothing is sent anywhere");
}

void SpeechService::refresh()
{
    const Engine e = findEngine();
    if (e.program == m_engine.program && e.args == m_engine.args) return;
    m_engine = e;
    emit engineChanged();
}

QString SpeechService::speak(const QString &text)
{
    if (!m_engine.valid()) return unavailableReason();
    const QString t = text.left(kMaxChars).trimmed();
    if (t.isEmpty()) return QStringLiteral("there is nothing to read");
    stop();
    auto proc = std::make_unique<QProcess>();
    proc->setProgram(m_engine.program);
    proc->setArguments(m_engine.args);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(proc.get(), &QProcess::finished, this, [this] { emit speakingChanged(); });
    proc->start();
    if (!proc->waitForStarted(3000)) return QStringLiteral("could not start %1").arg(m_engine.name);
    proc->write(t.toUtf8());
    proc->closeWriteChannel();
    m_proc = std::move(proc);
    emit speakingChanged();
    return QString();
}

void SpeechService::stop()
{
    if (!m_proc) return;
    std::unique_ptr<QProcess> p = std::move(m_proc);
    p->disconnect(this);
    if (p->state() != QProcess::NotRunning) { p->kill(); p->waitForFinished(1000); }
    emit speakingChanged();
}

} // namespace hop
