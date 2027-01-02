// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/LlamaBackend.h"

#include "core/DiagLog.h"
#include "core/Launcher.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTcpServer>

namespace hop {

LlamaServerBackend::LlamaServerBackend(QObject *parent) : LlmBackend(parent)
{
    m_poll.setInterval(400);
    connect(&m_poll, &QTimer::timeout, this, &LlamaServerBackend::poll);
}

LlamaServerBackend::~LlamaServerBackend() { stop(); }

QString LlamaServerBackend::locate(const QString &chosen)
{
    if (!chosen.isEmpty() && Launcher::problemWith(chosen).isEmpty()) return chosen;
    const QString dir = QCoreApplication::applicationDirPath();
    for (const char *n : {"llama-server", "dorms-engine", "notesy-engine", "libnotesy_engine.so", "libdorms_engine.so", "llama-server.exe", "notesy-engine.exe"}) {
        const QString p = dir + QLatin1Char('/') + QLatin1String(n);
        if (QFileInfo(p).isFile() && QFileInfo(p).isExecutable()) return p;
    }
    return QStandardPaths::findExecutable(QStringLiteral("llama-server"));
}

QStringList LlamaServerBackend::arguments(const QString &model, quint16 port, int ctx)
{
    return {QStringLiteral("-m"), model, QStringLiteral("--host"), QStringLiteral("127.0.0.1"), QStringLiteral("--port"), QString::number(port),
            QStringLiteral("-c"), QString::number(ctx)};
}

void LlamaServerBackend::start(const QString &server, const QString &model, int ctx)
{
    stop();
    const QString why = Launcher::problemWith(server);
    if (!why.isEmpty()) { emit startFailed(why); return; }
    if (!QFileInfo(model).isFile()) { emit startFailed(QStringLiteral("that model file is not there")); return; }
    QTcpServer probe;                                                // a free port, on this computer only
    if (!probe.listen(QHostAddress::LocalHost, 0)) { emit startFailed(QStringLiteral("no free port on this computer for the engine")); return; }
    m_port = probe.serverPort();
    probe.close();
    m_model = model;
    m_log.clear();
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env;
    for (const QString &kv : Launcher::cleanEnvironment(QProcessEnvironment::systemEnvironment().toStringList(), QCoreApplication::applicationDirPath())) {
        const int eq = kv.indexOf(QLatin1Char('='));
        if (eq > 0) env.insert(kv.left(eq), kv.mid(eq + 1));
    }
    m_proc->setProcessEnvironment(env);
    connect(m_proc, &QProcess::readyRead, this, [this] { m_log += m_proc->readAll(); if (m_log.size() > 8192) m_log = m_log.right(4096); });
    connect(m_proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        if (m_starting) failStart(QStringLiteral("the engine stopped while loading the model (code %1). %2").arg(code).arg(QString::fromUtf8(m_log.right(300)).trimmed()));
        else if (m_ready) { m_ready = false; m_chat.abort(); emit replyFailed(QStringLiteral("the engine stopped")); }
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_starting) failStart(QStringLiteral("the engine program could not be started"));
    });
    m_starting = true; m_ready = false;
    m_startedAt = QDateTime::currentMSecsSinceEpoch();
    DiagLog::note(QStringLiteral("notesy: starting the local engine"));
    m_proc->start(server, arguments(model, m_port, ctx));            // a program and its words: never a shell
    m_poll.start();
}

void LlamaServerBackend::poll()
{
    if (!m_starting) { m_poll.stop(); return; }
    if (QDateTime::currentMSecsSinceEpoch() - m_startedAt > m_loadMs) { failStart(QStringLiteral("the model took too long to load")); return; }
    if (m_health.busy()) return;
    m_health.request(m_port, "GET", "/health", {}, nullptr, [this](int status, const QString &) {
        if (!m_starting || status != 200) return;
        m_starting = false; m_ready = true; m_poll.stop();
        DiagLog::note(QStringLiteral("notesy: the local engine is ready"));
        emit ready();
    }, 2000);
}

void LlamaServerBackend::failStart(const QString &why)
{
    m_starting = false; m_poll.stop(); m_health.abort();
    if (m_proc) { m_proc->disconnect(this); m_proc->kill(); m_proc->deleteLater(); m_proc = nullptr; }
    DiagLog::note(QStringLiteral("notesy: the local engine did not start"));
    emit startFailed(why);
}

void LlamaServerBackend::chat(const QJsonArray &messages)
{
    if (!m_ready) { emit replyFailed(QStringLiteral("the engine is not running")); return; }
    QJsonObject body{{QStringLiteral("messages"), messages}, {QStringLiteral("stream"), true}, {QStringLiteral("temperature"), 0.8}, {QStringLiteral("max_tokens"), 600},
                     // a model without a proper chat template can write its own turn markers and go on as the other person: stop at them
                     {QStringLiteral("stop"), QJsonArray{QStringLiteral("<|im_end|>"), QStringLiteral("<|im_start|>"), QStringLiteral("<|eot_id|>"), QStringLiteral("</s>"), QStringLiteral("[INST]"), QStringLiteral("<|end|>")}}};
    m_sse.clear(); m_errBody.clear(); m_sseDone = false;
    m_chat.request(m_port, "POST", "/v1/chat/completions", QJsonDocument(body).toJson(QJsonDocument::Compact),
        [this](const QByteArray &d) { feedSse(d); },
        [this](int status, const QString &err) {
            if (!err.isEmpty()) {
                QString msg = err;
                const QJsonObject o = QJsonDocument::fromJson(m_errBody).object().value(QStringLiteral("error")).toObject();
                if (!o.value(QStringLiteral("message")).toString().isEmpty()) msg = o.value(QStringLiteral("message")).toString();
                emit replyFailed(msg);
            } else { Q_UNUSED(status) emit replyDone(); }
        }, 300000);
}

void LlamaServerBackend::feedSse(const QByteArray &data)
{
    m_sse += data;
    m_errBody = m_errBody.size() < 4096 ? m_errBody + data : m_errBody;
    for (;;) {
        const int nl = m_sse.indexOf('\n');
        if (nl < 0) break;
        const QByteArray line = m_sse.left(nl).trimmed();
        m_sse.remove(0, nl + 1);
        if (!line.startsWith("data:")) continue;
        const QByteArray payload = line.mid(5).trimmed();
        if (payload == "[DONE]") { m_sseDone = true; continue; }
        const QJsonObject choice = QJsonDocument::fromJson(payload).object().value(QStringLiteral("choices")).toArray().at(0).toObject();
        const QString piece = choice.value(QStringLiteral("delta")).toObject().value(QStringLiteral("content")).toString();
        if (!piece.isEmpty()) emit token(piece);
    }
}

void LlamaServerBackend::cancelChat() { m_chat.abort(); }

void LlamaServerBackend::stop()
{
    m_poll.stop(); m_health.abort(); m_chat.abort();
    m_starting = false; m_ready = false;
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->terminate();
        if (!m_proc->waitForFinished(1500)) { m_proc->kill(); m_proc->waitForFinished(1500); }
        m_proc->deleteLater();
        m_proc = nullptr;
    }
}

} // namespace hop
