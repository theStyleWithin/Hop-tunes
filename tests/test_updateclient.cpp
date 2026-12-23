// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/UpdateClient.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QtTest>

using namespace hop;

namespace {

// answers from fixtures: the release information, the checksum list and the release file (in slices, like the real server)
class ReleaseTransport : public NetTransport {
public:
    QByteArray releaseJson, sums, file;
    QStringList urls;
    bool failRelease = false;
    void get(const QUrl &url, const QByteArray &, const QByteArray &, NetLimits l, Done done) override
    {
        urls << url.toString();
        NetReply r;
        if (url.host() == "api.github.com") { if (failRelease) r.error = QStringLiteral("no connection"); else { r.status = 200; r.body = releaseJson; } }
        else if (url.path().endsWith("SHA256SUMS")) { r.status = 200; r.body = sums; }
        else if (l.rangeStart >= file.size()) { r.status = 416; r.error = QStringLiteral("the site answered 416"); }
        else { r.status = 206; r.body = file.mid(l.rangeStart, l.rangeLength); r.total = file.size(); }
        QTimer::singleShot(0, this, [done, r] { done(r); });
    }
    void abortAll() override {}
};

QByteArray releaseFor(const QString &tag, qint64 size, bool pre = false)
{
    const QString base = QStringLiteral("https://github.com/theStyleWithin/Hop-tunes/releases/download/") + tag + QStringLiteral("/");
    const QString name = QStringLiteral("Hop-tunes-%1-x86_64.AppImage").arg(tag.mid(1));
    auto asset = [&](const QString &n, qint64 s) { return QJsonObject{{"name", n}, {"browser_download_url", base + n}, {"size", double(s)}}; };
    return QJsonDocument(QJsonObject{{"tag_name", tag}, {"name", "Hop-tunes " + tag}, {"body", "fixes"}, {"prerelease", pre},
                                     {"html_url", "https://github.com/theStyleWithin/Hop-tunes/releases/tag/" + tag},
                                     {"assets", QJsonArray{asset(name, size), asset("SHA256SUMS", 100)}}}).toJson();
}

QByteArray fakeAppImage(const QByteArray &tag) { return QByteArray("\x7f" "ELF", 4) + tag + QByteArray(40, 'x'); }

} // namespace

class TestUpdateClient : public QObject {
    Q_OBJECT
    QTemporaryDir m_tmp;

