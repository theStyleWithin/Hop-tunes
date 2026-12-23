// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/UpdateClient.h"

#include "core/DiagLog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QTimer>

namespace hop {

namespace {
const QString kApp = QStringLiteral("updates");
}

UpdateClient::UpdateClient(AppNet *net, QObject *parent) : QObject(parent), m_net(net), m_kind(AppUpdate::installKind()), m_target(AppUpdate::runningAppImage()) {}

void UpdateClient::setDataDir(const QString &dir) { m_keepDir = dir.isEmpty() ? QString() : dir + QStringLiteral("/updates"); emit changed(); }

bool UpdateClient::allowed() const { return m_net && m_net->allowed(kApp); }

bool UpdateClient::canInstall() const
{
    return m_kind == QLatin1String("appimage") && !m_target.isEmpty() && !m_keepDir.isEmpty() && !m_release.assetName.isEmpty() && !m_release.sumsUrl.isEmpty()
           && AppUpdate::compareVersions(m_release.version, m_current) > 0;
}

void UpdateClient::fail(const QString &why)
{
    ++m_run;
    m_state = QStringLiteral("failed"); m_error = why;
    if (m_net) m_net->close(kApp);
    DiagLog::note(QStringLiteral("update: ") + why);
    emit changed();
}

void UpdateClient::check()
{
    if (m_state == QLatin1String("checking") || m_state == QLatin1String("downloading")) return;
    if (!allowed()) { m_state = QStringLiteral("failed"); m_error = QStringLiteral("allow update checks first (the internet switch above): Hop-tunes only talks to GitHub when you press this"); emit changed(); return; }
    m_state = QStringLiteral("checking"); m_error.clear(); m_release = {};
    const quint64 run = ++m_run;
    m_net->open(kApp);
    emit changed();
    QPointer<UpdateClient> self(this);
    m_net->get(kApp, QUrl(QString::fromLatin1(AppUpdate::kRepoApi)), [self, run](NetReply r) {
        if (!self || run != self->m_run) return;
        if (!r.error.isEmpty()) { self->fail(r.error); return; }
        QString why;
        AppUpdate::Release rel;
        if (!AppUpdate::parseRelease(r.body, &rel, &why)) { self->fail(why); return; }
        self->m_release = rel;
        self->m_net->close(kApp);
        self->m_state = AppUpdate::compareVersions(rel.version, self->m_current) > 0 ? QStringLiteral("available") : QStringLiteral("uptodate");
        DiagLog::note(QStringLiteral("update check: latest is %1, this is %2").arg(rel.version, self->m_current));
        emit self->changed();
    }, [] { NetLimits l; l.maxBody = 2 * 1024 * 1024; return l; }());
}

void UpdateClient::download()
{
    if (m_state != QLatin1String("available") || !canInstall() || !allowed()) return;
    m_error.clear(); m_have = 0; m_total = 0;
    if (m_release.assetSize > kMaxFile) { fail(QStringLiteral("that file is bigger than Hop-tunes will download here")); return; }
    if (!QDir().mkpath(m_keepDir)) { fail(QStringLiteral("the folder for the download could not be made")); return; }
    m_part = m_keepDir + QStringLiteral("/download.part");
    QFile::remove(m_part);
    m_state = QStringLiteral("downloading");
    const quint64 run = ++m_run;
    m_net->open(kApp);
    emit changed();
    QPointer<UpdateClient> self(this);
    NetLimits l; l.maxBody = 1024 * 1024;
    m_net->get(kApp, m_release.sumsUrl, [self, run](NetReply r) {
        if (!self || run != self->m_run) return;
        if (!r.error.isEmpty()) { self->fail(r.error); return; }
        self->m_sha = AppUpdate::sha256For(QString::fromUtf8(r.body), self->m_release.assetName);
        if (self->m_sha.isEmpty()) { self->fail(QStringLiteral("the release does not list a checksum for its file, so nothing was installed")); return; }
        self->nextSlice();
    }, l);
}

void UpdateClient::nextSlice()
{
    NetLimits l;
    l.maxBody = kSlice + 1024 * 1024;
    l.timeoutMs = 120000;
    l.rangeStart = m_have;
    l.rangeLength = kSlice;
    const quint64 run = m_run;
    QPointer<UpdateClient> self(this);
    m_net->get(kApp, m_release.assetUrl, [self, run](NetReply r) {
        if (!self || run != self->m_run) return;
        const bool end416 = r.status == 416 && self->m_have > 0;
        if (!end416) {
            if (!r.error.isEmpty()) { self->fail(r.error); return; }
            if (r.status == 200 && self->m_have > 0) { self->fail(QStringLiteral("the download server does not support carrying on a download")); return; }
            QFile f(self->m_part);
            if (!f.open(self->m_have > 0 ? QIODevice::WriteOnly | QIODevice::Append : QIODevice::WriteOnly | QIODevice::Truncate) || f.write(r.body) != r.body.size()) {
                self->fail(QStringLiteral("could not write the downloaded file (is there room on the disk?)")); return; }
            f.close();
            self->m_have += r.body.size();
            if (r.total > 0) self->m_total = r.total; else if (r.status == 200) self->m_total = self->m_have;
            if (self->m_have > kMaxFile) { self->fail(QStringLiteral("that file is bigger than Hop-tunes will download here")); return; }
            emit self->changed();
        }
        const bool done = end416 || r.body.isEmpty() || (self->m_total > 0 && self->m_have >= self->m_total) || (self->m_total <= 0 && r.body.size() < kSlice);
        if (!done) { QTimer::singleShot(0, self, [self, run] { if (self && run == self->m_run) self->nextSlice(); }); return; }
        self->finishDownload();
    }, l);
}

void UpdateClient::finishDownload()
{
    QFile f(m_part);
    if (!f.open(QIODevice::ReadOnly)) { fail(QStringLiteral("the downloaded file cannot be read")); return; }
    if (m_release.assetSize > 0 && f.size() != m_release.assetSize) { f.close(); QFile::remove(m_part); fail(QStringLiteral("the download stopped early or came out the wrong size, so nothing was installed. press download to try again")); return; }
    const QByteArray head = f.read(4);
    f.seek(0);
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) { fail(QStringLiteral("the downloaded file cannot be read")); return; }
    f.close();
    if (QString::fromLatin1(h.result().toHex()) != m_sha) { QFile::remove(m_part); fail(QStringLiteral("the download does not match the release's checksum, so nothing was installed")); return; }
    if (head != QByteArray("\x7f" "ELF", 4)) { QFile::remove(m_part); fail(QStringLiteral("the download is not a program file, so nothing was installed")); return; }
    const QString err = AppUpdate::install(m_part, m_target, m_keepDir, m_current);
    QFile::remove(m_part);
    if (!err.isEmpty()) { fail(err); return; }
    m_net->close(kApp);
    m_state = QStringLiteral("installed");
    DiagLog::note(QStringLiteral("update: installed %1 (the previous version %2 is kept)").arg(m_release.version, m_current));
    emit changed();
}

