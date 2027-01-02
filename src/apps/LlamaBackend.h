// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "apps/LoopbackHttp.h"

#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>

namespace hop {

// What Notesy needs from a language model engine. The real one is llama.cpp's llama-server, started as a child program and spoken to over
// 127.0.0.1 only; tests give a fake.
class LlmBackend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual QString findServer(const QString &chosen) const = 0;           // the program to start, "" if there is none
    virtual void start(const QString &server, const QString &model, int ctx) = 0;
    virtual bool running() const = 0;                                      // the engine is up and holds a model
    virtual QString runningModel() const = 0;
    virtual void chat(const QJsonArray &messages) = 0;                     // the chat so far: {role, content}; the answer streams back
    virtual void cancelChat() = 0;
    virtual void stop() = 0;                                               // the engine program ends, the memory is given back
signals:
    void ready();                                                          // start() finished: the model is loaded
    void startFailed(const QString &why);
    void token(const QString &text);                                       // a piece of the answer
    void replyDone();
    void replyFailed(const QString &why);
};

class LlamaServerBackend : public LlmBackend {
    Q_OBJECT
public:
    explicit LlamaServerBackend(QObject *parent = nullptr);
    ~LlamaServerBackend() override;

    // beside Hop-tunes (llama-server, or Dorms' name for it), then the person's own pick, then the PATH
    static QString locate(const QString &chosen);
    QString findServer(const QString &chosen) const override { return locate(chosen); }
    void start(const QString &server, const QString &model, int ctx) override;
    bool running() const override { return m_ready; }
    QString runningModel() const override { return m_ready ? m_model : QString(); }
    void chat(const QJsonArray &messages) override;
    void cancelChat() override;
    void stop() override;

    void setLoadTimeoutMs(int ms) { m_loadMs = ms; }           // tests
    void attachForTest(quint16 port, const QString &model) { m_port = port; m_model = model; m_ready = true; }   // tests: an engine that is already up
    // the words that start the engine (a test checks them): never a shell
    static QStringList arguments(const QString &model, quint16 port, int ctx);

private:
    void poll();
    void failStart(const QString &why);
    void feedSse(const QByteArray &data);

    QProcess *m_proc = nullptr;
    LoopbackHttp m_health{this}, m_chat{this};
    QTimer m_poll;
    QString m_model;
    quint16 m_port = 0;
    bool m_ready = false, m_starting = false;
    int m_loadMs = 300000;
    qint64 m_startedAt = 0;
    QByteArray m_log, m_sse, m_errBody;
    bool m_sseDone = false;
};

} // namespace hop
