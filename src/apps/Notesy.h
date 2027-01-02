// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "apps/LlamaBackend.h"
#include "net/AppNet.h"

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

namespace hop {

// Notesy, the offline chat friend (settings > AI, and the AI tab). Everything she says is made by a model file on THIS computer, run by
// a local engine program that Hop-tunes starts only when you talk to her and stops again when you stop. Nothing you write leaves the
// device. The one use of the internet is a model download you press yourself, through the gateway (app "ai"), to a folder you can see.
// Her chat, her folders and the engine's place are kept in the profile folder in notesy.json, on this computer only (never exported).
class Notesy : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)               // nomodel | noengine | idle | loading | thinking
    Q_PROPERTY(QString error READ error NOTIFY changed)               // the last problem, in a sentence ("" when none)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)    // {role: "user"|"assistant", text, pending}
    Q_PROPERTY(QVariantList models READ models NOTIFY changed)        // {file, path, where, sizeText, chosen}
    Q_PROPERTY(QStringList folders READ folders NOTIFY changed)       // the person's own model folders
    Q_PROPERTY(QString dormsFolder READ dormsFolder NOTIFY changed)   // Desktop College Dorms' models folder, "" when it is not there
    Q_PROPERTY(QString modelPath READ modelPath NOTIFY changed)
    Q_PROPERTY(QString modelName READ modelName NOTIFY changed)
    Q_PROPERTY(QString engine READ engine NOTIFY changed)             // the engine program that will be used, "" when none is found
    Q_PROPERTY(QString enginePath READ enginePath NOTIFY changed)     // the one the person picked, "" for automatic
    Q_PROPERTY(QVariantList presets READ presets NOTIFY changed)      // the download list: id, label, blurb, sizeText, installed, recommended, note
    Q_PROPERTY(QVariantMap download READ download NOTIFY downloadChanged)   // state ("" | running | failed | done), file, label, downloaded, total, error
    Q_PROPERTY(QString downloadFolder READ downloadFolder NOTIFY changed)   // where a download would go
    Q_PROPERTY(int ramGb READ ramGb CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

public:
    explicit Notesy(AppNet *net, QObject *parent = nullptr);
    ~Notesy() override;

    // the profile's folder ("" = a guest: nothing is kept); loads her chat and settings
    void setProfileDir(const QString &dir);
    void unload();                                                      // leaving the profile: stops the engine, forgets everything
    // tests: a fake engine
    void setBackend(LlmBackend *b);
    void setIdleMs(int ms) { m_idle.setInterval(ms); }

    QString state() const;
    QString error() const { return m_error; }
    QVariantList messages() const { return m_messages; }
    QVariantList models() const;
    QStringList folders() const { return m_folders; }
    QString dormsFolder() const;
    QString modelPath() const;
    QString modelName() const;
    QString engine() const;
    QString enginePath() const { return m_enginePath; }
    QVariantList presets() const;
    QVariantMap download() const { return m_download; }
    QString downloadFolder() const;
    int ramGb() const;
    bool busy() const { return m_thinking || m_loading || m_quickId != 0; }

    Q_INVOKABLE void send(const QString &text);
    // One short line for somewhere else in the app (the pretend live chat): `where` says what she is looking at, `text` is what the person said.
    // Nothing is added to her saved chat. Returns an id (> 0) and answers later with quickDone(id, ...), or 0 when she cannot right now (busy, no model, no engine).
    Q_INVOKABLE int quick(const QString &where, const QString &text);
    Q_INVOKABLE void cancelQuick();
    Q_INVOKABLE void stopReply();                                       // she stops mid-sentence; what she said so far stays
    Q_INVOKABLE void newChat();
    // Reset: the chat and everything she remembers of it is wiped (the saved chat, and the engine is stopped so nothing of it stays in memory).
    Q_INVOKABLE void resetAll();
    // One message at a time (the number is its place in `messages`). Not while she is busy; the first greeting comes back if everything is deleted.
    Q_INVOKABLE bool deleteMessage(int index);
    Q_INVOKABLE bool editMessage(int index, const QString &text);          // her words or yours, changed in place
    Q_INVOKABLE bool editAndResend(int index, const QString &text);        // your words changed, everything after them dropped, and she answers again
    Q_INVOKABLE bool regenerate();                                         // her last answer is dropped and she answers the last thing you said again
    // Slash commands typed in the box: /reset /new /delete /retry /help. Returns "" when the text is no command (send it as chat),
    // else the plain sentence to show the person.
    Q_INVOKABLE QString command(const QString &text);
    Q_INVOKABLE QString chooseModel(const QString &path);               // "" = done, else why not
    Q_INVOKABLE QString addFolder(const QString &path);
    Q_INVOKABLE void removeFolder(const QString &path);
    Q_INVOKABLE QString setEnginePath(const QString &path);             // "" clears (automatic)
    Q_INVOKABLE void refresh();
    // downloads go through the gateway and need the person's yes to the internet for "ai" (settings > AI): "" = started, else why not
    Q_INVOKABLE QString downloadPreset(const QString &id);
    Q_INVOKABLE QString downloadUrl(const QString &url, const QString &file);
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE QString removeModel(const QString &path);               // only a model in Hop-tunes' own folder (never Dorms' or yours)

    static constexpr qint64 kSlice = 16 * 1024 * 1024;
    static constexpr int kCtx = 4096;
    static constexpr int kKeep = 200;                                    // messages kept in the saved chat

signals:
    void changed();
    void messagesChanged();
    void downloadChanged();
    void quickDone(int id, const QString &text, const QString &error);

private:
    int m_blankRun = 0;                                                  // blank characters in a row in the answer being streamed
    QString sidecar() const;
    void load();
    void save() const;
    void ensureGreeting();
    void startEngineThenChat();
    void doChat();
    void finishReply(const QString &err);
    void doQuick();
    void finishQuick(const QString &err);
    QStringList dirs() const;
    QString startDownload(const QString &url, const QString &file, const QString &presetId);
    void nextSlice();
    void endDownload(const QString &state, const QString &error);
    QString sizeText(qint64 bytes) const;

    AppNet *m_net;
    std::unique_ptr<LlmBackend> m_backend;
    QString m_dir;
    QString m_model, m_enginePath, m_error;
    QStringList m_folders;
    QVariantList m_messages;
    bool m_thinking = false, m_loading = false;
    int m_quickId = 0, m_quickSeq = 0;
    QString m_quickWhere, m_quickAsk, m_quickText;
    QTimer m_idle;
    int m_greetPick = 0;
    // the download
    QVariantMap m_download;
    QString m_dlUrl, m_dlFile, m_dlPart, m_dlPreset;
    qint64 m_dlHave = 0, m_dlTotal = 0;
    quint64 m_dlRun = 0;
};

} // namespace hop