void UpdateClient::cancel()
{
    if (m_state != QLatin1String("downloading") && m_state != QLatin1String("checking")) return;
    ++m_run;
    if (m_net) m_net->close(kApp);
    QFile::remove(m_part);
    m_state = m_release.version.isEmpty() ? QStringLiteral("idle") : QStringLiteral("available");
    emit changed();
}

QString UpdateClient::rollback()
{
    if (m_kind != QLatin1String("appimage") || m_target.isEmpty() || m_keepDir.isEmpty()) return QStringLiteral("going back to a previous version works for the AppImage; other installs use their package manager or the releases page");
    const QString prevVersion = AppUpdate::previousVersion(m_keepDir);
    const QString err = AppUpdate::rollback(m_target, m_keepDir, m_current);
    if (!err.isEmpty()) { DiagLog::note(QStringLiteral("update: could not go back: ") + err); return err; }
    DiagLog::note(QStringLiteral("update: went back to %1").arg(prevVersion));
    m_state = QStringLiteral("installed");
    m_release = {};
    m_release.version = prevVersion;
    emit changed();
    return {};
}

void UpdateClient::openReleasePage()
{
    emit openPageRequested(QUrl(m_release.pageUrl.isEmpty() ? QString::fromLatin1(AppUpdate::kReleasePage) : m_release.pageUrl));
}

} // namespace hop
