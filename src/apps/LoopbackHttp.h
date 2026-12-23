// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTcpSocket>

#include <functional>


class QTimer;

namespace hop {

// A small HTTP client that talks ONLY to this computer (127.0.0.1): it is how Notesy speaks to her local engine (llama-server). It never
// takes a host name: the address is fixed, so nothing here can reach the internet (the internet goes through the gateway, net/AppNet).
// Handles what the engine sends: a status line, headers, and a body that is either plain or chunked (a streamed answer).
class LoopbackHttp : public QObject {
    Q_OBJECT
public:
    using Data = std::function<void(const QByteArray &)>;               // some body bytes (already un-chunked)
    using Done = std::function<void(int status, const QString &error)>; // once: status 0 and a plain sentence when it failed
    explicit LoopbackHttp(QObject *parent = nullptr);
    ~LoopbackHttp() override;

    // idleMs: how long nothing may arrive before it gives up
    void request(quint16 port, const QByteArray &method, const QByteArray &path, const QByteArray &body, Data onData, Done onDone, int idleMs = 120000);
    void abort();                                                       // no more calls after this
    bool busy() const { return m_sock != nullptr; }

private:
    void onRead();
    void finish(int status, const QString &error);
    bool feedBody(QByteArray &buf);

    QPointer<QTcpSocket> m_sock;
    QTimer *m_idle = nullptr;
    Data m_data;
    Done m_done;
    QByteArray m_buf;
    bool m_headers = false, m_chunked = false;
    qint64 m_left = -1;          // body bytes still to come (content-length), -1 = until the end
    qint64 m_chunkLeft = -1;     // inside a chunk: bytes left; -1 = expecting a size line
    int m_status = 0;
    bool m_finished = true;
};

} // namespace hop
