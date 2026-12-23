// SPDX-License-Identifier: LicenseRef-REE-2.0
// The helper the emulator tests start (the real program does the same from its own main).
#include "emu/EmuHost.h"

#include <QCoreApplication>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return hop::runEmulatorHost(argc, argv);
}
