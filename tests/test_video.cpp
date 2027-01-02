// SPDX-License-Identifier: LicenseRef-REE-2.0
// Video (spec §5b): probing, scanning, thumbnails, the headless (vo=null/ao=null) mpv
// core, and resume-position persistence. No GPU/display needed — MpvVideoItem's render
// glue is exercised only by building, not by any test here (see its header comment).
#include "library/ProfileDb.h"
#include "library/VideoIndex.h"
#include "library/VideoProbe.h"
#include "library/VideoScanner.h"
#include "library/VideoThumbnail.h"
#include "playback/GstVideoPlayer.h"
#include "playback/MpvCore.h"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextStream>
#include <QtTest>

#include <clocale>

#include <gst/gst.h>

using namespace hop;

namespace {

// A ~2s VP8+Opus/Matroska clip, built with elements already required for audio playback
// (gst-plugins-good/base) — no extra runtime dependency for this test fixture.
bool writeTestClip(const QString &path, int width = 320, int height = 240, int ms = 2000)
{
    GError *err = nullptr;
    const QByteArray desc =
        QStringLiteral("videotestsrc num-buffers=%1 ! video/x-raw,width=%2,height=%3,framerate=25/1 "
                        "! vp8enc ! matroskamux name=mux ! filesink location=\"%4\" "
                        "audiotestsrc num-buffers=%1 ! audioconvert ! opusenc ! mux.")
            .arg(ms * 25 / 1000).arg(width).arg(height).arg(path).toUtf8();
    GstElement *bin = gst_parse_launch(desc.constData(), &err);
    if (err) { g_error_free(err); err = nullptr; }
    if (!bin) return false;
    gst_element_set_state(bin, GST_STATE_PLAYING);
    GstBus *bus = gst_element_get_bus(bin);
    bool ok = false;
    while (true) {
        GstMessage *msg = gst_bus_timed_pop_filtered(bus, 10 * GST_SECOND,
            GstMessageType(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
        if (!msg) break;
        ok = GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS;
        gst_message_unref(msg);
        break;
    }
    gst_object_unref(bus);
    gst_element_set_state(bin, GST_STATE_NULL);
    gst_object_unref(bin);
    return ok && QFile::exists(path);
}


// A short real clip in an old-style format, made with ffmpeg when it is installed here (empty path = not possible).
QString makeFfmpegClip(const QString &dir, const QString &name, const QStringList &codecArgs)
{
    const QString ff = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ff.isEmpty()) return {};
    QProcess p;
    p.start(ff, QStringList{"-loglevel", "error", "-y", "-f", "lavfi", "-i", "testsrc=size=352x288:rate=25", "-f", "lavfi", "-i", "sine=frequency=440", "-t", "2"}
                    + codecArgs + QStringList{dir + QLatin1Char('/') + name});
    return (p.waitForFinished(30000) && p.exitCode() == 0) ? dir + QLatin1Char('/') + name : QString();
}

} // namespace

// The GStreamer video fallback needs gst-plugins-good's qml6glsink, which some builds (Windows) do not have.
static bool hasGstQtSink()
{
    GstElementFactory *f = gst_element_factory_find("qml6glsink");
    if (f) gst_object_unref(f);
    return f != nullptr;
}

class TestVideo : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        gst_init(nullptr, nullptr);
        if (!gst_element_factory_find("vp8enc") || !gst_element_factory_find("matroskamux")
            || !gst_element_factory_find("opusenc"))
            QSKIP("GStreamer vp8enc/matroskamux/opusenc not installed; cannot build the test clip");
    }

    void probeReadsCodecResolutionAndDuration()
    {
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("clip.mkv"));
        QVERIFY(writeTestClip(clip, 320, 240, 2000));

        const VideoProbe::Info info = VideoProbe::probe(clip);
        QVERIFY(info.valid);
        QCOMPARE(info.width, 320);
        QCOMPARE(info.height, 240);
        QCOMPARE(info.codec, QStringLiteral("vp8"));
        QVERIFY(info.durationMs > 1500 && info.durationMs < 2600);
        QVERIFY(!info.hdr);   // plain videotestsrc output, no BT.2020 colorimetry
    }

    void probeRejectsNonVideo()
    {
        QTemporaryDir dir;
        const QString notVideo = dir.filePath(QStringLiteral("not-a-video.mkv"));
        QFile f(notVideo);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not actually a video file");
        f.close();
        QVERIFY(!VideoProbe::probe(notVideo).valid);
    }

    void thumbnailGrabsAndCaches()
    {
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("clip.mkv"));
        QVERIFY(writeTestClip(clip, 320, 240, 2000));
        const QString cacheDir = dir.filePath(QStringLiteral("thumbs"));
        const qint64 mtime = QFileInfo(clip).lastModified().toSecsSinceEpoch();

        const QString first = VideoThumbnail::grab(clip, mtime, 2000, cacheDir);
        QVERIFY(!first.isEmpty());
        QVERIFY(QFileInfo::exists(first));
        QVERIFY(QImage(first).width() > 0);

        // Same path+mtime: cached, no second decode.
        QCOMPARE(VideoThumbnail::grab(clip, mtime, 2000, cacheDir), first);
    }

    void scannerFindsUpdatesAndRemoves()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        QVERIFY(writeTestClip(root + QStringLiteral("/a.mkv"), 320, 240, 1000));

        VideoIndex idx;
        QVERIFY(idx.open(QStringLiteral(":memory:")));

        auto r = VideoScanner::scanFolders(&idx, {root});
        QCOMPARE(r.added, 1);
        QCOMPARE(idx.count(), 1);
        const Video v = idx.videosUnder({root}).constFirst();
        QCOMPARE(v.codec, QStringLiteral("vp8"));
        QCOMPARE(v.width, 320);
        QVERIFY(v.durationMs > 0);

        r = VideoScanner::scanFolders(&idx, {root});   // nothing changed
        QCOMPARE(r.added, 0);
        QCOMPARE(r.updated, 0);
        QCOMPARE(r.removed, 0);

        QFile::remove(root + QStringLiteral("/a.mkv"));
        r = VideoScanner::scanFolders(&idx, {root});
        QCOMPARE(r.removed, 1);
        QCOMPARE(idx.count(), 0);
    }

    // Older and less common film formats are found too (.mpg was missed): the scanner goes by the file's ending, playback and probing by what is inside.
    void moreFilmFormatsAreFound()
    {
        for (const char *e : {"mpg", "MPG", "mpeg", "mpe", "m2v", "vob", "mts", "m2t", "3gp", "flv", "ogv", "divx", "rmvb", "mkv", "mp4"})
            QVERIFY2(VideoProbe::isVideoFile(QFileInfo(QStringLiteral("/nonexistent/clip.%1").arg(QLatin1String(e)))) == false, "a file that does not exist is never a video");
        QTemporaryDir dir;
        const QString root = dir.path();
        QVERIFY(writeTestClip(root + QStringLiteral("/base.mkv"), 320, 240, 1000));
        const QStringList names = {"Old Holiday.MPG", "Movie.mpeg", "disc.vob", "phone.3gp", "web.flv", "cam.mts", "show.ogv", "rip.divx"};
        for (const QString &n : names) QVERIFY(QFile::copy(root + QStringLiteral("/base.mkv"), root + QLatin1Char('/') + n));
        QVERIFY(QFile::copy(root + QStringLiteral("/base.mkv"), root + QStringLiteral("/notes.txt")));            // not a film
        QVERIFY(QFile::copy(root + QStringLiteral("/base.mkv"), root + QStringLiteral("/song.mp3")));             // a song stays a song
        VideoIndex idx;
        QVERIFY(idx.open(QStringLiteral(":memory:")));
        const auto r = VideoScanner::scanFolders(&idx, {root});
        QCOMPARE(r.added, 1 + int(names.size()));
        QStringList got;
        for (const Video &v : idx.videosUnder({root})) got << QFileInfo(v.path).fileName();
        for (const QString &n : names) QVERIFY2(got.contains(n), qPrintable(n));
        QVERIFY(!got.contains(QStringLiteral("notes.txt")) && !got.contains(QStringLiteral("song.mp3")));
        for (const Video &v : idx.videosUnder({root}))                                                           // what is inside is probed whatever the ending
            if (QFileInfo(v.path).fileName() == QLatin1String("Old Holiday.MPG")) { QCOMPARE(v.container, QStringLiteral("mpg")); QVERIFY(v.durationMs > 0); }
    }

    // Real old-style files, made with ffmpeg when it is installed here: an MPEG-1 .mpg, an MPEG-2 DVD .vob, an MPEG-2 .mpeg and a .3gp-like file are all listed by
    // the scanner (their details are read when this system's GStreamer has the MPEG parts), and mpv, which does the playing, loads and plays every one of them.
    void realOldFormatsAreListedAndPlay()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        const QStringList clips = {makeFfmpegClip(root, QStringLiteral("old.mpg"), {"-c:v", "mpeg1video", "-c:a", "mp2"}),
                                   makeFfmpegClip(root, QStringLiteral("dvd.vob"), {"-c:v", "mpeg2video", "-c:a", "mp2", "-f", "vob"}),
                                   makeFfmpegClip(root, QStringLiteral("cam.mpeg"), {"-c:v", "mpeg2video", "-c:a", "mp2", "-f", "mpeg"}),
                                   makeFfmpegClip(root, QStringLiteral("phone.3gp"), {"-c:v", "h263", "-s", "352x288", "-c:a", "aac"}),
                                   makeFfmpegClip(root, QStringLiteral("web.flv"), {"-c:v", "flv", "-c:a", "mp3", "-ar", "44100"})};
        QStringList made;
        for (const QString &c : clips) if (!c.isEmpty()) made << c;
        if (made.isEmpty()) QSKIP("ffmpeg is not installed here (or cannot make these)");
        VideoIndex idx;
        QVERIFY(idx.open(QStringLiteral(":memory:")));
        QCOMPARE(VideoScanner::scanFolders(&idx, {root}).added, int(made.size()));
        for (const Video &v : idx.videosUnder({root})) qInfo("%s: codec '%s' %dx%d %lld ms", qPrintable(QFileInfo(v.path).fileName()), qPrintable(v.codec), v.width, v.height, qlonglong(v.durationMs));
