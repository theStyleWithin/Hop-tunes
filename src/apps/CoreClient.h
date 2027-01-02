// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "net/AppNet.h"

#include <QObject>
#include <QPointer>
#include <QVariantMap>

namespace hop {

// Downloads a libretro core (an emulator RetroArch also uses) from libretro's build server, through the gateway (app "cores", one host:
// buildbot.libretro.com), only when the person presses the button, and keeps it with CoreInstall. Nothing is sent but the core's name.
class CoreClient : public QObject {
    Q_OBJECT
public:
    explicit CoreClient(AppNet *net, QObject *parent = nullptr) : QObject(parent), m_net(net) {}
    // the folder cores are kept in (a test points it elsewhere)
    void setFolder(const QString &dir) { m_dir = dir; }
    QString folder() const;
    // "" when started, else why not (not allowed, not on the list, no build for this computer, one is already coming)
    QString download(const QString &id);
    void cancel();
    // {state: "idle"|"running"|"done"|"failed", id, error, downloaded, total}
    QVariantMap status() const { return m_status; }
signals:
    void statusChanged();
private:
    void end(const QString &state, const QString &error);
    AppNet *m_net;
    QString m_dir;
    QVariantMap m_status{{QStringLiteral("state"), QStringLiteral("idle")}, {QStringLiteral("id"), QString()}, {QStringLiteral("error"), QString()}};
    quint64 m_run = 0;
};

} // namespace hop
