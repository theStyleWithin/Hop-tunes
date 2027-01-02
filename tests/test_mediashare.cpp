// SPDX-License-Identifier: LicenseRef-REE-2.0
// Putting media files into another profile's folder with hard links and renames (src/core/MediaShare): no screen, no profile needed.
#include "core/MediaShare.h"

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include <filesystem>

using namespace hop;

class TestMediaShare : public QObject {
    Q_OBJECT
    static QString write(const QString &path, const QByteArray &bytes)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        [&] { QVERIFY(f.open(QIODevice::WriteOnly)); }();
        f.write(bytes);
        return path;
    }
    static bool sameInode(const QString &a, const QString &b)
    {
        std::error_code ec;
        return std::filesystem::equivalent(std::filesystem::path(a.toStdU16String()), std::filesystem::path(b.toStdU16String()), ec) && !ec;
    }
private slots:
    void copyIsAHardLinkAndTheOriginalStays()
    {
        QTemporaryDir d;
        const QString src = write(d.filePath("a/song.mp3"), "audio bytes");
        const auto r = MediaShare::place({src}, {d.filePath("b/received/music")}, true, false);
        QCOMPARE(r.done, 1);
        QVERIFY(QFileInfo::exists(src));
        const QString dst = d.filePath("b/received/music/song.mp3");
        QVERIFY(QFileInfo::exists(dst));
        QVERIFY(sameInode(src, dst));                              // one file on disk with two names
        QCOMPARE(r.placed.size(), 1);
        QVERIFY(QFile::remove(src));                               // deleting the original does not take the copy away
        QVERIFY(QFileInfo::exists(dst));
    }
    void moveRenamesTheFile()
    {
        QTemporaryDir d;
        const QString src = write(d.filePath("a/film.mkv"), "video bytes");
        const auto r = MediaShare::place({src}, {d.filePath("b/received/video/movies")}, false, false);
        QCOMPARE(r.done, 1);
        QVERIFY(!QFileInfo::exists(src));
        QCOMPARE(QFileInfo(d.filePath("b/received/video/movies/film.mkv")).size(), qint64(11));
    }
    void aTakenNameGetsANumberAndNothingIsOverwritten()
    {
        QTemporaryDir d;
        const QString one = write(d.filePath("a/x/track.mp3"), "one");
        const QString two = write(d.filePath("a/y/track.mp3"), "two!");
        const QString dir = d.filePath("b/received/music");
        QCOMPARE(MediaShare::place({one}, {dir}, true, false).done, 1);
        QCOMPARE(MediaShare::place({two}, {dir}, true, false).done, 1);
        QCOMPARE(QFileInfo(dir + "/track.mp3").size(), qint64(3));
        QCOMPARE(QFileInfo(dir + "/track (2).mp3").size(), qint64(4));
    }
    void sendingTheSameFileAgainIsNotADuplicate()
    {
        QTemporaryDir d;
        const QString src = write(d.filePath("a/song.mp3"), "audio");
        const QString dir = d.filePath("b/received/music");
        QCOMPARE(MediaShare::place({src}, {dir}, true, false).done, 1);
        const auto again = MediaShare::place({src}, {dir}, true, false);
        QCOMPARE(again.done, 0);
        QCOMPARE(again.already, 1);
        QVERIFY(!QFileInfo::exists(dir + "/song (2).mp3"));
    }
    void aMissingFileIsAPlainFailure()
    {
        QTemporaryDir d;
        const auto r = MediaShare::place({d.filePath("nope.mp3")}, {d.filePath("b")}, true, false);
        QCOMPARE(r.failed, 1);
        QVERIFY(r.message.contains("not there"));
        QCOMPARE(r.done, 0);
    }
    void eachFileGoesToItsOwnFolderSoAShowStaysTogether()
    {
        QTemporaryDir d;
        const QString a = write(d.filePath("lib/show1/e1.mp3"), "1");
        const QString b = write(d.filePath("lib/show2/e1.mp3"), "2");
        const auto r = MediaShare::place({a, b}, {d.filePath("t/show1"), d.filePath("t/show2")}, true, false);
        QCOMPARE(r.done, 2);
        QVERIFY(QFileInfo::exists(d.filePath("t/show1/e1.mp3")));
        QVERIFY(QFileInfo::exists(d.filePath("t/show2/e1.mp3")));
    }
    void subtitlesTravelWithAVideo()
    {
        QTemporaryDir d;
        const QString v = write(d.filePath("v/film.mkv"), "v");
        write(d.filePath("v/film.srt"), "s");
        write(d.filePath("v/film.en.srt"), "s");
        write(d.filePath("v/other.srt"), "s");
        write(d.filePath("v/film.txt"), "s");
        QStringList side = MediaShare::sidecarsOfVideo(v);
        side.sort();
        QCOMPARE(side, (QStringList{d.filePath("v/film.en.srt"), d.filePath("v/film.srt")}));
    }
};

QTEST_GUILESS_MAIN(TestMediaShare)
#include "test_mediashare.moc"
