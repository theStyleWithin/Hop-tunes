// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/CoreCatalog.h"

#include <QSysInfo>

namespace hop {

namespace {
struct Row { const char *system, *id, *name, *licence; bool free, gpu; const char *bios, *note; };
const Row kRows[] = {
    {"nes", "fceumm", "FCEUmm", "GPLv2", true, false, "", "Fast and widely compatible"},
    {"nes", "mesen", "Mesen", "GPLv3", true, false, "", "Very accurate"},
    {"snes", "bsnes", "bsnes", "GPLv3", true, false, "", "Very accurate; wants a fairly fast computer"},
    {"snes", "snes9x", "Snes9x", "Non-commercial", false, false, "", "Fast; free for home use only"},
    {"gb", "gambatte", "Gambatte", "GPLv2", true, false, "", "Accurate Game Boy and Game Boy Color"},
    {"gb", "sameboy", "SameBoy", "MIT", true, false, "", "Very accurate"},
    {"gbc", "gambatte", "Gambatte", "GPLv2", true, false, "", "Accurate Game Boy and Game Boy Color"},
    {"gbc", "sameboy", "SameBoy", "MIT", true, false, "", "Very accurate"},
    {"gba", "mgba", "mGBA", "MPLv2.0", true, false, "A GBA BIOS file is optional", "Accurate and fast"},
    {"gba", "gpsp", "gpSP", "GPLv2", true, false, "A GBA BIOS file is wanted", "Fast, for slow computers"},
    {"genesis", "blastem", "BlastEm", "GPLv3", true, false, "", "Very accurate Mega Drive / Genesis"},
    {"genesis", "picodrive", "PicoDrive", "MAME", false, false, "", "Mega Drive, Sega CD and 32X in one; free for home use only"},
    {"genesis", "genesis_plus_gx", "Genesis Plus GX", "Non-commercial", false, false, "", "Very compatible; free for home use only"},
    {"mastersystem", "gearsystem", "Gearsystem", "GPLv3", true, false, "", "Master System, Game Gear, SG-1000"},
    {"mastersystem", "smsplus", "SMS Plus GX", "GPLv2", true, false, "", ""},
    {"gamegear", "gearsystem", "Gearsystem", "GPLv3", true, false, "", "Master System, Game Gear, SG-1000"},
    {"gamegear", "smsplus", "SMS Plus GX", "GPLv2", true, false, "", ""},
    {"sg1000", "gearsystem", "Gearsystem", "GPLv3", true, false, "", "Master System, Game Gear, SG-1000"},
    {"segacd", "picodrive", "PicoDrive", "MAME", false, false, "A Sega CD BIOS file is needed", "Free for home use only"},
    {"segacd", "genesis_plus_gx", "Genesis Plus GX", "Non-commercial", false, false, "A Sega CD BIOS file is needed", "Free for home use only"},
    {"sega32x", "picodrive", "PicoDrive", "MAME", false, false, "", "Free for home use only"},
    {"pce", "mednafen_pce_fast", "Beetle PCE Fast", "GPLv2", true, false, "A CD-ROM BIOS file is needed for CD games", "PC Engine / TurboGrafx-16"},
    {"pce", "geargrafx", "Geargrafx", "GPLv3", true, false, "A CD-ROM BIOS file is needed for CD games", ""},
    {"psx", "pcsx_rearmed", "PCSX ReARMed", "GPLv2", true, false, "A PlayStation BIOS file (scph5501.bin and similar) is strongly advised", "Fast; the software renderer works on any computer"},
    {"psx", "mednafen_psx", "Beetle PSX", "GPLv2", true, false, "A PlayStation BIOS file (scph5501.bin and similar) is needed", "Accurate, heavier"},
    {"n64", "mupen64plus_next", "Mupen64Plus-Next", "GPLv2", true, true, "", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"n64", "parallel_n64", "ParaLLEl N64", "GPLv2", true, true, "", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"nds", "melonds", "melonDS", "GPLv3", true, false, "DS BIOS files are advised (bios7.bin bios9.bin firmware.bin)", "Software drawing works on any computer"},
    {"nds", "melondsds", "melonDS DS", "GPLv3", true, false, "DS BIOS files are advised", ""},
    {"3ds", "azahar", "Azahar", "GPLv2", true, true, "", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"3ds", "citra", "Citra", "GPLv2", true, true, "", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"psp", "ppsspp", "PPSSPP", "GPLv2", true, true, "", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"gamecube", "dolphin", "Dolphin", "GPLv2+", true, true, "", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"wii", "dolphin", "Dolphin", "GPLv2+", true, true, "", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"dreamcast", "flycast", "Flycast", "GPLv2", true, true, "Dreamcast BIOS files (dc_boot.bin, dc_flash.bin) are needed", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"saturn", "mednafen_saturn", "Beetle Saturn", "GPLv2", true, true, "A Saturn BIOS file is needed", "Needs the graphics card: Hop-tunes cannot run it yet"},
    {"ngp", "mednafen_ngp", "Beetle NeoGeo Pocket", "GPLv2", true, false, "", "Neo Geo Pocket and Color"},
    {"wonderswan", "mednafen_wswan", "Beetle WonderSwan", "GPLv2", true, false, "", ""},
    {"atari2600", "stella2023", "Stella", "GPLv2", true, false, "", ""},
    {"atari7800", "prosystem", "ProSystem", "GPLv2", true, false, "An Atari 7800 BIOS file is advised", ""},
    {"lynx", "handy", "Handy", "Zlib", true, false, "A Lynx BIOS file (lynxboot.img) is needed", ""},
    {"msx", "bluemsx", "blueMSX", "GPLv2", true, false, "MSX BIOS files are needed (a Machines folder)", ""},
    {"msx", "openmsx", "openMSX", "GPLv2", true, false, "MSX BIOS files are needed", ""},
    {"c64", "vice_x64", "VICE (C64)", "GPLv2", true, false, "", ""},
    {"amiga", "puae", "PUAE", "GPLv2", true, false, "A Kickstart ROM is advised (kick34005.A500 and similar)", ""},
    {"zxspectrum", "fuse", "Fuse", "GPLv3", true, false, "", ""},
    {"dos", "dosbox_pure", "DOSBox Pure", "GPLv2", true, false, "", "DOS games, ZIPs or folders"},
};
}

QList<CoreInfo> CoreCatalog::all()
{
    QList<CoreInfo> out;
    for (const Row &r : kRows) {
        CoreInfo c;
        c.id = QString::fromLatin1(r.id); c.name = QString::fromLatin1(r.name); c.system = QString::fromLatin1(r.system);
        c.licence = QString::fromLatin1(r.licence); c.freeLicence = r.free; c.needsGpu = r.gpu; c.bios = QString::fromLatin1(r.bios); c.note = QString::fromLatin1(r.note);
        out.append(c);
    }
    return out;
}

QList<CoreInfo> CoreCatalog::forSystem(const QString &system)
{
    QList<CoreInfo> out;
    for (const CoreInfo &c : all()) if (c.system == system) out.append(c);
    return out;
}

const CoreInfo *CoreCatalog::byId(const QString &id)
{
    static const QList<CoreInfo> list = all();
    for (const CoreInfo &c : list) if (c.id == id) return &c;
    return nullptr;
}

QStringList CoreCatalog::systems()
{
    QStringList out;
    for (const Row &r : kRows) { const QString s = QString::fromLatin1(r.system); if (!out.contains(s)) out << s; }
    return out;
}

QString CoreCatalog::buildbotPlatform()
{
#if defined(Q_OS_ANDROID)
    return {};                       // Android does not let a program load a library it downloaded
#elif defined(Q_OS_LINUX)
    if (QSysInfo::currentCpuArchitecture() == QLatin1String("x86_64")) return QStringLiteral("linux/x86_64");
    return {};
#elif defined(Q_OS_WIN)
    if (QSysInfo::currentCpuArchitecture() == QLatin1String("x86_64")) return QStringLiteral("windows/x86_64");
    return {};
#else
    return {};
#endif
}

QString CoreCatalog::libraryFileName(const QString &id)
{
#if defined(Q_OS_WIN)
    return id + QStringLiteral("_libretro.dll");
#else
    return id + QStringLiteral("_libretro.so");
#endif
}

QUrl CoreCatalog::downloadUrl(const QString &id)
{
    const QString p = buildbotPlatform();
    if (p.isEmpty() || !byId(id)) return {};
    return QUrl(QStringLiteral("https://buildbot.libretro.com/nightly/%1/latest/%2.zip").arg(p, libraryFileName(id)));
}

} // namespace hop