#ifdef HOPTUNES_HAVE_MPV
        for (const QString &clip : made) {
            MpvCore core;
            core.setOption(QStringLiteral("vo"), QStringLiteral("null"));
            core.setOption(QStringLiteral("ao"), QStringLiteral("null"));
            QVERIFY2(core.init(), qPrintable(core.error()));
            QSignalSpy loaded(&core, &MpvCore::fileLoaded);
            QVERIFY(core.open(clip));
            QVERIFY2(loaded.wait(10000), qPrintable(clip));
            QTRY_VERIFY_WITH_TIMEOUT(core.duration() > 1500, 5000);
            core.play();
            QTRY_VERIFY_WITH_TIMEOUT(!core.paused(), 2000);
        }
#endif
    }

    // A film whose frame grab failed (or whose cached picture vanished) gets its thumbnail
    // on the next scan, even though the file itself never changed.
    void missingThumbnailsAreRetried()
    {
        QTemporaryDir dir, cache;
        const QString root = dir.path();
        QVERIFY(writeTestClip(root + QStringLiteral("/a.mkv"), 320, 240, 2000));
        VideoIndex idx;
        QVERIFY(idx.open(QStringLiteral(":memory:")));

        VideoScanner::scanFolders(&idx, {root});   // no cache dir: probed, no thumbnail
        QVERIFY(idx.videosUnder({root}).constFirst().thumb.isEmpty());

        VideoScanner::scanFolders(&idx, {root}, nullptr, {}, cache.path());
        const QString thumb = idx.videosUnder({root}).constFirst().thumb;
        QVERIFY(!thumb.isEmpty());
        QVERIFY(QFileInfo::exists(thumb));

        QFile::remove(thumb);   // cache cleared
        VideoScanner::scanFolders(&idx, {root}, nullptr, {}, cache.path());
        QVERIFY(QFileInfo::exists(idx.videosUnder({root}).constFirst().thumb));
    }

    // A scan cut short (the app closed mid-scan) must show what it had and resume at the
    // files it had not finished, never start over or lose rows.
    void interruptedScanResumes()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        for (const char *n : {"a", "b", "c"})
            QVERIFY(writeTestClip(root + QStringLiteral("/%1.mkv").arg(QLatin1String(n)), 160, 120, 500));

        VideoIndex idx;
        QVERIFY(idx.open(QStringLiteral(":memory:")));

        QAtomicInt cancel{0};
        int stage = 0;
        // Cancel as soon as the first rows are listed, before any file is probed.
        auto r = VideoScanner::scanFolders(&idx, {root}, &cancel, {}, {}, [&] {
            if (++stage == 1) cancel.storeRelease(1);
        });
        QCOMPARE(idx.count(), 3);   // all listed straight away
        const auto early = idx.videosUnder({root});
        for (const Video &v : early) QCOMPARE(v.durationMs, qint64(0));

        r = VideoScanner::scanFolders(&idx, {root});   // the "next launch"
        QCOMPARE(r.added, 3);
        QCOMPARE(idx.count(), 3);
        for (const Video &v : idx.videosUnder({root})) QVERIFY(v.durationMs > 0);

        r = VideoScanner::scanFolders(&idx, {root});
        QCOMPARE(r.added + r.updated, 0);   // finished: nothing left to resume
    }

    // Regression test for a real-hardware bug (Steam Deck running CachyOS Handheld
    // Edition, v1.1.0): libmpv's own sanity check in mpv_create() rejects a process whose
    // LC_NUMERIC isn't "C" (it parses its own option values assuming '.' as the decimal
    // separator), and Qt/GLib/GStreamer
    // startup code commonly sets the process locale from the environment before any
    // MpvCore exists — reproduced locally with LANG=de_DE.UTF-8: mpv printed "Non-C locale
    // detected. This is not supported." and mpv_create() returned null. CI's own runners
    // default to the C locale already, which is exactly why this never showed up there.
    void mpvCoreInitializesUnderNonCLocale()
    {
#ifndef HOPTUNES_HAVE_MPV
        QSKIP("built without libmpv (see CMakeLists.txt / the Flatpak manifest's comment)");
#endif
        // RAII: QVERIFY/QVERIFY2 return out of this function early on failure, so a plain
        // restore call at the bottom would never run on the very failure this test exists
        // to catch — leaving the process locale poisoned for every test that runs after it.
        struct LocaleGuard {
            QByteArray saved = QByteArray(setlocale(LC_ALL, nullptr));
            ~LocaleGuard() { setlocale(LC_ALL, saved.constData()); }
        } guard;

        bool nonCLocaleAvailable = false;
        for (const char *name : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8"}) {
            if (setlocale(LC_ALL, name)) { nonCLocaleAvailable = true; break; }
        }
        if (!nonCLocaleAvailable)
            QSKIP("no non-C locale installed on this system to reproduce the bug with");
        QVERIFY(QByteArray(setlocale(LC_NUMERIC, nullptr)) != "C");

        MpvCore core;
        core.setOption(QStringLiteral("vo"), QStringLiteral("null"));
        core.setOption(QStringLiteral("ao"), QStringLiteral("null"));
        QVERIFY2(core.init(), qPrintable(core.error()));
    }

    // The movie volume can go past 100 % (a boost for quiet films) but no further, and not below 0.
    void mpvCoreVolumeAllowsABoost()
    {
        MpvCore core;
        core.setVolume(130);
        QCOMPARE(core.volume(), 130);
        core.setVolume(900);
        QCOMPARE(core.volume(), 150);
        core.setVolume(-5);
        QCOMPARE(core.volume(), 0);
    }

    void mpvCoreLoadsPlaysSeeksAndReportsDuration()
    {
#ifndef HOPTUNES_HAVE_MPV
        QSKIP("built without libmpv (see CMakeLists.txt / the Flatpak manifest's comment)");
#endif
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("clip.mkv"));
        QVERIFY(writeTestClip(clip, 320, 240, 2000));

        MpvCore core;
        core.setOption(QStringLiteral("vo"), QStringLiteral("null"));
        core.setOption(QStringLiteral("ao"), QStringLiteral("null"));
        QVERIFY2(core.init(), qPrintable(core.error()));

        QSignalSpy loaded(&core, &MpvCore::fileLoaded);
        QSignalSpy durationChanged(&core, &MpvCore::durationChanged);
        QVERIFY(core.open(clip));
        QVERIFY(loaded.wait(10000));
        QVERIFY(durationChanged.wait(5000) || core.duration() > 0);
        QVERIFY(core.duration() > 1500 && core.duration() < 2600);

        core.pause();
        QTest::qWait(50);
        // processEvents is driven by mpv's wakeup callback (queued), give it a beat.
        QTRY_VERIFY_WITH_TIMEOUT(core.paused(), 2000);

        core.seek(1000);
        QTRY_VERIFY_WITH_TIMEOUT(core.position() > 500, 3000);

        core.play();
        QTRY_VERIFY_WITH_TIMEOUT(!core.paused(), 2000);
    }

    void mpvCoreAutoloadsSidecarSubtitle()
    {
#ifndef HOPTUNES_HAVE_MPV
        QSKIP("built without libmpv (see CMakeLists.txt / the Flatpak manifest's comment)");
#endif
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("movie.mkv"));
        QVERIFY(writeTestClip(clip, 320, 240, 1000));
        QFile srt(dir.filePath(QStringLiteral("movie.srt")));
        QVERIFY(srt.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream(&srt) << "1\n00:00:00,000 --> 00:00:00,900\nhello\n";
        srt.close();

        MpvCore core;
        core.setOption(QStringLiteral("vo"), QStringLiteral("null"));
        core.setOption(QStringLiteral("ao"), QStringLiteral("null"));
        QVERIFY(core.init());
        QSignalSpy loaded(&core, &MpvCore::fileLoaded);
        QVERIFY(core.open(clip));
        QVERIFY(loaded.wait(10000));
        QTRY_VERIFY_WITH_TIMEOUT(!core.subtitleTracks().isEmpty(), 3000);
    }

    // The GStreamer fallback engine (spec §5b, used when HOPTUNES_HAVE_MPV is off —
    // currently Flatpak). HOPTUNES_VIDEO_SINK=fakesink bypasses the real qml6glsink/
    // glsinkbin chain entirely (same idea as HOPTUNES_AUDIO_SINK for Player.cpp), so this
    // doesn't depend on those plugins being installed, and attachSurface(nullptr) is valid
    // — nothing here needs a real QQuickItem, unlike the on-screen render path.
    void gstVideoPlayerLoadsPlaysSeeksAndReportsDuration()
    {
        if (!hasGstQtSink()) QSKIP("GStreamer's Qt video sink (qml6glsink) is not part of this build; libmpv is the video engine here");
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("clip.mkv"));
        QVERIFY(writeTestClip(clip, 320, 240, 2000));

        qputenv("HOPTUNES_VIDEO_SINK", "fakesink sync=true");
        GstVideoPlayer player;
        player.attachSurface(nullptr);
        QVERIFY2(player.error().isEmpty(), qPrintable(player.error()));

        QSignalSpy loaded(&player, &GstVideoPlayer::fileLoaded);
        QSignalSpy durationChanged(&player, &GstVideoPlayer::durationChanged);
        QVERIFY(player.openSource(clip));
        QVERIFY(loaded.wait(10000));
        QVERIFY(durationChanged.wait(5000) || player.duration() > 0);
        QVERIFY(player.duration() > 1500 && player.duration() < 2600);
        QVERIFY(!player.paused());

        player.pause();
        QTRY_VERIFY_WITH_TIMEOUT(player.paused(), 2000);

        player.seek(1000);
        QTRY_VERIFY_WITH_TIMEOUT(player.position() > 500, 3000);

        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(!player.paused(), 2000);
        qunsetenv("HOPTUNES_VIDEO_SINK");
    }

    void gstVideoPlayerFindsSidecarSubtitle()
    {
        if (!hasGstQtSink()) QSKIP("GStreamer's Qt video sink (qml6glsink) is not part of this build; libmpv is the video engine here");
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("movie.mkv"));
        QVERIFY(writeTestClip(clip, 320, 240, 1000));
        QFile srt(dir.filePath(QStringLiteral("movie.srt")));
        QVERIFY(srt.open(QIODevice::WriteOnly | QIODevice::Text));
        // GStreamer's SRT typefind needs more than a one-liner to commit to a match
        // (confirmed by testing — real subtitle files are never this short anyway).
        QTextStream(&srt) << "1\n00:00:00,000 --> 00:00:00,900\nHello, this is a test subtitle line.\n\n"
                              "2\n00:00:00,900 --> 00:00:01,900\nA second line to pad the file out a little more.\n\n";
        srt.close();

        qputenv("HOPTUNES_VIDEO_SINK", "fakesink sync=true");
        GstVideoPlayer player;
        player.attachSurface(nullptr);
        QSignalSpy loaded(&player, &GstVideoPlayer::fileLoaded);
        QVERIFY(player.openSource(clip));
        QVERIFY(loaded.wait(10000));
        QTRY_VERIFY_WITH_TIMEOUT(!player.subtitleTracks().isEmpty(), 3000);
        qunsetenv("HOPTUNES_VIDEO_SINK");
    }

    void resumePositionRoundTripsAndForgetsWhenFinished()
    {
        ProfileDb db;
        QVERIFY(db.open(QStringLiteral(":memory:")));

        QCOMPARE(db.videoProgress(QStringLiteral("/a.mkv")).positionMs, qint64(0));
        QVERIFY(db.setVideoProgress(QStringLiteral("/a.mkv"), 42000, 100000));
        QCOMPARE(db.videoProgress(QStringLiteral("/a.mkv")).positionMs, qint64(42000));

        // Close enough to the end: forgotten, so it starts over next time.
        QVERIFY(db.setVideoProgress(QStringLiteral("/a.mkv"), 99000, 100000));
        QCOMPARE(db.videoProgress(QStringLiteral("/a.mkv")).positionMs, qint64(0));
    }
};

QTEST_GUILESS_MAIN(TestVideo)
#include "test_video.moc"
