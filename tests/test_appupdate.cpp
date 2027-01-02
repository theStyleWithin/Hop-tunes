// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "core/AppUpdate.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace hop::AppUpdate;

namespace {
QByteArray release(const QString &tag, bool draft = false, bool pre = false, bool goodHost = true)
{
    const QString base = (goodHost ? QStringLiteral("https://github.com/theStyleWithin/Hop-tunes/releases/download/") : QStringLiteral("https://evil.example/theStyleWithin/Hop-tunes/releases/download/")) + tag + QStringLiteral("/");
    auto asset = [&](const QString &name, int size) { return QJsonObject{{"name", name}, {"browser_download_url", base + name}, {"size", size}}; };
    const QJsonObject o{{"tag_name", tag}, {"name", "Hop-tunes " + tag}, {"body", "what is new"},
                        {"html_url", "https://github.com/theStyleWithin/Hop-tunes/releases/tag/" + tag}, {"draft", draft}, {"prerelease", pre},
                        {"assets", QJsonArray{asset("Hop-tunes-1.17.0-x86_64.AppImage.zsync", 10), asset("Hop-tunes-1.17.0-x86_64.AppImage", 123456), asset("SHA256SUMS", 200)}}};
    return QJsonDocument(o).toJson();
}
void write(const QString &path, const QByteArray &data) { QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(data); }
QByteArray read(const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
}

class TestAppUpdate : public QObject {
    Q_OBJECT
private slots:
    void versionsCompareByNumberNotByText()
    {
        QCOMPARE(compareVersions("1.16.1", "1.17.0"), -1);
        QCOMPARE(compareVersions("v1.17.0", "1.17.0"), 0);
        QCOMPARE(compareVersions("1.9.0", "1.10.0"), -1);                 // not "1.9" > "1.10" as text
        QCOMPARE(compareVersions("2.0", "1.99.99"), 1);
        QCOMPARE(compareVersions("1.17.0-beta.1", "1.17.0"), -1);         // a beta is older than its release
        QCOMPARE(compareVersions("1.17.0-beta.1", "1.16.9"), 1);
    }
    void onlyAFinalReleaseOfThisRepositoryIsUsed()
    {
        Release r; QString why;
        QVERIFY(parseRelease(release("v1.17.0"), &r, &why));
        QCOMPARE(r.version, QStringLiteral("1.17.0"));
        QCOMPARE(r.assetName, QStringLiteral("Hop-tunes-1.17.0-x86_64.AppImage"));      // not the .zsync
        QCOMPARE(r.assetSize, qint64(123456));
        QVERIFY(r.sumsUrl.isValid() && r.sumsUrl.path().endsWith("SHA256SUMS"));
        QVERIFY(!parseRelease(release("v1.17.0", true), &r, &why));                       // a draft
        QVERIFY(!parseRelease(release("v1.18.0", false, true), &r, &why));                // a beta (the Party Watch beta is never offered)
        QVERIFY(!parseRelease(release("latest"), &r, &why));
        QVERIFY(!parseRelease("not json", &r, &why));
        QVERIFY(parseRelease(release("v1.17.0", false, false, false), &r, &why));         // files from anywhere else are not taken: no file, no install
        QVERIFY(r.assetName.isEmpty() && r.sumsUrl.isEmpty());
        QVERIFY(isReleaseDownload(QUrl("https://github.com/theStyleWithin/Hop-tunes/releases/download/v1/x")));
        QVERIFY(!isReleaseDownload(QUrl("http://github.com/theStyleWithin/Hop-tunes/releases/download/v1/x")));
        QVERIFY(!isReleaseDownload(QUrl("https://github.com/someoneElse/Hop-tunes/releases/download/v1/x")));
        QVERIFY(!isReleaseDownload(QUrl("https://github.com.evil.example/theStyleWithin/Hop-tunes/releases/download/v1/x")));
    }
    void checksumsAreFoundByFileName()
    {
        const QString h1(64, 'a'), h2(64, 'B');
        const QString sums = h1 + "  Hop-tunes-1.17.0-x86_64.AppImage\n" + h2 + " *Hop-tunes-1.17.0-x86_64.AppImage.zsync\nnonsense line\n";
        QCOMPARE(sha256For(sums, "Hop-tunes-1.17.0-x86_64.AppImage"), h1);
        QCOMPARE(sha256For(sums, "Hop-tunes-1.17.0-x86_64.AppImage.zsync"), h2.toLower());
        QVERIFY(sha256For(sums, "other").isEmpty());
        QVERIFY(sha256For("short  name", "name").isEmpty());
    }
    void installKeepsTheOldOneAndRollbackSwapsThem()
    {
        QTemporaryDir dir;
        const QString target = dir.filePath("apps/Hop-tunes.AppImage"), fresh = dir.filePath("dl/new.AppImage"), keep = dir.filePath("data/updates");
        QDir().mkpath(dir.filePath("apps")); QDir().mkpath(dir.filePath("dl"));
        write(target, "OLD-1.16.1"); write(fresh, "NEW-1.17.0");
        QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

        QVERIFY(previousVersion(keep).isEmpty());
        const QString err = install(fresh, target, keep, "1.16.1");
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(read(target), QByteArray("NEW-1.17.0"));
        QVERIFY(QFileInfo(target).isExecutable());
        QCOMPARE(read(keep + "/previous.AppImage"), QByteArray("OLD-1.16.1"));
        QCOMPARE(previousVersion(keep), QStringLiteral("1.16.1"));
        QVERIFY(!QFileInfo::exists(target + ".hoptunes-new"));                              // nothing left lying around
        QVERIFY(QDir(dir.filePath("apps")).entryList(QDir::Files).size() == 1);

        // going back: the old one runs again, and the new one is what can be gone forward to
        const QString back = rollback(target, keep, "1.17.0");
        QVERIFY2(back.isEmpty(), qPrintable(back));
        QCOMPARE(read(target), QByteArray("OLD-1.16.1"));
        QVERIFY(QFileInfo(target).isExecutable());
        QCOMPARE(read(keep + "/previous.AppImage"), QByteArray("NEW-1.17.0"));
        QCOMPARE(previousVersion(keep), QStringLiteral("1.17.0"));
    }
    void anythingThatGoesWrongLeavesTheRunningFileAlone()
    {
        QTemporaryDir dir;
        const QString target = dir.filePath("Hop-tunes.AppImage"), keep = dir.filePath("keep");
        write(target, "OLD");
        QVERIFY(!install(dir.filePath("missing"), target, keep, "1").isEmpty());
        QCOMPARE(read(target), QByteArray("OLD"));
        QVERIFY(!install(target, dir.filePath("no-such-target"), keep, "1").isEmpty());
        QVERIFY(!rollback(target, keep, "1").isEmpty());                                    // nothing kept yet: said plainly, nothing touched
        QCOMPARE(read(target), QByteArray("OLD"));
    }
};

QTEST_GUILESS_MAIN(TestAppUpdate)
#include "test_appupdate.moc"
