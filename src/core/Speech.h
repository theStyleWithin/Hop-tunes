// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <memory>

namespace hop {

// Read-aloud: speaks a text through a speech program that is already installed on this computer, and through nothing else. Everything stays on the
// device: the text goes to that program's standard input (never into a command line, never through a shell) and nothing is sent anywhere. The program
// is picked from a short fixed list, so no one can make Hop-tunes run another command by way of a setting or a file; with none of them installed (or in a
// Flatpak sandbox, which cannot start them) the feature says so plainly and stays out of the way. Hop-tunes ships no voice of its own.
class SpeechService : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY engineChanged)
    Q_PROPERTY(QString engine READ engine NOTIFY engineChanged)                 // the program's name, "" when none
    Q_PROPERTY(QString unavailableReason READ unavailableReason NOTIFY engineChanged)
    Q_PROPERTY(bool speaking READ speaking NOTIFY speakingChanged)
public:
    struct Engine {
        QString name, program;
        QStringList args;
        bool valid() const { return !program.isEmpty(); }
    };
    static constexpr int kMaxChars = 60000;

    explicit SpeechService(QObject *parent = nullptr);
    ~SpeechService() override;

    // the first engine of the fixed list that is installed (espeak-ng, espeak; macOS say; Windows' own speech through PowerShell), or none
    static Engine findEngine();

    bool available() const { return m_engine.valid(); }
    QString engine() const { return m_engine.name; }
    QString unavailableReason() const;
    bool speaking() const { return m_proc && m_proc->state() != QProcess::NotRunning; }

    Q_INVOKABLE void refresh();                         // look again for an installed engine
    Q_INVOKABLE QString speak(const QString &text);     // "" when it started, otherwise a plain sentence; speaking again replaces what was being read
    Q_INVOKABLE void stop();

    void setEngineForTest(const Engine &e) { m_engine = e; emit engineChanged(); }

signals:
    void engineChanged();
    void speakingChanged();

private:
    Engine m_engine;
    std::unique_ptr<QProcess> m_proc;
};

} // namespace hop
