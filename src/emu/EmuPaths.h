// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QString>

namespace hop::EmuPaths {
QString saveFolder();       // battery saves and save states (this computer only), one folder per core
QString biosFolder();       // the "system" folder cores look in for BIOS files
// <saveFolder>/<core>/<game name>-<short fingerprint of where it is><suffix>
QString savePathFor(const QString &coreId, const QString &gamePath, const QString &suffix);
}
