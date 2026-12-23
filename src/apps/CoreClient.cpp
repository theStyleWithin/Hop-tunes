// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/CoreClient.h"

#include "core/DiagLog.h"
#include "emu/CoreCatalog.h"
#include "emu/CoreInstall.h"

namespace hop {

QString CoreClient::folder() const { return m_dir.isEmpty() ? CoreInstall::folder() : m_dir; }

QString CoreClient::download(const QString &id)
{
    if (m_status.value(QStringLiteral("state")).toString() == QLatin1String("running")) return QStringLiteral("a core is already being downloaded");
    const CoreInfo *c = CoreCatalog::byId(id);
    if (!c) return QStringLiteral("that core is not on the list");
    const QUrl url = CoreCatalog::downloadUrl(id);
    if (url.isEmpty()) return QStringLiteral("libretro builds no cores for this kind of computer (use an emulator program instead)");
    QString why;
    if (!AppNet::urlAllowed(QStringLiteral("cores"), url, &why)) return why;
    if (!m_net || !m_net->allowed(QStringLiteral("cores")))
        return QStringLiteral("allow the emulator downloads to use the internet first (settings > games): it is used for nothing else");
    const quint64 run = ++m_run;
    m_status = {{QStringLiteral("state"), QStringLiteral("running")}, {QStringLiteral("id"), id}, {QStringLiteral("error"), QString()}, {QStringLiteral("downloaded"), 0}, {QStringLiteral("total"), 0}};
    m_net->open(QStringLiteral("cores"));
    DiagLog::note(QStringLiteral("cores: downloading %1").arg(id));
    emit statusChanged();
    NetLimits l;
    l.maxBody = 300LL * 1024 * 1024;
    l.timeoutMs = 600000;
    QPointer<CoreClient> self(this);
    m_net->get(QStringLiteral("cores"), url, [self, id, run](NetReply r) {
        if (!self || run != self->m_run) return;
        if (!r.error.isEmpty()) { self->end(QStringLiteral("failed"), r.error); return; }
        if (r.status != 200) { self->end(QStringLiteral("failed"), QStringLiteral("libretro's server answered %1: that core has no build for this computer right now").arg(r.status)); return; }
        self->m_status.insert(QStringLiteral("downloaded"), r.body.size());
        self->m_status.insert(QStringLiteral("total"), r.body.size());
        const QString problem = CoreInstall::install(id, r.body, self->m_dir);
        self->end(problem.isEmpty() ? QStringLiteral("done") : QStringLiteral("failed"), problem);
    }, l);
    return {};
}

void CoreClient::cancel()
{
    if (m_status.value(QStringLiteral("state")).toString() != QLatin1String("running")) return;
    ++m_run;
    end(QStringLiteral("failed"), QStringLiteral("stopped"));
}

void CoreClient::end(const QString &state, const QString &error)
{
    m_status.insert(QStringLiteral("state"), state);
    m_status.insert(QStringLiteral("error"), error);
    if (m_net) m_net->close(QStringLiteral("cores"));
    DiagLog::note(state == QLatin1String("done") ? QStringLiteral("cores: a core was installed") : QStringLiteral("cores: a download stopped (%1)").arg(error));
    emit statusChanged();
}

} // namespace hop
