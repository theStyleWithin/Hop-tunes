// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/EmuPaths.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QStandardPaths>

namespace hop::EmuPaths {

static QString dataRoot() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation); }
QString saveFolder() { return dataRoot() + QStringLiteral("/saves"); }
QString biosFolder() { return dataRoot() + QStringLiteral("/bios"); }

QString savePathFor(const QString &coreId, const QString &gamePath, const QString &suffix)
{
    // the game's file name plus a short fingerprint of where it is, so two different "Mario.sfc" files do not share a save
    QString safe;
    for (const QChar c : QFileInfo(gamePath).completeBaseName()) safe += (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') || c == QLatin1Char(' ')) ? c : QLatin1Char('_');
    const QString tag = QString::fromLatin1(QCryptographicHash::hash(QFileInfo(gamePath).absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex().left(8));
    QString core;
    for (const QChar c : coreId) core += (c.isLetterOrNumber() || c == QLatin1Char('_')) ? c : QLatin1Char('_');
    return saveFolder() + QLatin1Char('/') + core + QLatin1Char('/') + safe.left(80) + QLatin1Char('-') + tag + suffix;
}

} // namespace hop::EmuPaths
