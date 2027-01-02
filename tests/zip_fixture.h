// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once
// A one-file zip with the file stored as it is: what libretro's core downloads look like, for the tests.
#include <QByteArray>
#include <QString>
#include <zlib.h>

inline QByteArray storedZip(const QString &name, const QByteArray &data, quint32 crcOverride = 0, bool useOverride = false)
{
    auto le16 = [](QByteArray &b, quint16 v) { b.append(char(v & 0xFF)); b.append(char(v >> 8)); };
    auto le32 = [&](QByteArray &b, quint32 v) { le16(b, quint16(v & 0xFFFF)); le16(b, quint16(v >> 16)); };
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
