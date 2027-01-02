// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/LoopbackHttp.h"

#include <QHostAddress>
#include <QTcpSocket>
#include <QTimer>

namespace hop {

LoopbackHttp::LoopbackHttp(QObject *parent) : QObject(parent)
{
    m_idle = new QTimer(this);
    m_idle->setSingleShot(true);
    connect(m_idle, &QTimer::timeout, this, [this] { finish(0, QStringLiteral("the local engine stopped answering")); });
}

LoopbackHttp::~LoopbackHttp() { abort(); }

void LoopbackHttp::request(quint16 port, const QByteArray &method, const QByteArray &path, const QByteArray &body, Data onData, Done onDone, int idleMs)
{
    abort();
    m_data = std::move(onData);
    m_done = std::move(onDone);
    m_buf.clear(); m_headers = false; m_chunked = false; m_left = -1; m_chunkLeft = -1; m_status = 0; m_finished = false;
    m_sock = new QTcpSocket(this);
    QTcpSocket *s = m_sock;
    connect(s, &QTcpSocket::connected, this, [s, method, path, body] {
        QByteArray req = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\nAccept: */*\r\n";
        if (!body.isEmpty()) req += "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
        req += "\r\n" + body;
        s->write(req);
    });
    connect(s, &QTcpSocket::readyRead, this, &LoopbackHttp::onRead);
    connect(s, &QTcpSocket::disconnected, this, [this] { onRead(); finish(m_status, m_status == 0 ? QStringLiteral("the local engine closed the connection") : QString()); });
    connect(s, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError e) {
        if (e == QAbstractSocket::RemoteHostClosedError) return;     // the normal end of a response
        finish(0, QStringLiteral("could not reach the local engine"));
    });
    m_idle->start(idleMs);
    s->connectToHost(QHostAddress::LocalHost, port);                 // the only place a connection is opened: this computer
}

void LoopbackHttp::abort()
{
    m_finished = true;
    m_idle->stop();
    m_data = nullptr; m_done = nullptr;
    if (m_sock) { m_sock->disconnect(this); m_sock->abort(); m_sock->deleteLater(); m_sock = nullptr; }
}

void LoopbackHttp::finish(int status, const QString &error)
{
    if (m_finished) return;
    m_finished = true;
    m_idle->stop();
    Done done = std::move(m_done);
    m_data = nullptr; m_done = nullptr;
    if (m_sock) { m_sock->disconnect(this); m_sock->abort(); m_sock->deleteLater(); m_sock = nullptr; }
    if (done) done(error.isEmpty() ? status : 0, error.isEmpty() && (status < 200 || status >= 300) ? QStringLiteral("the local engine answered %1").arg(status) : error);
}

// returns true when the body is complete
bool LoopbackHttp::feedBody(QByteArray &buf)
{
    if (!m_chunked) {
        if (!buf.isEmpty()) {
            const QByteArray part = m_left >= 0 ? buf.left(m_left) : buf;
            if (m_left >= 0) m_left -= part.size();
            buf.clear();
            if (m_data && !part.isEmpty()) m_data(part);
        }
        return m_left == 0;
    }
    for (;;) {
        if (m_chunkLeft == -2) {                                     // the CRLF after a chunk
            if (buf.size() < 2) return false;
            buf.remove(0, 2);
            m_chunkLeft = -1;
        }
        if (m_chunkLeft == -1) {                                     // a size line
            const int nl = buf.indexOf("\r\n");
            if (nl < 0) return false;
            bool ok = false;
            const qint64 n = buf.left(nl).split(';').value(0).trimmed().toLongLong(&ok, 16);
            buf.remove(0, nl + 2);
            if (!ok) { finish(0, QStringLiteral("the local engine sent something unexpected")); return false; }
            if (n == 0) return true;
            m_chunkLeft = n;
        }
        if (buf.isEmpty()) return false;
        const QByteArray part = buf.left(m_chunkLeft);
        buf.remove(0, part.size());
        m_chunkLeft -= part.size();
        if (m_data && !part.isEmpty()) m_data(part);
        if (m_chunkLeft > 0) return false;
        m_chunkLeft = -2;
    }
}

void LoopbackHttp::onRead()
{
    if (m_finished || !m_sock) return;
    m_buf += m_sock->readAll();
    m_idle->start();
    if (!m_headers) {
        const int end = m_buf.indexOf("\r\n\r\n");
        if (end < 0) return;
        const QList<QByteArray> lines = m_buf.left(end).split('\n');
        const QList<QByteArray> st = lines.value(0).trimmed().split(' ');
        m_status = st.value(1).toInt();
        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray l = lines[i].trimmed();
            const int c = l.indexOf(':');
            if (c < 0) continue;
            const QByteArray k = l.left(c).trimmed().toLower(), v = l.mid(c + 1).trimmed();
            if (k == "transfer-encoding" && v.toLower().contains("chunked")) m_chunked = true;
            if (k == "content-length") m_left = v.toLongLong();
        }
        m_buf.remove(0, end + 4);
        m_headers = true;
        if (m_status == 0) { finish(0, QStringLiteral("the local engine sent something unexpected")); return; }
    }
    QByteArray buf = std::move(m_buf);
    m_buf.clear();
    const bool done = feedBody(buf);
    if (m_finished) return;
    m_buf = buf;
    if (done) finish(m_status, QString());
}

} // namespace hop
