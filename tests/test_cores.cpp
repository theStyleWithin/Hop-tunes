// SPDX-License-Identifier: GPL-3.0-or-later
#include "emu/CoreCatalog.h"
#include "emu/CoreInstall.h"
#include "emu/Libretro.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <zlib.h>

using namespace hop;

namespace {
void le16(QByteArray &b, quint16 v) { b.append(char(v & 0xFF)); b.append(char(v >> 8)); }
void le32(QByteArray &b, quint32 v) { le16(b, quint16(v & 0xFFFF)); le16(b, quint16(v >> 16)); }

// a one-file zip with the file stored (not packed)
QByteArray zipOf(const QString &name, const QByteArray &data, quint32 crcOverride = 0, bool useOverride = false)
{
    const quint32 crc = useOverride ? crcOverride : quint32(crc32(0, reinterpret_cast<const Bytef *>(data.constData()), uInt(data.size())));
    const QByteArray n = name.toUtf8();
    QByteArray z;
    le32(z, 0x04034b50); le16(z, 20); le16(z, 0); le16(z, 0); le16(z, 0); le16(z, 0);
    le32(z, crc); le32(z, quint32(data.size())); le32(z, quint32(data.size())); le16(z, quint16(n.size())); le16(z, 0);
    z.append(n); z.append(data);
    const int cdAt = int(z.size());
    le32(z, 0x02014b50); le16(z, 20); le16(z, 20); le16(z, 0); le16(z, 0); le16(z, 0); le16(z, 0);
    le32(z, crc); le32(z, quint32(data.size())); le32(z, quint32(data.size())); le16(z, quint16(n.size())); le16(z, 0); le16(z, 0);
    le16(z, 0); le16(z, 0); le32(z, 0); le32(z, 0);
    z.append(n);
    const int cdLen = int(z.size()) - cdAt;
    le32(z, 0x06054b50); le16(z, 0); le16(z, 0); le16(z, 1); le16(z, 1); le32(z, quint32(cdLen)); le32(z, quint32(cdAt)); le16(z, 0);
    return z;
}
const QByteArray kElf = QByteArray("\x7f" "ELF", 4) + QByteArray(100, 'x');
}

class CoresTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
private slots:
    void theCatalogIsConsistent()
    {
        QVERIFY(CoreCatalog::all().size() > 30);
        QSet<QString> seen;
        for (const CoreInfo &c : CoreCatalog::all()) {
            QVERIFY2(!seen.contains(c.system + QLatin1Char('/') + c.id), qPrintable(c.id));       // no core twice for one system
            seen.insert(c.system + QLatin1Char('/') + c.id);
            QVERIFY(!c.name.isEmpty() && !c.licence.isEmpty());
            QVERIFY2(!c.id.contains(QLatin1Char('/')) && !c.id.contains(QLatin1Char('.')), qPrintable(c.id));    // an id becomes a file name
            if (c.needsGpu) QVERIFY(c.note.contains(QLatin1String("graphics card")));
        }
        QCOMPARE(CoreCatalog::forSystem("gba").first().id, QStringLiteral("mgba"));
        QVERIFY(CoreCatalog::forSystem("not a system").isEmpty());
        QVERIFY(CoreCatalog::systems().contains(QStringLiteral("snes")));
        QVERIFY(CoreCatalog::byId("snes9x") && !CoreCatalog::byId("snes9x")->freeLicence);
        QVERIFY(!CoreCatalog::byId("nonsense"));
    }
    void onlyCatalogCoresHaveADownloadAddress()
    {
        QVERIFY(CoreCatalog::downloadUrl("../../etc/passwd").isEmpty());
        QVERIFY(CoreCatalog::downloadUrl("not_in_catalog").isEmpty());
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
        if (!CoreCatalog::buildbotPlatform().isEmpty())
            QCOMPARE(CoreCatalog::downloadUrl("mgba").toString(), QStringLiteral("https://buildbot.libretro.com/nightly/linux/x86_64/latest/mgba_libretro.so.zip"));
#endif
    }
    void aCoreIsUnpackedAndKept()
    {
#if defined(Q_OS_WIN)
        QSKIP("Linux library check");
#endif
        const QString d = dir.filePath("ok");
        QVERIFY(CoreInstall::installedPath("mgba", d).isEmpty());
        QCOMPARE(CoreInstall::install("mgba", zipOf("mgba_libretro.so", kElf), d), QString());
        QVERIFY(!CoreInstall::installedPath("mgba", d).isEmpty());
        QCOMPARE(CoreInstall::installedIds(d), QStringList{QStringLiteral("mgba")});
        QCOMPARE(QFile(CoreInstall::installedPath("mgba", d)).size(), qint64(kElf.size()));
        QVERIFY(CoreInstall::remove("mgba", d));
        QVERIFY(CoreInstall::installedIds(d).isEmpty());
    }
    void badZipsAreRefusedWithAReason()
    {
        const QString d = dir.filePath("bad");
        QVERIFY(!CoreInstall::install("mgba", QByteArray("<html>not found</html>"), d).isEmpty());
        QVERIFY(!CoreInstall::install("mgba", zipOf("gambatte_libretro.so", kElf), d).isEmpty());          // another core's file
        QVERIFY(!CoreInstall::install("mgba", zipOf("../mgba_libretro.so", kElf), d).isEmpty());           // a path
        QVERIFY(!CoreInstall::install("mgba", zipOf("sub/mgba_libretro.so", kElf), d).isEmpty());
        QVERIFY(!CoreInstall::install("mgba", zipOf("mgba_libretro.so", QByteArray("MZ not a linux library")), d).isEmpty());
        QVERIFY(!CoreInstall::install("mgba", zipOf("mgba_libretro.so", kElf, 12345, true), d).isEmpty());   // checksum
        QVERIFY(!CoreInstall::install("../evil", zipOf("../evil_libretro.so", kElf), d).isEmpty());          // not in the catalog
        QVERIFY(!CoreInstall::install("mgba", zipOf("readme.txt", kElf), d).isEmpty());
        QVERIFY(CoreInstall::installedIds(d).isEmpty());                                                       // nothing was kept
        QVERIFY(!QFileInfo::exists(d + "/mgba_libretro.so.part"));
    }
    void aRealPackedCoreInstallsAndLoads()                              // HOPTUNES_TEST_CORE_ZIP=/path/2048_libretro.so.zip (libretro's own file, packed)
    {
        const QString z = qEnvironmentVariable("HOPTUNES_TEST_CORE_ZIP");
        if (z.isEmpty()) QSKIP("no real core zip given");
        QFile f(z);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString name, why;
        const QByteArray lib = CoreInstall::libraryFromZip(f.readAll(), &name, &why);
        QVERIFY2(!lib.isEmpty(), qPrintable(why));
        QVERIFY(lib.startsWith("\x7f" "ELF"));
        QCOMPARE(name, QStringLiteral("2048_libretro.so"));
    }
};

QTEST_MAIN(CoresTest)
#include "test_cores.moc"