    struct Rig {
        AppNet net;
        UpdateClient client{&net};
        ReleaseTransport *t = nullptr;
        QString target, data;
        explicit Rig(const QString &root, const QString &current = QStringLiteral("1.16.1"))
        {
            auto tr = std::make_unique<ReleaseTransport>();
            t = tr.get();
            net.setTransport(std::move(tr));
            data = root + "/data"; target = root + "/apps/Hop-tunes.AppImage";
            QDir().mkpath(root + "/apps");
            QFile f(target); f.open(QIODevice::WriteOnly); f.write(fakeAppImage("OLD")); f.close();
            QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
            client.setCurrentVersion(current);
            client.setDataDir(data);
            client.setInstallForTest(QStringLiteral("appimage"), target);
        }
        void publish(const QString &tag, bool good = true)
        {
            t->file = fakeAppImage(tag.toUtf8());
            t->releaseJson = releaseFor(tag, t->file.size());
            const QString hash = good ? QString::fromLatin1(QCryptographicHash::hash(t->file, QCryptographicHash::Sha256).toHex()) : QString(64, QLatin1Char('0'));
            t->sums = (hash + QStringLiteral("  Hop-tunes-%1-x86_64.AppImage\n").arg(tag.mid(1))).toUtf8();
        }
        QByteArray targetBytes() const { QFile f(target); f.open(QIODevice::ReadOnly); return f.readAll(); }
    };

private slots:
    void nothingIsAskedUntilAllowedAndPressed()
    {
        Rig r(m_tmp.path() + "/a");
        r.publish("v1.17.0");
        r.client.check();
        QCOMPARE(r.client.state(), QStringLiteral("failed"));
        QVERIFY(r.client.error().contains("allow update checks"));
        QVERIFY(r.t->urls.isEmpty());                                                    // no request at all
    }
    void aNewerReleaseIsFoundAndAnOlderOrEqualOneIsNot()
    {
        Rig r(m_tmp.path() + "/b");
        r.net.setAllowed("updates", true);
        r.publish("v1.17.0");
        r.client.check();
        QTRY_COMPARE(r.client.state(), QStringLiteral("available"));
        QCOMPARE(r.client.latest(), QStringLiteral("1.17.0"));
        QVERIFY(r.client.canInstall());
        QCOMPARE(r.t->urls, QStringList{"https://api.github.com/repos/theStyleWithin/Hop-tunes/releases/latest"});
        r.client.setCurrentVersion("1.17.0");
        r.client.check();
        QTRY_COMPARE(r.client.state(), QStringLiteral("uptodate"));
        QVERIFY(!r.client.canInstall());
    }
    void aBetaIsNeverOffered()
    {
        Rig r(m_tmp.path() + "/c");
        r.net.setAllowed("updates", true);
        r.t->releaseJson = releaseFor("v1.18.0", 10, true);
        r.client.check();
        QTRY_COMPARE(r.client.state(), QStringLiteral("failed"));
        QVERIFY(r.client.latest().isEmpty());
    }
    void downloadChecksInstallsAndKeepsTheOldVersion()
    {
        Rig r(m_tmp.path() + "/d");
        r.net.setAllowed("updates", true);
        r.publish("v1.17.0");
        r.client.check();
        QTRY_COMPARE(r.client.state(), QStringLiteral("available"));
        r.client.download();
        QTRY_COMPARE(r.client.state(), QStringLiteral("installed"));
        QCOMPARE(r.targetBytes(), fakeAppImage("v1.17.0"));
        QVERIFY(QFileInfo(r.target).isExecutable());
        QCOMPARE(r.client.previous(), QStringLiteral("1.16.1"));
        QVERIFY(!QFileInfo::exists(r.data + "/updates/download.part"));
        // only github's release addresses were used
        for (const QString &u : r.t->urls) QVERIFY2(u.startsWith("https://api.github.com/") || u.startsWith("https://github.com/theStyleWithin/Hop-tunes/releases/download/"), qPrintable(u));

        // going back: the old file runs again, and the new one can be gone forward to
        QVERIFY(r.client.rollback().isEmpty());
        QCOMPARE(r.targetBytes(), fakeAppImage("OLD"));
        QCOMPARE(r.client.previous(), QStringLiteral("1.16.1"));                         // (the version that was running when going back: this test keeps one current version)
    }
    void aWrongChecksumInstallsNothing()
    {
        Rig r(m_tmp.path() + "/e");
        r.net.setAllowed("updates", true);
        r.publish("v1.17.0", false);
        r.client.check();
        QTRY_COMPARE(r.client.state(), QStringLiteral("available"));
        r.client.download();
        QTRY_COMPARE(r.client.state(), QStringLiteral("failed"));
        QVERIFY(r.client.error().contains("checksum"));
        QCOMPARE(r.targetBytes(), fakeAppImage("OLD"));                                  // the running file is untouched
        QVERIFY(r.client.previous().isEmpty());
        QVERIFY(!QFileInfo::exists(r.data + "/updates/download.part"));
    }
    void aPackageInstallOrAFlatpakIsToldNotReplaced()
    {
        for (const char *kind : {"flatpak", "package", "windows", "android"}) {
            Rig r(m_tmp.path() + "/f" + kind);
            r.net.setAllowed("updates", true);
            r.publish("v1.17.0");
            r.client.setInstallForTest(kind, QString());
            r.client.check();
            QTRY_COMPARE(r.client.state(), QStringLiteral("available"));
            QVERIFY2(!r.client.canInstall(), kind);
            r.client.download();                                                         // does nothing
            QCOMPARE(r.client.state(), QStringLiteral("available"));
            QVERIFY(!r.client.rollback().isEmpty());
        }
    }
    void aFailedLookupSaysWhy()
    {
        Rig r(m_tmp.path() + "/g");
        r.net.setAllowed("updates", true);
        r.t->failRelease = true;
        r.client.check();
        QTRY_COMPARE(r.client.state(), QStringLiteral("failed"));
        QVERIFY(r.client.error().contains("no connection"));
    }
    void theGatewayDeclaresOnlyGithub()
    {
        QCOMPARE(AppNet::hostsFor("updates"), (QStringList{"api.github.com", "github.com"}));
        QVERIFY(AppNet::urlAllowed("updates", QUrl("https://objects.githubusercontent.com/x")));
        QVERIFY(!AppNet::urlAllowed("updates", QUrl("https://example.com/x")));
        QVERIFY(!AppNet::urlAllowed("updates", QUrl("http://github.com/x")));
        QVERIFY(!AppNet::urlAllowed("updates", QUrl("https://notgithubusercontent.com/x")));
    }
};

QTEST_MAIN(TestUpdateClient)
#include "test_updateclient.moc"
