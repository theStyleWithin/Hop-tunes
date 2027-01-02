// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "App.h"
#include <QCollator>
#include "voice/MediaMatch.h"
#include "emu/CoreCatalog.h"
#include "emu/CoreInstall.h"
#include "emu/EmuPaths.h"
#include "voice/VoskEngine.h"
#ifdef HOPTUNES_NET_APPS
#include "core/NotesyPersona.h"
#include "core/MediaShare.h"
#endif
#include <QQmlEngine>
#ifdef HOPTUNES_NET_APPS
#include "apps/KickImages.h"
#endif
#include "core/DiagLog.h"
#include <QClipboard>
#include <QGuiApplication>
#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#include <QCoreApplication>
#include <QtCore/private/qandroidextras_p.h>
#endif

#include "core/Paths.h"
#include "core/SteamShortcuts.h"
#include "library/ProfileArchive.h"
#include "library/Smart.h"
#include "library/TagReader.h"
#include "library/VideoProbe.h"
#include "playback/GstVideoPlayer.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QColor>
#include <cmath>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QBuffer>
#include <QGuiApplication>
#include <QStyleHints>
#include <QDateTime>
#include <QDir>
#include <QJSValue>
#include <QDirIterator>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QPainterPath>
#include <QPainter>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

#include <QMap>
#include <algorithm>

namespace hop {

// a SteamGridDB key is letters, digits, "-" and "_" (the same rule as GridDbClient::validKey, which a build without the networked apps does not have)
static bool isMovingStyle(const QString &v)
{
    return v == QLatin1String("rainbow") || v == QLatin1String("fire") || v == QLatin1String("bluefire");
}

static bool plausibleGridDbKey(const QString &k)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{8,128}$"));
    return re.match(k).hasMatch();
}

// Ref format shared with Pins (spec §4.4): "<artist>\x1f<title>", built from the album's
// raw tag-derived fields — never from a profile's display override — so a renamed album
// keeps the same ref its pins/overrides/track order were saved under.
static const QChar kRefSep(0x1f);

App::App(QObject *parent) : QObject(parent), m_store(Paths::profilesDir())
{
#ifdef HOPTUNES_NET_APPS
    connect(&m_notesy, &Notesy::quickDone, this, [this](int id, const QString &text, const QString &error) {
        if (id != m_notesyReplyId) return;
        const QString path = m_notesyReplyPath;
        m_notesyReplyId = 0; m_notesyReplyPath.clear();
        if (error.isEmpty() && !text.isEmpty() && profileReady() && !m_guest && m_games.entryForPath(path)) appendGameReply(path, text, NotesyPersona::name(), true);
    });
#endif
    m_updates.setCurrentVersion(QCoreApplication::applicationVersion());
    m_updates.setDataDir(Paths::dataDir());
    connect(&m_updates, &UpdateClient::openPageRequested, this, [this](const QUrl &url) { if (m_urlOpener) m_urlOpener(url); else QDesktopServices::openUrl(url); });
    connect(&m_mic, &MicCapture::levelChanged, this, &App::voiceLevelChanged);
    connect(&m_mic, &MicCapture::failed, this, [this](const QString &why) {          // it worked and then stopped: say so instead of sitting silent
        m_voiceStatus = QStringLiteral("the microphone stopped: ") + why;
        m_voiceNoSound = false;
        DiagLog::note(QStringLiteral("voice: microphone failed: ") + why);
        emit voiceStatusChanged();
    });
    connect(&m_mic, &MicCapture::silent, this, [this] { m_voiceNoSound = true; DiagLog::note(QStringLiteral("voice: microphone open but no sound arrives")); emit voiceStatusChanged(); });
    connect(&m_mic, &MicCapture::audio, this, [this] { if (m_voiceNoSound) { m_voiceNoSound = false; emit voiceStatusChanged(); } });
    m_scanner.setArtCacheDir(Paths::artCacheDir());
    // the music, as the visualizer and the games hear it
#ifdef Q_OS_ANDROID
    // Android is a different animal: if the last run ended while the sound tap was listening, leave the feature off.
    m_analysisSafeMode = m_analysisGuard.tripped();
    if (m_analysisSafeMode) DiagLog::note(QStringLiteral("visualizer and games switched off: the last run ended while the sound analysis was on"));
#endif
    updateAnalysisAvailable();
    m_driveTimer.setInterval(4000);
    connect(&m_driveTimer, &QTimer::timeout, this, &App::checkDrives);
    m_driveTimer.start();
    connect(&m_player, &Player::spectrum, &m_audio, &AudioAnalyzer::onSpectrum);
    connect(&m_player, &Player::playingChanged, this, [this] { updatePlaybackService(); });
    m_padNav.setGamepad(&m_gamepad);
    m_keyboard.setGamepad(&m_gamepad);
    connect(&m_padNav, &PadNav::enabledChanged, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    connect(&m_keyboard, &KeyboardPolicy::modeChanged, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    connect(&m_appsLayout, &AppsLayout::edited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    m_gamesLayout.setLimits(600, 60, 300);
    connect(&m_gamesLayout, &AppsLayout::edited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    for (AppsLayout &l : m_recompLayouts) {
        l.setLimits(600, 60, 300);
        connect(&l, &AppsLayout::edited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    }
    connect(&m_appsLayout, &AppsLayout::pictureDropped, this, [this](const QString &file) { if (!m_profileId.isEmpty()) QFile::remove(appsFolderDir() + QLatin1Char('/') + file); });
#ifdef Q_OS_ANDROID
    // a breadcrumb for every song that starts, with how much memory the app holds: after a crash "copy last run" shows how many songs it had
    // played and whether memory had been growing from song to song
    connect(&m_player, &Player::currentChanged, this, [this] {
        static int songs = 0;
        QFile st(QStringLiteral("/proc/self/status"));
        QString rss;
        if (st.open(QIODevice::ReadOnly)) for (const QByteArray &l : st.readAll().split('\n')) if (l.startsWith("VmRSS:")) rss = QString::fromLatin1(l.mid(6).simplified());
        DiagLog::note(QStringLiteral("song #%1: %2 (memory %3, sound tap %4)").arg(++songs).arg(m_player.title(), rss, m_audio.active() ? QStringLiteral("on") : QStringLiteral("off")));
    });
#endif
    connect(&m_audio, &AudioAnalyzer::activeChanged, this, [this] {
#ifdef Q_OS_ANDROID
        if (m_audio.active()) m_analysisGuard.arm(); else m_analysisGuard.disarm();
        DiagLog::note(QStringLiteral("sound analysis %1").arg(m_audio.active() ? QStringLiteral("on") : QStringLiteral("off")));
#endif
        m_player.setAnalysisEnabled(m_audio.active());
        updateAnalysisAvailable();   // the player may have switched it off for good if a song failed with it
    });
#ifdef Q_OS_ANDROID
    // in the background (or when the app is closed) nobody is looking: the marker only guards what happens on screen
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_analysisGuard.disarm(); });
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive) { if (m_audio.active()) m_analysisGuard.arm(); }
        else m_analysisGuard.disarm();
    });
#endif
#ifdef HOPTUNES_NET_APPS
    connect(&m_kick, &KickClient::listsEdited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    connect(&m_da, &DeviantArtClient::listsEdited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    connect(&m_archive, &ArchiveClient::listsEdited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    connect(&m_lunduke, &LundukeClient::listsEdited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    connect(&m_recomps, &RecompClient::listsEdited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    // the live stream that outlives the Kick app: it waits for a song that is playing, and gives way to the next song or video
    m_dock.setSongControl([this] { return m_player.isPlaying(); }, [this] { m_player.pause(); });
    connect(&m_player, &Player::playingChanged, &m_dock, [this] { if (m_player.isPlaying()) m_dock.songStarted(); });
    connect(this, &App::videoPlayerChanged, &m_dock, [this] { if (m_videoPlayerOpen) m_dock.videoOpened(); });
    connect(&m_offline, &OfflineStore::edited, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
    m_offline.setDefaultBase(Paths::dataDir() + QStringLiteral("/offline"));
    connect(&m_appNet, &AppNet::opened, &m_downloads, [this](const QString &a) { if (a == QLatin1String("kick")) m_downloads.appOpened(); });
    connect(&m_appNet, &AppNet::closed, &m_downloads, [this](const QString &a) { if (a == QLatin1String("kick")) m_downloads.appClosed(); });
    connect(&m_offline, &OfflineStore::edited, &m_downloads, &OfflineDownloads::reload);   // another drive or folder: look there
#endif
    connect(&m_audio, &AudioAnalyzer::beat, &m_albumFall, &AlbumFall::onBeat);
    connect(&m_audio, &AudioAnalyzer::beat, &m_musyNote, &MusyNoteGame::onBeat);
    connect(&m_audio, &AudioAnalyzer::beat, &m_pinball, &PinballGame::onBeat);
    connect(&m_audio, &AudioAnalyzer::frame, &m_pinball, [this] { m_pinball.setMusic(m_audio.bpm(), m_audio.bass()); });
    connect(&m_player, &Player::playingChanged, &m_pinball, [this] { m_pinball.setPlaying(m_player.isPlaying()); });
    connect(&m_audio, &AudioAnalyzer::frame, &m_musyNote, [this] {
        // the pitch of the moment: where the sound sits between the low and the high bands (0 low .. 1 high), smoothed
        const QVariantList b = m_audio.bands();
        double sum = 0, weighted = 0;
        for (int i = 0; i < b.size(); ++i) { const double v = b[i].toDouble(); sum += v; weighted += v * i; }
        static double pitch = 0.5;
        if (sum > 0.5 && b.size() > 1) pitch += (weighted / sum / double(b.size() - 1) * 2.6 - 0.3 - pitch) * 0.12;   // stretched: music mostly sits low
        m_musyNote.setMusic(m_audio.bpm(), qBound(0.0, pitch, 1.0));
    });
    connect(&m_player, &Player::playingChanged, &m_musyNote, [this] { m_musyNote.setPlaying(m_player.isPlaying()); });
    connect(&m_audio, &AudioAnalyzer::frame, &m_albumFall, [this] { m_albumFall.setMusic(m_audio.bpm(), m_audio.bass()); });
    connect(&m_player, &Player::playingChanged, &m_albumFall, [this] { m_albumFall.setPlaying(m_player.isPlaying()); });
    m_albumFall.setAnalysis(m_audio.available());
    connect(&m_scanner, &Scanner::started, this, &App::scanningChanged);
    connect(&m_scanner, &Scanner::started, this, [] { DiagLog::note(QStringLiteral("music scan started")); });
    connect(&m_scanner, &Scanner::progress, this, [this](int done, int total) {
        m_scanDone = done;
        m_scanTotal = total;
        emit scanProgressChanged();
    });
    connect(&m_scanner, &Scanner::finished, this, [this](int added, int updated, int removed, int total) {
        DiagLog::note(QStringLiteral("music scan finished: +%1 ~%2 -%3, %4 songs").arg(added).arg(updated).arg(removed).arg(total));
        emit scanningChanged();
        if (added || updated || removed || m_songs.count() == 0) {
            QElapsedTimer t; t.start();
            reload();
            DiagLog::note(QStringLiteral("library reloaded in %1 ms").arg(t.elapsed()));
        }
        if (m_rescanPending) { m_rescanPending = false; rescan(); }
        refreshWatcher();   // pick up any subfolder the scan just found
    });

    // Video (spec §5b): kept as its own scanner/index (see VideoScanner's header comment),
    // but driven by the same "folders" list and the same rescan()/reload() call sites.
    m_videoScanner.setThumbCacheDir(Paths::videoThumbCacheDir());
    connect(&m_videoScanner, &VideoScanner::started, this, &App::videoScanProgressChanged);
    connect(&m_videoScanner, &VideoScanner::progress, this, [this](int done, int total) {
        m_videoScanDone = done;
        m_videoScanTotal = total;
        emit videoScanProgressChanged();
    });
    connect(&m_videoScanner, &VideoScanner::saved, this, [this] {
        // Show what has been found so far, at most every couple of seconds.
        if (m_videoReloadClock.isValid() && m_videoReloadClock.elapsed() < 2000) return;
        m_videoReloadClock.start();
        reloadVideos();
    });
    connect(&m_videoScanner, &VideoScanner::finished, this, [this](int added, int updated, int removed, int) {
        emit videoScanProgressChanged();
        if (added || updated || removed || m_videos.count() == 0) reloadVideos();
        if (m_videoScanRescanPending) { m_videoScanRescanPending = false; m_videoScanner.start(allVideoFolders()); }
        refreshWatcher();
    });
    // The other collection sections: one scanner per kind over the shared SectionIndex.
    for (int i = 0; i < 4; ++i) {
        m_sec[i] = std::make_unique<SectionState>(kAllSections[i], &m_sectionIndex);
        SectionState *st = m_sec[i].get();
        connect(&st->scanner, &SectionScanner::started, this, &App::sectionStatusChanged);
        connect(&st->scanner, &SectionScanner::progress, this, [this, st](int done, int total) {
            st->done = done;
            st->total = total;
            emit sectionStatusChanged();
        });
        connect(&st->scanner, &SectionScanner::finished, this, [this, st, i](int added, int updated, int removed, int) {
            emit sectionStatusChanged();
            if (added || updated || removed || st->model.count() == 0) reloadSection(i);
            if (st->rescanPending) { st->rescanPending = false; st->scanner.start(st->folders); }
            refreshWatcher();
        });
    }
    // The game shelf: one scanner over the GameIndex.
    connect(&m_gameScanner, &GameScanner::started, this, &App::gamesStatusChanged);
    connect(&m_gameScanner, &GameScanner::progress, this, [this](int done, int total) {
        m_gameScanDone = done;
        m_gameScanTotal = total;
        emit gamesStatusChanged();
    });
    connect(&m_gameScanner, &GameScanner::finished, this, [this](int added, int updated, int removed, int) {
        emit gamesStatusChanged();
        if (added || updated || removed || m_games.total() == 0) reloadGames();
        if (m_gameRescanPending) { m_gameRescanPending = false; m_gameScanner.start(m_gameFolders); }
        refreshWatcher();
    });
    // Live library updates (spec §6): a local inotify watch, nothing more — see
    // LibraryWatcher's header comment. Debounced, so one rescan covers a whole copy.
    connect(&m_watcher, &LibraryWatcher::changed, this, [this] { rescan(); });
#ifdef Q_OS_ANDROID
    // Walking the chosen tree and adding a watch per folder ran on the UI thread and froze the app after a
    // folder was chosen (a big music or storage folder). Phones skip live watching: scan at start and on demand.
    m_watcher.setMaxDirectories(0);
    DiagLog::note(QStringLiteral("live folder watching is off on Android"));
#endif
    for (TrackListModel *m : {&m_songs, &m_albumSongs, &m_playlistSongs, &m_genreSongs}) m->setStats(&m_stats);
    m_openTimer.setSingleShot(true);
    m_openTimer.setInterval(250);
    connect(&m_openTimer, &QTimer::timeout, this, [this] { const QStringList b = m_openBatch; m_openBatch.clear(); openFiles(b); });
    connect(&m_player, &Player::positionChanged, this, &App::onPosition);
    connect(&m_player, &Player::trackStarted, this, &App::onTrackChanged);
    // Playback preferences are per profile.
    for (auto sig : {&Player::crossfadeChanged, &Player::replayGainChanged, &Player::repeatModeChanged, &Player::shuffleChanged})
        connect(&m_player, sig, this, [this] { if (!m_loadingSettings) saveProfileSettings(); });
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (auto *hints = QGuiApplication::styleHints())
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this] {
            if (m_theme == QLatin1String("system")) { enforceLook(); emit appearanceChanged(); emit profileChanged(); }
        });
#endif
    connect(&m_player, &Player::currentChanged, this, [this] { emit statsChanged(); djTopUp(); });
}

// Moves a damaged SQLite file (and its -wal/-shm companions) to "<file>.damaged-<time>".
void App::setAside(const QString &file)
{
    const QString stamp = QString::number(QDateTime::currentSecsSinceEpoch());
    for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")})
        if (QFile::exists(file + suffix)) QFile::rename(file + suffix, file + QStringLiteral(".damaged-") + stamp + suffix);
}

App::~App()
{
    saveProfileSettings();
    m_scanner.cancel();
    m_videoScanner.cancel();
    m_gameScanner.cancel();
}

bool App::init()
{
    Paths::ensureDirs();
    if (!m_index.open(Paths::indexDbPath())) {
        // The index is only a cache of tags; if it is damaged, keep a copy aside and rebuild.
        qWarning("hop-tunes: track index unreadable (%s); rebuilding it", qPrintable(m_index.lastError()));
        m_index.close();
        setAside(Paths::indexDbPath());
        if (!m_index.open(Paths::indexDbPath())) {
            qWarning("hop-tunes: cannot create %s: %s", qPrintable(Paths::indexDbPath()), qPrintable(m_index.lastError()));
            return false;
        }
    }
    if (!m_videoIndex.open(Paths::videoIndexDbPath())) {
        qWarning("hop-tunes: video index unreadable (%s); rebuilding it", qPrintable(m_videoIndex.lastError()));
        m_videoIndex.close();
        setAside(Paths::videoIndexDbPath());
        if (!m_videoIndex.open(Paths::videoIndexDbPath()))
            qWarning("hop-tunes: cannot create %s: %s", qPrintable(Paths::videoIndexDbPath()), qPrintable(m_videoIndex.lastError()));
    }
    if (!m_sectionIndex.open(Paths::sectionIndexDbPath())) {
        qWarning("hop-tunes: sections index unreadable (%s); rebuilding it", qPrintable(m_sectionIndex.lastError()));
        m_sectionIndex.close();
        setAside(Paths::sectionIndexDbPath());
        if (!m_sectionIndex.open(Paths::sectionIndexDbPath()))
            qWarning("hop-tunes: cannot create %s: %s", qPrintable(Paths::sectionIndexDbPath()), qPrintable(m_sectionIndex.lastError()));
    }
    if (!m_gameIndex.open(Paths::gameIndexDbPath())) {
        qWarning("hop-tunes: game index unreadable (%s); rebuilding it", qPrintable(m_gameIndex.lastError()));
        m_gameIndex.close();
        setAside(Paths::gameIndexDbPath());
        if (!m_gameIndex.open(Paths::gameIndexDbPath()))
            qWarning("hop-tunes: cannot create %s: %s", qPrintable(Paths::gameIndexDbPath()), qPrintable(m_gameIndex.lastError()));
    }
    if (!m_store.load()) {
        // Never overwrite an unreadable profile list: set it aside and start fresh.
        const QString f = m_store.rootDir() + QStringLiteral("/profiles.json");
        const QString aside = f + QStringLiteral(".unreadable-") + QString::number(QDateTime::currentSecsSinceEpoch());
        qWarning("hop-tunes: profiles.json unreadable (%s); moved to %s", qPrintable(m_store.lastError()), qPrintable(aside));
        QFile::rename(f, aside);
        m_store.load();
    }
    m_legacyFolders = QSettings().value(QStringLiteral("library/folders")).toStringList();

    // Developer hook: HOPTUNES_PROFILE=<name> opens that profile (created if missing, PIN
    // profiles are never bypassed); HOPTUNES_PROFILE=:guest opens guest mode.
    const QString want = QString::fromLocal8Bit(qgetenv("HOPTUNES_PROFILE"));
    if (want == QLatin1String(":guest")) {
        openGuest();
    } else if (!want.isEmpty()) {
        QString id;
        for (const Profile &p : m_store.profiles())
            if (p.name == want) id = p.id;
        if (id.isEmpty()) createProfile(want, accents().value(0), {}, QUrl::fromLocalFile(suggestedFolder()));
        else if (!profileNeedsPin(id)) openProfile(id);
    } else if (m_store.count() == 1 && !m_store.profiles().constFirst().hasPin) {
        openProfile(m_store.profiles().constFirst().id);   // one profile, no PIN: no picker
    }
    return true;
}

// ---- profiles ---------------------------------------------------------------------

QStringList App::accents() const
{
    return {QStringLiteral("#4fd1c5"), QStringLiteral("#ff6b9a"), QStringLiteral("#ff8a4c"),
            QStringLiteral("#f2c94c"), QStringLiteral("#7cc4ff"), QStringLiteral("#b69cff")};
}

QString App::suggestedFolder() const
{
    if (!m_legacyFolders.isEmpty()) return m_legacyFolders.constFirst();
    // HOPTUNES_MUSIC_DIR names the folder offered on first run (tests, kiosks, portable setups).
    const QByteArray forced = qgetenv("HOPTUNES_MUSIC_DIR");
    const QString music = forced.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::MusicLocation)
                                           : QString::fromLocal8Bit(forced);
    return QFileInfo(music).isDir() ? QFileInfo(music).canonicalFilePath() : QString();
}

QVariantMap App::profileMap(const Profile &p) const
{
    QString avatar;
    if (p.hasAvatar) {
        // Cache-bust so QML reloads a changed picture.
        QUrl u = QUrl::fromLocalFile(m_store.avatarPath(p.id));
        u.setQuery(QStringLiteral("v=") + QString::number(QFileInfo(m_store.avatarPath(p.id)).lastModified().toMSecsSinceEpoch()));
        avatar = u.toString();
    }
    return {{QStringLiteral("id"), p.id},
            {QStringLiteral("name"), p.name},
            {QStringLiteral("initial"), p.name.left(1).toUpper()},
            {QStringLiteral("accent"), p.accent},
            {QStringLiteral("avatar"), avatar},
            {QStringLiteral("hasPin"), p.hasPin},
            {QStringLiteral("hidden"), p.hidden}};
}

QVariantMap App::profile() const
{
    if (m_guest)
        return {{QStringLiteral("id"), QString()}, {QStringLiteral("name"), QStringLiteral("guest")},
                {QStringLiteral("initial"), QStringLiteral("G")}, {QStringLiteral("accent"), accents().value(0)},
                {QStringLiteral("avatar"), QString()}, {QStringLiteral("hasPin"), false}};
    const Profile *p = m_store.find(m_profileId);
    return p ? profileMap(*p) : QVariantMap{};
}

QVariantList App::profiles() const
{
    QVariantList out;
    for (const Profile &p : m_store.profiles()) if (!p.hidden) out.append(profileMap(p));
    return out;
}

QVariantList App::hiddenProfiles() const
{
    QVariantList out;
    for (const Profile &p : m_store.profiles()) if (p.hidden) out.append(profileMap(p));
    return out;
}

QString App::hideProfile(const QString &id)
{
    const Profile *p = m_store.find(id);
    if (!p) return QStringLiteral("that profile no longer exists");
    if (p->hasPin) return QStringLiteral("a profile with a PIN cannot be hidden");
    if (!m_store.setHidden(id, true)) return m_store.lastError();
    emit profilesChanged();
    return {};
}

QString App::unhideProfile(const QString &id)
{
    if (!m_store.find(id)) return QStringLiteral("that profile no longer exists");
    if (!m_store.setHidden(id, false)) return m_store.lastError();
    emit profilesChanged();
    return {};
}

QString App::accent() const
{
    const Profile *p = m_store.find(m_profileId);
    const QString a = p ? p->accent : accents().value(0);
    // The accent is also a text colour; on a light background it needs to be darker to read.
    return lightTheme() ? QColor(a).darker(165).name() : a;
}

bool App::systemThemeAvailable() const
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return true;
#else
    return false;
#endif
}

bool App::lightTheme() const
{
    if (m_theme == QLatin1String("light")) return true;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (m_theme == QLatin1String("system"))
        return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light;
#endif
    return false;
}

void App::setTheme(const QString &theme)
{
    const QString t = (theme == QLatin1String("light") || theme == QLatin1String("system")) ? theme : QStringLiteral("dark");
    if (t == m_theme) return;
    m_theme = t;
    enforceLook();           // a colour that showed on the old theme may not show on this one: it goes back
    saveProfileSettings();
    emit appearanceChanged();
    emit profileChanged();   // accent
}

void App::setNotesyEnabled(bool on)
{
    if (on == m_notesyOn) return;
    m_notesyOn = on;
    saveProfileSettings();
    emit notesyEnabledChanged();
    emit notesyInChatChanged();
}

void App::setNotesyInChat(bool on)
{
    if (on == m_notesyChat) return;
    m_notesyChat = on;
    saveProfileSettings();
    emit notesyInChatChanged();
}

void App::setVoiceEnabled(bool on)
{
    if (on == m_voiceOn) return;
    m_voiceOn = on;
    updateVoiceListening();
    if (!on && !m_voiceCaption.isEmpty()) { m_voiceCaption.clear(); emit voiceCaptionChanged(); }
    saveProfileSettings();
    emit voiceChanged();
}

void App::setVoiceWake(const QString &w)
{
    const QString n = VoiceCommands::normalise(w).left(24);
    const QString use = n.isEmpty() ? QStringLiteral("computer") : n;
    if (use == m_voiceWake) return;
    if (!VoiceCommands::checkWake(use).isEmpty()) { m_voiceCaption = VoiceCommands::checkWake(use); emit voiceCaptionChanged(); return; }   // a command word can not be the wake word
    m_voiceWake = use;
    if (m_speech) m_speech->setVocabulary(VoiceCommands::vocabularyWith(m_voiceWake, m_voiceAliases));
    emit voiceStatusChanged();
    saveProfileSettings();
    emit voiceChanged();
}

void App::setVoiceDevice(const QString &id)
{
    if (id == m_voiceDevice) return;
    m_voiceDevice = id;
    if (m_voiceOn && !m_voiceMuted && m_mic.running()) { m_mic.stop(); updateVoiceListening(); }     // the microphone changes at once
    saveProfileSettings();
    emit voiceChanged();
}

void App::refreshVoiceDevices()
{
    m_voiceDevices = MicCapture::devices();
    emit voiceDevicesChanged();
}

void App::setVoiceMuted(bool on)
{
    if (on == m_voiceMuted) return;
    m_voiceMuted = on;
    updateVoiceListening();
}

bool App::voiceWakeKnown() const
{
    if (!m_speech || !m_speech->loaded()) return true;                       // nothing to say about it yet
    for (const QString &w : VoiceCommands::normalise(m_voiceWake).split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (!m_speech->knowsWord(w)) return false;
    return true;
}

void App::setSpeechEngine(SpeechEngine *e)
{
    m_speech.reset(e);
    if (!e) return;
    connect(e, &SpeechEngine::heard, this, [this](const QString &text) {
        if (m_dictating) { if (!text.trimmed().isEmpty()) emit voiceDictated(text.trimmed()); }          // talking to Notesy: the words go to her box, not to the commands
        else if (m_voiceOn && !m_voiceMuted) {
            m_voiceHeard = text; emit voiceHeardChanged();                       // shown in settings, so it is clear whether she hears at all (kept in memory only)
            voiceSay(VoiceCommands::pickHeard(text, m_speech ? m_speech->alternatives() : QStringList(), m_voiceWake), true);
        }
    });
    e->setVocabulary(VoiceCommands::vocabularyWith(m_voiceWake, m_voiceAliases));
    e->setFreeSpeech(m_dictating);
    connect(&m_mic, &MicCapture::audio, e, &SpeechEngine::feed, Qt::UniqueConnection);
}

// The microphone is open only while voice commands are on and not muted (or while the person is talking to Notesy); the sound goes to the
// speech engine and nowhere else, and is not kept.
void App::updateVoiceListening()
{
    QString status = QStringLiteral("off");
    const bool wanted = m_voiceOn || m_dictating;
    if (wanted) {
        if (m_voiceMuted && !m_dictating) status = QStringLiteral("muted");
        else {
            QString why;
            if (!m_speech) {
                auto *v = new VoskEngine;
                const QString model = SpeechModel::locate();
                if (model.isEmpty()) why = QStringLiteral("the speech model is not installed");
                else if (!v->load(model, &why)) { /* why says it */ }
                if (why.isEmpty()) setSpeechEngine(v); else delete v;
            }
            m_voiceNoSound = false;
            m_mic.setDevice(m_voiceDevice);
            if (why.isEmpty() && !m_mic.start(&why)) { /* why says it */ }
            status = why.isEmpty() ? QStringLiteral("listening") : why;
        }
    }
    if (status != QLatin1String("listening")) { m_mic.stop(); m_voiceNoSound = false; }
    if (m_speech && status != QLatin1String("listening")) m_speech->reset();
    m_voiceStatus = status;
    emit voiceStatusChanged();
}

void App::setVoiceDictation(bool on)
{
    if (on == m_dictating) return;
    m_dictating = on;
    m_dictateWhy.clear();
    updateVoiceListening();
    if (on && m_voiceStatus != QLatin1String("listening")) {                   // it could not listen: keep the reason to show, and stay off
        m_dictateWhy = m_voiceStatus;
        m_dictating = false;
        updateVoiceListening();
    }
    if (m_speech) m_speech->setFreeSpeech(m_dictating);
    emit voiceStatusChanged();
}

QVariantList App::voiceAliases() const
{
    QVariantList out;
    for (const VoiceCommands::Alias &a : m_voiceAliases) {
        bool known = true;
        if (m_speech && m_speech->loaded())
            for (const QString &w : VoiceCommands::normalise(VoiceCommands::resolveWake(a.from, m_voiceWake)).split(QLatin1Char(' '), Qt::SkipEmptyParts)) if (!m_speech->knowsWord(w)) known = false;
        out.append(QVariantMap{{"from", VoiceCommands::resolveWake(a.from, m_voiceWake)}, {"to", VoiceCommands::resolveWake(a.to, m_voiceWake)}, {"group", a.group}, {"known", known}});
    }
    return out;
}

QString App::addVoiceAlias(const QString &from, const QString &to, const QString &group)
{
    if (m_guest) return QStringLiteral("a guest keeps nothing: pick a profile first");
    if (m_voiceAliases.size() >= 1000) return QStringLiteral("that is plenty (1000): remove one first");
    // the wake word, if typed, is kept as the {wake} target so a later rename carries the wording along
    const QString f = VoiceCommands::targetWake(from, m_voiceWake), t = VoiceCommands::targetWake(to, m_voiceWake);
    const QString why = VoiceCommands::checkAlias(f, t, m_voiceWake);
    if (!why.isEmpty()) return why;
    for (const VoiceCommands::Alias &a : std::as_const(m_voiceAliases)) if (a.from == f) return QStringLiteral("\"") + f + QStringLiteral("\" already means something: remove that one first");
    m_voiceAliases.append({f, t, group.left(40)});
    if (m_speech) m_speech->setVocabulary(VoiceCommands::vocabularyWith(m_voiceWake, m_voiceAliases));
    saveProfileSettings();
    emit voiceChanged();
    return {};
}

void App::removeVoiceAlias(int index)
{
    if (index < 0 || index >= m_voiceAliases.size()) return;
    m_voiceAliases.removeAt(index);
    if (m_speech) m_speech->setVocabulary(VoiceCommands::vocabularyWith(m_voiceWake, m_voiceAliases));
    saveProfileSettings();
    emit voiceChanged();
}

QStringList App::voiceExamplesFor(const QString &tab) const { return VoiceCommands::examplesFor(tab, m_voiceWake); }

QVariantMap App::voiceSay(const QString &heard, bool needWake)
{
    if (!m_voiceOn) return {{"ok", false}, {"reply", QStringLiteral("voice commands are off")}};
    const VoiceIntent v = VoiceCommands::parse(VoiceCommands::applyAliases(heard, m_voiceAliases, m_voiceWake), m_voiceWake, needWake);
    if (!v.heardWake && v.reply.isEmpty()) return {{"ok", false}, {"reply", QString()}};      // not for us: nothing shown, nothing done
    m_voiceCaption = v.reply.isEmpty() ? v.said : v.reply;
    emit voiceCaptionChanged();
    QVariantMap out{{"ok", v.ok}, {"reply", v.reply}, {"said", v.said}, {"action", v.action}, {"args", v.args}};
    if (!v.ok) return out;
    const QString pendingGame = m_voicePendingGame, pendingTitle = m_voicePendingTitle;
    const bool pendingFresh = !pendingGame.isEmpty() && m_voicePendingAge.isValid() && m_voicePendingAge.elapsed() < 15000;
    const QString suggestText = m_voiceSuggestText, suggestFrom = m_voiceSuggestFrom, suggestTo = m_voiceSuggestTo;
    const bool suggestFresh = !suggestText.isEmpty() && m_voiceSuggestAge.isValid() && m_voiceSuggestAge.elapsed() < 15000;
    if (v.action != QLatin1String("playmedia")) m_voicePendingGame.clear();       // anything but a new "play": the question is dropped
    if (v.action != QLatin1String("remember")) m_voiceSuggestText.clear();       // (a yes can only answer the question just asked)
    if (v.action == QLatin1String("suggest")) {   // close to something but not sure: ask, and do nothing until a spoken yes
        m_voiceSuggestText = v.suggest; m_voiceSuggestFrom = v.args.value("from").toString(); m_voiceSuggestTo = v.args.value("to").toString(); m_voiceSuggestAge.start();
        return out;
    }
    if (v.action == QLatin1String("remember")) {
        QVariantMap r{{"ok", false}, {"reply", QStringLiteral("nothing to remember")}};
        if (!m_voiceLearnFrom.isEmpty() && m_voiceLearnAge.isValid() && m_voiceLearnAge.elapsed() < 60000) {
            const QString why = addVoiceAlias(m_voiceLearnFrom, m_voiceLearnTo, QStringLiteral("going to a screen"));
            r = why.isEmpty() ? QVariantMap{{"ok", true}, {"reply", QStringLiteral("ok, \"") + m_voiceLearnFrom + QStringLiteral("\" now means \"") + m_voiceLearnTo + QStringLiteral("\"")}} : QVariantMap{{"ok", false}, {"reply", why}};
            m_voiceLearnFrom.clear(); m_voiceLearnTo.clear();
        }
        out["ok"] = r.value("ok"); out["reply"] = r.value("reply");
        m_voiceCaption = r.value("reply").toString(); emit voiceCaptionChanged();
        return out;
    }
    if (v.action == QLatin1String("confirm") && suggestFresh) {   // yes to "did you mean ...?": do it now, and offer to remember the wording
        QVariantMap r = voiceSay(m_voiceWake + QLatin1Char(' ') + suggestText, true);
        m_voiceLearnFrom = suggestFrom; m_voiceLearnTo = suggestTo; m_voiceLearnAge.start();
        m_voiceCaption = r.value("reply").toString() + QStringLiteral("  \u00b7  say \"remember that\" to teach her that \"") + suggestFrom + QStringLiteral("\" means \"") + suggestTo + QStringLiteral("\"");
        emit voiceCaptionChanged();
        out["ok"] = r.value("ok"); out["reply"] = m_voiceCaption;
        return out;
    }
    if (v.action == QLatin1String("confirm")) {
        QVariantMap r{{"ok", false}, {"reply", QStringLiteral("nothing to confirm")}};
        if (pendingFresh) {
            const QString why = launchGame(pendingGame);
            r = why.isEmpty() ? QVariantMap{{"ok", true}, {"reply", QStringLiteral("starting ") + pendingTitle}} : QVariantMap{{"ok", false}, {"reply", why}};
        }
        out["ok"] = r.value("ok"); out["reply"] = r.value("reply");
        m_voiceCaption = r.value("reply").toString(); emit voiceCaptionChanged();
        return out;
    }
    if (v.action == QLatin1String("playback")) {
        const QString w = v.args.value("what").toString();
        if (w == QLatin1String("play")) m_player.play();
        else if (w == QLatin1String("pause")) m_player.pause();
        else if (w == QLatin1String("next")) m_player.next();
        else if (w == QLatin1String("previous")) m_player.previous();
        else if (w == QLatin1String("louder")) m_player.setVolume(m_player.volume() + 0.1);
        else if (w == QLatin1String("quieter")) m_player.setVolume(m_player.volume() - 0.1);
        else if (w == QLatin1String("mute")) m_player.setVolume(0);
    } else if (v.action == QLatin1String("playmedia")) {
        const QVariantMap r = voicePlayMedia(v.args.value("query").toString());
        out["ok"] = r.value("ok"); out["reply"] = r.value("reply");
        m_voiceCaption = r.value("reply").toString(); emit voiceCaptionChanged();
    } else if (v.action == QLatin1String("openitem") || v.action == QLatin1String("read")) {
        const bool read = v.action == QLatin1String("read");
        QVariantMap r = voiceItem(v.args.value("query").toString(), read ? QStringList{QStringLiteral("ebooks")} : QStringList{});
        if (!r.value("ok").toBool() && v.args.value("fallback").toBool()) { emit voiceCommand(out); r = {{"ok", true}, {"reply", v.reply}}; }   // nothing of that name: go to the place instead
        out["ok"] = r.value("ok"); out["reply"] = r.value("reply");
        m_voiceCaption = r.value("reply").toString(); emit voiceCaptionChanged();
    } else if (v.action == QLatin1String("step") && (v.args.value("unit").toString() == QLatin1String("page") || v.args.value("unit").toString() == QLatin1String("picture")
                                                      || v.args.value("unit").toString() == QLatin1String("photo") || v.args.value("unit").toString() == QLatin1String("image"))) {
        emit voiceCommand(out);   // a page of the open book, a picture of the open album: the screen that shows it turns it
    } else if (v.action == QLatin1String("resume") || v.action == QLatin1String("step") || v.action == QLatin1String("skip")) {
        const QVariantMap r = v.action == QLatin1String("resume") ? voiceResume(v.args.value("kind").toString())
                            : v.action == QLatin1String("skip") ? voiceSkip(v.args.value("seconds").toInt())
                            : voiceStep(v.args.value("unit").toString(), v.args.value("dir").toString());
        out["ok"] = r.value("ok"); out["reply"] = r.value("reply");
        m_voiceCaption = r.value("reply").toString(); emit voiceCaptionChanged();
    } else emit voiceCommand(out);
    return out;
}

// "play ..." by voice: look in the person's own files (artists, albums, songs, videos) for what was said and start the closest fit.
// An artist starts with the first song of the first album; an album from its first song; a song from itself; a video where it left off.
// "star wars episode 1" finds the film or episode whose name says episode 1 (also "Episode I", S01E01, 1x01). Nothing is looked up online.
QVariantMap App::voicePlayMedia(const QString &spoken, bool dryRun)
{
    const MediaMatch::Query q = MediaMatch::parseQuery(spoken);
    auto no = [&](const QString &why) { return QVariantMap{{"ok", false}, {"reply", why}}; };
    if (q.words.isEmpty()) return no(QStringLiteral("play what? try \"play linkin park\""));
    if (!profileReady()) return no(QStringLiteral("open a profile first"));
    enum Kind { kNone, kSong, kAlbum, kVideo, kArtist };            // (also the order that wins a tie: an artist, then a video, an album, a song)
    struct Pick { int score = 0; Kind kind = kNone; QString ref, name, path; };
    Pick best;
    QCollator natural; natural.setNumericMode(true); natural.setCaseSensitivity(Qt::CaseInsensitive);
    auto offer = [&](int score, Kind kind, const QString &ref, const QString &name, const QString &path) {
        if (score <= 0) return;
        const bool better = score > best.score || (score == best.score && kind > best.kind)
                            || (score == best.score && kind == kVideo && best.kind == kVideo && natural.compare(path, best.path) < 0);   // the first episode, not the tenth
        if (better) best = {score, kind, ref, name, path};
    };
    const bool by = !q.byWords.isEmpty();
    auto artistOk = [&](const Track &t) { return !by || MediaMatch::score(q.byWords, t.artist + QLatin1Char(' ') + t.albumArtist) > 0; };
    if (q.episode == 0) {   // music (an episode number means a video was asked for)
        QSet<QString> artists;
        for (const Track &t : std::as_const(m_library)) {
            if (artistOk(t)) offer(MediaMatch::score(q.words, t.displayTitle()), kSong, t.path, t.displayTitle(), t.path);
            if (!by) artists.insert(t.albumArtist.isEmpty() ? t.displayArtist() : t.albumArtist);
        }
        for (const QString &a : std::as_const(artists)) offer(MediaMatch::score(q.words, a), kArtist, a, a, {});
        for (const Album &a : m_fullCollection.albums())
            if (!by || MediaMatch::score(q.byWords, a.artist) > 0) offer(MediaMatch::score(q.words, a.title), kAlbum, a.artist + kRefSep + a.title, a.title, {});
    }
    if (!by) {   // videos: the file name and the folder it is in count together (a series folder names the show, the file may just say "Episode 1")
        for (const Video &v : m_videoIndex.videosUnder(reachable(allVideoFolders()))) {
            const QFileInfo fi(v.path);
            const QString name = fi.dir().dirName() + QLatin1Char(' ') + fi.completeBaseName();
            if (!MediaMatch::episodeMatches(name, q.season, q.episode)) continue;
            int sc = MediaMatch::score(q.words, name);
            if (sc == 0) sc = MediaMatch::score(q.words, v.shownTitle());
            offer(sc, kVideo, v.path, v.shownTitle(), v.path);
        }
    }
    if (best.kind == kNone) {
        // saved podcasts and audiobooks of their own, then a game (which is only ever asked about: a spoken yes starts it)
        const QVariantMap s = voiceItem(spoken, {QStringLiteral("podcasts"), QStringLiteral("audiobooks")}, dryRun);
        if (s.value("ok").toBool()) return s;
        const QVariantMap g = voiceItem(spoken, {QStringLiteral("games")}, true);
        if (g.value("ok").toBool()) {
            if (!dryRun) { m_voicePendingGame = g.value("path").toString(); m_voicePendingTitle = g.value("name").toString(); m_voicePendingAge.start(); }
            return {{"ok", true}, {"reply", QStringLiteral("start ") + g.value("name").toString() + QStringLiteral("? say yes")}, {"kind", QStringLiteral("game-ask")}, {"name", g.value("name")}, {"path", g.value("path")}};
        }
        return no(QStringLiteral("i could not find \"") + spoken + QStringLiteral("\" in your files"));
    }
    static const char *kinds[] = {"none", "song", "album", "video", "artist"};
    const QVariantMap found{{"ok", true}, {"reply", QStringLiteral("playing ") + best.name}, {"kind", QString::fromLatin1(kinds[best.kind])}, {"name", best.name}, {"path", best.path}};
    if (dryRun) return found;
    m_djSeed.clear(); emit djChanged();
    if (best.kind == kVideo) { openVideoFile(best.path); return found; }
    QList<Track> queue;
    int start = 0;
    if (best.kind == kArtist) {
        for (const Track &t : std::as_const(m_library)) if ((t.albumArtist.isEmpty() ? t.displayArtist() : t.albumArtist) == best.ref || t.artist == best.ref) queue.append(t);
        std::sort(queue.begin(), queue.end(), [](const Track &a, const Track &b) {
            if (a.year != b.year) return a.year < b.year;
            if (a.album != b.album) return QString::localeAwareCompare(a.album, b.album) < 0;
            if (a.disc != b.disc) return a.disc < b.disc;
            return a.trackNo < b.trackNo;
        });
    } else if (best.kind == kAlbum) {
        queue = tracksForAlbumRef(best.ref);
    } else {   // a song: from itself, with the rest of its album after it
        const int row = m_libraryIndex.value(best.path, -1);
        if (row >= 0) {
            const Track &t = m_library[row];
            queue = tracksForAlbumRef((t.albumArtist.isEmpty() ? t.displayArtist() : t.albumArtist) + kRefSep + t.displayAlbum());
            for (int i = 0; i < queue.size(); ++i) if (queue[i].path == best.path) start = i;
            if (queue.isEmpty()) queue.append(t);
        }
    }
    if (queue.isEmpty()) return no(QStringLiteral("i could not play \"") + best.name + QLatin1Char('"'));
    m_player.setQueue(queue, start);
    return found;
}

QVariantMap App::voiceItem(const QString &spoken, const QStringList &kinds, bool dryRun)
{
    const MediaMatch::Query q = MediaMatch::parseQuery(spoken);
    auto no = [&](const QString &why) { return QVariantMap{{"ok", false}, {"reply", why}}; };
    if (q.words.isEmpty()) return no(QStringLiteral("which one? try \"open dune\""));
    if (!profileReady()) return no(QStringLiteral("open a profile first"));
    auto wanted = [&](const char *k) { return kinds.isEmpty() || kinds.contains(QLatin1String(k)); };
    enum Kind { kNone, kEpisode, kShow, kBook, kAlbum, kGame };   // (also the order that wins a tie: a game, an album, a book, a show, an episode)
    struct Pick { int score = 0; Kind kind = kNone; QString section, name, path, dir; int row = -1; };
    Pick best;
    auto offer = [&](int score, Kind kind, const QString &section, const QString &name, const QString &path, int row, const QString &dir = {}) {
        if (score <= 0) return;
        if (score > best.score || (score == best.score && kind > best.kind)) best = {score, kind, section, name, path, dir, row};
    };
    for (const char *sec : {"podcasts", "audiobooks", "ebooks"}) {
        if (!wanted(sec)) continue;
        const int si = sectionIndexOf(QLatin1String(sec));
        if (si < 0) continue;
        const QList<SectionItem> &items = m_sec[si]->model.items();
        const bool book = QLatin1String(sec) == QLatin1String("ebooks");
        QSet<QString> shows;
        for (int r = 0; r < items.size(); ++r) {
            offer(MediaMatch::score(q.words, items[r].title), book ? kBook : kEpisode, QLatin1String(sec), items[r].title, items[r].path, r);
            if (!book && !items[r].group.isEmpty() && !shows.contains(items[r].group)) {
                shows.insert(items[r].group);
                offer(MediaMatch::score(q.words, items[r].group), kShow, QLatin1String(sec), items[r].group, {}, r);
            }
        }
    }
    if (wanted("pictures"))
        for (const QVariant &av : std::as_const(m_pictureAlbums)) {
            const QVariantMap a = av.toMap();
            offer(MediaMatch::score(q.words, a.value(QStringLiteral("name")).toString()), kAlbum, QStringLiteral("pictures"), a.value(QStringLiteral("name")).toString(), {}, -1, a.value(QStringLiteral("dir")).toString());
        }
    if (wanted("games"))
        for (const QVariant &v : m_games.allItems()) {
            const QVariantMap g = v.toMap();
            offer(MediaMatch::score(q.words, g.value(QStringLiteral("title")).toString()), kGame, QStringLiteral("games"), g.value(QStringLiteral("title")).toString(), g.value(QStringLiteral("path")).toString(), -1);
        }
    if (best.kind == kNone) return no(QStringLiteral("i could not find \"") + spoken + QStringLiteral("\" in your files"));
    // a show: the episode left unfinished, else the newest saved (the one with the latest file date)
    if (best.kind == kShow) {
        const int si = sectionIndexOf(best.section);
        const QList<SectionItem> &items = m_sec[si]->model.items();
        int pick = -1;
        for (int r = 0; r < items.size(); ++r) {
            if (items[r].group != best.name) continue;
            const QModelIndex ix = m_sec[si]->model.index(r);
            const bool played = m_sec[si]->model.data(ix, SectionListModel::PlayedRole).toBool();
            const bool started = m_sec[si]->model.data(ix, SectionListModel::ProgressRole).toDouble() > 0 && !played;
            if (started) { pick = r; break; }
            if (!played && (pick < 0 || items[r].mtime > items[pick].mtime)) pick = r;
        }
        if (pick < 0) for (int r = 0; r < items.size(); ++r) if (items[r].group == best.name && (pick < 0 || items[r].mtime > items[pick].mtime)) pick = r;
        if (pick < 0) return no(QStringLiteral("there is nothing saved for ") + best.name);
        best.row = pick; best.path = items[pick].path; best.kind = kEpisode;
    }
    static const char *kinds_[] = {"none", "episode", "show", "book", "album", "game"};
    const bool listen = best.kind == kEpisode;
    const QString verb = listen ? QStringLiteral("playing ") : best.kind == kBook ? QStringLiteral("opening ") : QStringLiteral("opening ");
    const QVariantMap found{{"ok", true}, {"reply", verb + best.name}, {"kind", QString::fromLatin1(kinds_[best.kind])}, {"section", best.section}, {"name", best.name}, {"path", best.path}};
    if (dryRun) return found;
    auto goTab = [&](const QString &tab, const QVariantMap &extra = {}) {
        QVariantMap a{{"view", QStringLiteral("collection")}, {"tab", tab}};
        for (auto it = extra.begin(); it != extra.end(); ++it) a.insert(it.key(), it.value());
        emit voiceCommand({{"ok", true}, {"action", QStringLiteral("goto")}, {"args", a}});
    };
    if (best.kind == kEpisode) { playSectionItem(best.section, best.row); goTab(best.section); }
    else if (best.kind == kBook) { openBook(best.row); goTab(QStringLiteral("ebooks")); }
    else if (best.kind == kAlbum) { goTab(QStringLiteral("pictures")); openPictureAlbum(best.dir); }
    else if (best.kind == kGame) goTab(QStringLiteral("games"), {{"openPath", best.path}});
    return found;
}

QVariantMap App::voiceResume(const QString &kind, bool dryRun)
{
    auto no = [&](const QString &why) { return QVariantMap{{"ok", false}, {"reply", why}}; };
    if (!profileReady() || !m_db.isOpen()) return no(QStringLiteral("open a profile first"));
    const bool read = kind == QLatin1String("read");
    qint64 newest = 0; QString section, path; int row = -1;
    for (const char *sec : {"podcasts", "audiobooks", "ebooks"}) {
        const bool book = QLatin1String(sec) == QLatin1String("ebooks");
        if (book != read) continue;
        const int si = sectionIndexOf(QLatin1String(sec));
        if (si < 0) continue;
        const QList<SectionItem> &items = m_sec[si]->model.items();
        for (int r = 0; r < items.size(); ++r) {
            const QModelIndex ix = m_sec[si]->model.index(r);
            if (m_sec[si]->model.data(ix, SectionListModel::PlayedRole).toBool()) continue;
            const VideoProgress p = m_db.videoProgress(items[r].path);
            if (p.positionMs > 0 && p.updatedAt >= newest) { newest = p.updatedAt; section = QLatin1String(sec); path = items[r].path; row = r; }
        }
    }
    if (row < 0) return no(read ? QStringLiteral("there is no book you were in the middle of") : QStringLiteral("there is nothing you were in the middle of"));
    const QString name = m_sec[sectionIndexOf(section)]->model.titleAt(row);
    const QVariantMap found{{"ok", true}, {"reply", (read ? QStringLiteral("continuing ") : QStringLiteral("continuing ")) + name}, {"section", section}, {"name", name}, {"path", path}};
    if (dryRun) return found;
    if (read) openBook(row); else playSectionItem(section, row);
    emit voiceCommand({{"ok", true}, {"action", QStringLiteral("goto")}, {"args", QVariantMap{{"view", QStringLiteral("collection")}, {"tab", section}}}});
    return found;
}

QVariantMap App::voiceStep(const QString &unit, const QString &dir)
{
    auto no = [&](const QString &why) { return QVariantMap{{"ok", false}, {"reply", why}}; };
    const int step = dir == QLatin1String("previous") ? -1 : 1;
    if (m_book.isOpen() && (unit == QLatin1String("chapter"))) {
        const int to = m_bookChapter + step;
        if (to < 0 || to >= m_book.chapterCount()) return no(step > 0 ? QStringLiteral("that is the last chapter") : QStringLiteral("that is the first chapter"));
        goToBookChapter(to);
        return {{"ok", true}, {"reply", QStringLiteral("chapter %1").arg(to + 1)}};
    }
    if (const Track *t = m_player.currentTrack(); t && (unit == QLatin1String("chapter") || unit == QLatin1String("episode"))) {
        for (const char *sec : {"podcasts", "audiobooks"}) {   // the next one saved in the same section (an episode, a part of the audiobook)
            const int si = sectionIndexOf(QLatin1String(sec));
            if (si < 0) continue;
            const QList<SectionItem> &items = m_sec[si]->model.items();
            for (int r = 0; r < items.size(); ++r) {
                if (items[r].path != t->path) continue;
                const QString group = items[r].group;
                for (int n = r + step; n >= 0 && n < items.size(); n += step)
                    if (items[n].group == group) {
                        playSectionItem(QLatin1String(sec), n);
                        return {{"ok", true}, {"reply", (step > 0 ? QStringLiteral("next ") : QStringLiteral("previous ")) + items[n].title}};
                    }
                return no(step > 0 ? QStringLiteral("that is the last one") : QStringLiteral("that is the first one"));
            }
        }
    }
    if (unit == QLatin1String("chapter") || unit == QLatin1String("episode")) return no(QStringLiteral("nothing is open to move through"));
    if (m_player.hasTrack()) { if (step > 0) m_player.next(); else m_player.previous(); return {{"ok", true}, {"reply", step > 0 ? QStringLiteral("next") : QStringLiteral("previous")}}; }
    return no(QStringLiteral("nothing is playing"));
}

QVariantMap App::voiceSkip(int seconds)
{
    if (!m_player.hasTrack()) return {{"ok", false}, {"reply", QStringLiteral("nothing is playing")}};
    const qint64 to = qBound<qint64>(0, m_player.position() + qint64(seconds) * 1000, qMax<qint64>(0, m_player.duration()));
    m_player.seek(to);
    return {{"ok", true}, {"reply", seconds >= 0 ? QStringLiteral("forward %1 seconds").arg(seconds) : QStringLiteral("back %1 seconds").arg(-seconds)}};
}

void App::setNotesyChatRate(int r)
{
    r = qBound(0, r, 4);
    if (r == m_notesyRate) return;
    m_notesyRate = r;
    saveProfileSettings();
    emit notesyInChatChanged();
}

void App::setBigPicture(bool on)
{
    if (on == m_bigPicture) return;
    m_bigPicture = on;
    emit bigPictureChanged();
}

void App::setBigPictureStart(bool on)
{
    if (on == m_bigPictureStart || m_guest) return;
    m_bigPictureStart = on;
    saveProfileSettings();
    emit bigPictureStartChanged();
}

QVariantList App::recentGames(int count) const
{
    QList<QPair<qint64, QVariantMap>> have;
    for (const QVariant &v : m_games.allItems()) {
        const QVariantMap m = v.toMap();
        const auto it = m_gameActivity.constFind(m.value(QStringLiteral("path")).toString());
        if (it != m_gameActivity.constEnd() && it->last > 0) have.append({it->last, m});
    }
    std::sort(have.begin(), have.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QVariantList out;
    for (const auto &p : std::as_const(have)) { if (out.size() >= qMax(0, count)) break; out << p.second; }
    return out;
}

void App::setGamesPauseMusic(bool on)
{
    if (on == m_gamesPauseMusic) return;
    m_gamesPauseMusic = on;
    saveProfileSettings();
    emit gamesPauseMusicChanged();
}

void App::setReduceMotion(bool on)
{
    if (on == m_reduceMotion) return;
    m_reduceMotion = on;
    saveProfileSettings();
    emit appearanceChanged();
}

bool App::profileNeedsPin(const QString &id) const
{
    const Profile *p = m_store.find(id);
    return p && p->hasPin;
}

QString App::createProfile(const QString &name, const QString &accent, const QString &pin, const QUrl &folder)
{
    if (!ProfileStore::isValidName(name)) return QStringLiteral("give the profile a name (up to 40 characters)");
    for (const Profile &p : m_store.profiles())
        if (p.name.compare(name.trimmed(), Qt::CaseInsensitive) == 0) return QStringLiteral("there is already a profile with that name");
    if (!pin.isEmpty() && !ProfileStore::isValidPin(pin)) return QStringLiteral("a PIN is 4 to 8 digits");
    const bool first = m_store.count() == 0;
    const QString id = m_store.create(name, accent, pin);
    if (id.isEmpty()) return m_store.lastError();

    QStringList folders;
    if (first) folders = m_legacyFolders;   // adopt the folders from before profiles existed
    const QString chosen = folder.isEmpty() ? QString()
        : QFileInfo(Paths::folderPath(folder)).canonicalFilePath();
    if (!chosen.isEmpty() && !folders.contains(chosen)) folders.prepend(chosen);
    m_store.saveSettings(id, {{QStringLiteral("folders"), QJsonArray::fromStringList(folders)}});
    if (first && !m_legacyFolders.isEmpty()) QSettings().remove(QStringLiteral("library"));
    emit profilesChanged();
    activate(id, false);
    return {};
}

QString App::openProfile(const QString &id, const QString &pin)
{
    const Profile *p = m_store.find(id);
    if (!p) return QStringLiteral("that profile no longer exists");
    const QString denied = checkPinLocked(id, pin);
    if (!denied.isEmpty()) return denied;
    activate(id, false);
    return {};
}

QString App::checkPinLocked(const QString &id, const QString &pin)
{
    const Profile *p = m_store.find(id);
    if (!p) return QStringLiteral("that profile no longer exists");
    if (!p->hasPin) return {};
    PinLock &lock = m_pinLocks[id];
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lock.until > now) return QStringLiteral("too many tries. wait %1 s").arg((lock.until - now + 999) / 1000);
    if (!m_store.checkPin(id, pin)) {
        if (++lock.fails >= 5) { lock.fails = 0; lock.until = now + 30'000; }
        return QStringLiteral("wrong PIN");
    }
    lock = {};
    return {};
}

void App::openGuest() { activate({}, true); }

void App::activate(const QString &id, bool guest)
{
    leaveProfile();
    m_exportVerifiedFor.clear();
    m_driveStateKnown = false;
    m_profileId = id;
    m_guest = guest;
    const QJsonObject s = guest ? QJsonObject{} : m_store.settings(id);
    m_folders.clear();
    m_videoFolders.clear();
    m_videoFoldersOwn = false;
    m_albumNames.clear();
    resetSlots();
    m_artistMerges.clear();
    m_albumMoves.clear();
    m_songMoves.clear();
    m_qpShow.clear();
    m_videoCatFolders.clear();
    m_videoCategory = QStringLiteral("movies");
    for (auto &sec : m_sec) sec->folders.clear();
    m_gameFolders.clear();
    m_gameFolderKinds.clear();
    if (guest) {
        if (!suggestedFolder().isEmpty()) m_folders << suggestedFolder();
    } else {
        for (const QJsonValue &v : s.value(QStringLiteral("folders")).toArray()) m_folders << v.toString();
        for (auto &sec : m_sec)
            for (const QJsonValue &v : s.value(sectionKey(sec->kind) + QStringLiteral("Folders")).toArray())
                sec->folders << v.toString();
        for (const QJsonValue &v : s.value(QStringLiteral("gamesFolders")).toArray()) m_gameFolders << v.toString();
        { const QJsonObject kinds = s.value(QStringLiteral("gamesFolderKinds")).toObject(); for (auto it = kinds.begin(); it != kinds.end(); ++it) if (m_gameFolders.contains(it.key())) m_gameFolderKinds.insert(it.key(), it.value().toString()); m_gameScanner.setKinds(m_gameFolderKinds); }
        const QJsonObject am = s.value(QStringLiteral("artistMerges")).toObject();
        for (auto it = am.constBegin(); it != am.constEnd(); ++it)
            if (it.value().isString() && !it.value().toString().isEmpty()) m_artistMerges.insert(it.key(), it.value().toString());
        const QJsonObject mv = s.value(QStringLiteral("albumMoves")).toObject();
        for (auto it = mv.constBegin(); it != mv.constEnd(); ++it)
            if (it.value().isString() && !it.value().toString().isEmpty()) m_albumMoves.insert(it.key(), it.value().toString());
        const QJsonObject qs = s.value(QStringLiteral("quickplayShow")).toObject();
        for (auto it = qs.constBegin(); it != qs.constEnd(); ++it) if (it.value().isBool() && !it.value().toBool()) m_qpShow.insert(it.key(), false);
        const QJsonObject sv = s.value(QStringLiteral("songMoves")).toObject();
        for (auto it = sv.constBegin(); it != sv.constEnd(); ++it)
            if (it.value().isString() && !it.value().toString().isEmpty()) m_songMoves.insert(it.key(), it.value().toString());
        const QJsonObject an = s.value(QStringLiteral("pictureAlbumNames")).toObject();
        for (auto it = an.constBegin(); it != an.constEnd(); ++it) m_albumNames.insert(it.key(), it.value().toString());
        if (s.contains(QStringLiteral("videoFolders"))) {
            m_videoFoldersOwn = true;
            for (const QJsonValue &v : s.value(QStringLiteral("videoFolders")).toArray()) m_videoFolders << v.toString();
        }
        const QJsonObject cats = s.value(QStringLiteral("videoCategoryFolders")).toObject();
        for (const QString &c : videoCategories())
            for (const QJsonValue &v : cats.value(c).toArray()) m_videoCatFolders[c] << v.toString();
    }
    m_loadingSettings = true;
    m_player.setVolume(s.value(QStringLiteral("volume")).toDouble(1.0));
    m_player.setCrossfadeMs(s.value(QStringLiteral("crossfadeMs")).toInt(0));
    m_player.setReplayGainMode(s.value(QStringLiteral("replayGain")).toInt(Player::GainOff));
    m_player.setReplayGainPreamp(s.value(QStringLiteral("replayGainPreamp")).toDouble(0.0));
    m_player.setRepeatMode(s.value(QStringLiteral("repeat")).toInt(Player::RepeatOff));
    m_player.setShuffle(s.value(QStringLiteral("shuffle")).toBool(false));
    m_theme = s.value(QStringLiteral("theme")).toString(QStringLiteral("dark"));
    m_reduceMotion = s.value(QStringLiteral("reduceMotion")).toBool(false);
    m_gamesPauseMusic = s.value(QStringLiteral("gamesPauseMusic")).toBool(true);
    m_padNav.setEnabled(s.value(QStringLiteral("controllerNav")).toBool(true));                 // a controller moves around (when the window is the active one)
    m_keyboard.setMode(s.value(QStringLiteral("keyboardMode")).toString(QStringLiteral("auto")));
    m_bigPictureStart = !guest && s.value(QStringLiteral("bigPictureStart")).toBool(false);
    emit bigPictureStartChanged();
    if (m_bigPictureStart) setBigPicture(true);
    m_builtinCore.clear();
    { const QJsonObject b = s.value(QStringLiteral("builtinCores")).toObject(); for (auto it = b.begin(); it != b.end(); ++it) if (CoreCatalog::byId(it.value().toString())) m_builtinCore.insert(it.key(), it.value().toString()); }
    m_notesyOn = s.value(QStringLiteral("notesyOn")).toBool(false);
    m_notesyChat = s.value(QStringLiteral("notesyChat")).toBool(false);
    m_notesyRate = qBound(0, s.value(QStringLiteral("notesyRate")).toInt(1), 4);
    m_voiceOn = s.value(QStringLiteral("voiceOn")).toBool(false);
    m_voiceWake = VoiceCommands::normalise(s.value(QStringLiteral("voiceWake")).toString(QStringLiteral("computer"))).left(24);
    if (m_voiceWake.isEmpty()) m_voiceWake = QStringLiteral("computer");
    m_voiceDevice = s.value(QStringLiteral("voiceDevice")).toString().left(120);
    m_voiceAliases.clear();
    for (const QJsonValue &v : s.value(QStringLiteral("voiceAliases")).toArray()) {
        const QJsonObject o = v.toObject();
        // (kept as saved: the {wake} target must survive, so the text is only trimmed and lower-cased here)
        const QString f = o.value(QStringLiteral("from")).toString().toLower().simplified().left(80), t = o.value(QStringLiteral("to")).toString().toLower().simplified().left(120);
        if (!f.isEmpty() && !t.isEmpty() && f != t && m_voiceAliases.size() < 1000) m_voiceAliases.append({f, t, o.value(QStringLiteral("group")).toString().left(40)});
    }
    m_voiceCaption.clear(); m_voiceHeard.clear();
    emit voiceChanged();
    updateVoiceListening();
    emit notesyEnabledChanged();
    emit notesyInChatChanged();
    m_nowPlaying = guest ? QJsonObject{} : s.value(QStringLiteral("nowPlaying")).toObject();
    updateAnalysisAvailable();
    m_androidGamesOn = !guest && s.value(QStringLiteral("androidGames")).toBool(false);
    m_blurHidden = !guest && s.value(QStringLiteral("blurHiddenProfiles")).toBool(false);
    emit blurHiddenProfilesChanged();
    m_androidGames.clear();
    { const QString gm = s.value(QStringLiteral("gamesShelfMode")).toString(); m_gamesShelfMode = (gm == QLatin1String("bookshelf") || gm == QLatin1String("menu") || gm == QLatin1String("recomps")) ? gm : QStringLiteral("covers"); }
    m_videoViewStyle = s.value(QStringLiteral("videoViewStyle")).toString(QStringLiteral("window"));
    if (m_videoViewStyle != QLatin1String("theater") && m_videoViewStyle != QLatin1String("fullscreen")) m_videoViewStyle = QStringLiteral("window");
    m_appsEnabled = !guest && s.value(QStringLiteral("appsEnabled")).toBool(false);
    emit appsEnabledChanged();
    m_appHints = guest || s.value(QStringLiteral("appHints")).toBool(true);
    emit appHintsChanged();
    m_appsBgs.clear(); m_appsBg.clear(); m_appsDim = 25; m_gamesBg.clear(); m_gamesDim = 25; m_recompsBg.clear(); m_recompsDim = 25;
    { const QString rm = s.value(QStringLiteral("recompsShelfMode")).toString(); m_recompsShelfMode = (rm == QLatin1String("bookshelf") || rm == QLatin1String("menu")) ? rm : QStringLiteral("covers"); emit recompsShelfModeChanged(); }
    m_textColors.clear(); m_mainBg.clear(); m_mainDim = 25;
    if (!guest) {
        const QJsonObject tc = s.value(QStringLiteral("textColors")).toObject();
        for (const QString &area : textColorAreas()) {
            const QString v = tc.value(area).toString();
            if (isMovingStyle(v) || (v.startsWith(QLatin1Char('#')) && QColor::isValidColorName(v))) m_textColors.insert(area, v);
        }
        m_mainDim = qBound(0, s.value(QStringLiteral("mainDim")).toInt(25), 60);
    }
    m_appsTileSize = guest ? 1 : qBound(1, s.value(QStringLiteral("appsTileSize")).toInt(1), 3);
    m_gamesTileSize = guest ? 1 : qBound(1, s.value(QStringLiteral("gamesTileSize")).toInt(1), 3);
    m_recompsTileSize = guest ? 1 : qBound(1, s.value(QStringLiteral("recompsTileSize")).toInt(1), 3);
    emit tileSizeChanged();
    if (!guest) {   // the person's own pictures behind the apps grid (a guest keeps none)
        static const QRegularExpression okId(QStringLiteral("^bg[0-9]{6,20}$"));
        for (const QJsonValue &v : s.value(QStringLiteral("appsBackgrounds")).toArray()) {
            const QJsonObject o = v.toObject();
            const QString id = o.value(QStringLiteral("id")).toString();
            if (m_appsBgs.size() < kMaxAppsBackgrounds && okId.match(id).hasMatch() && QFile::exists(appsBgDir() + QLatin1Char('/') + id + QStringLiteral(".jpg")))
                m_appsBgs.append({id, qBound(0.0, o.value(QStringLiteral("luma")).toDouble(0.5), 1.0)});
        }
        const QString chosen = s.value(QStringLiteral("appsBackground")).toString();
        for (const AppsBg &b : std::as_const(m_appsBgs)) if (b.id == chosen) m_appsBg = chosen;
        m_appsDim = qBound(0, s.value(QStringLiteral("appsDim")).toInt(25), 60);
        const QString gchosen = s.value(QStringLiteral("gamesBackground")).toString();
        for (const AppsBg &b : std::as_const(m_appsBgs)) if (b.id == gchosen) m_gamesBg = gchosen;
        m_gamesDim = qBound(0, s.value(QStringLiteral("gamesDim")).toInt(25), 60);
        const QString rchosen = s.value(QStringLiteral("recompsBackground")).toString();
        for (const AppsBg &b : std::as_const(m_appsBgs)) if (b.id == rchosen) m_recompsBg = rchosen;
        m_recompsDim = qBound(0, s.value(QStringLiteral("recompsDim")).toInt(25), 60);
        const QString mb = s.value(QStringLiteral("mainBackground")).toString();
        if (validMainBackground(mb)) m_mainBg = mb;
    }
    emit appsBackgroundChanged();
    enforceLook();           // a profile that arrives with colours that would not show (an old file, an edited one) is put right here
    loadGameLaunch();
    loadGameActivity();
    loadEmulators();
    loadPrograms();                                  // (before the layout: the page must know its programs, or it would drop their places)
    m_appsScheme = guest ? QJsonObject{} : s.value(QStringLiteral("appsScheme")).toObject();
    m_gamesScheme = guest ? QJsonObject{} : s.value(QStringLiteral("gamesScheme")).toObject();
    // a saved scheme is what the person chose to keep: it wins over whatever the last session left behind
    m_appsLayout.fromJson(guest ? QJsonObject{} : (m_appsScheme.isEmpty() ? s.value(QStringLiteral("appsLayout")).toObject() : m_appsScheme));   // where the apps and folders are (a guest keeps the default)
    m_gamesLayout.fromJson(guest ? QJsonObject{} : (m_gamesScheme.isEmpty() ? s.value(QStringLiteral("gamesLayout")).toObject() : m_gamesScheme));   // where the games and game folders are (a guest keeps the default)
    {
        static const char *const keys[2] = {"recompsLibrary", "recompsInstalled"};
        for (int i = 0; i < 2; ++i) {
            m_recompSchemes[i] = guest ? QJsonObject{} : s.value(QString::fromLatin1(keys[i]) + QStringLiteral("Scheme")).toObject();
            m_recompLayouts[i].fromJson(guest ? QJsonObject{} : (m_recompSchemes[i].isEmpty() ? s.value(QString::fromLatin1(keys[i]) + QStringLiteral("Layout")).toObject() : m_recompSchemes[i]));
        }
    }
    m_netAllowed.clear();
    if (!guest) {
        const QJsonObject net = s.value(QStringLiteral("appsNet")).toObject();
        for (auto it = net.constBegin(); it != net.constEnd(); ++it) if (it.value().toBool()) m_netAllowed.insert(it.key());
    }
#ifdef HOPTUNES_NET_APPS
    m_dock.stop();
    m_kick.close();
    m_kick.setListsJson(guest ? QJsonObject{} : s.value(QStringLiteral("kick")).toObject());
    m_da.close();
    m_da.setListsJson(guest ? QJsonObject{} : s.value(QStringLiteral("deviantart")).toObject());
    m_archive.close();
    m_archive.setListsJson(guest ? QJsonObject{} : s.value(QStringLiteral("archive")).toObject());
    m_lunduke.close();
    m_reader.stop();
    m_lunduke.setListsJson(guest ? QJsonObject{} : s.value(QStringLiteral("lunduke")).toObject());
    m_recomps.close();
    m_recomps.setDataDir(guest ? QString() : m_store.dirFor(m_profileId) + QStringLiteral("/recomps"));   // the list of recomps and the covers: this computer only
    m_recomps.setListsJson(guest ? QJsonObject{} : s.value(QStringLiteral("recomps")).toObject());       // the person's own list: part of the profile
    m_recomps.setInstallRoot(guest ? QString() : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/recomps"));   // installed recomps: this computer, shared by the profiles, never in an export
    m_offline.setProfileId(guest ? QStringLiteral("guest") : m_profileId);
    m_offline.fromJson(guest ? QJsonObject{} : s.value(QStringLiteral("offline")).toObject());
    m_downloads.setEnabled(!guest);
    m_downloads.reload();
    m_appNet.setAllowed(QStringLiteral("kick"), m_netAllowed.contains(QStringLiteral("kick")));
    m_appNet.setAllowed(QStringLiteral("deviantart"), m_netAllowed.contains(QStringLiteral("deviantart")));
    m_appNet.setAllowed(QStringLiteral("archive"), m_netAllowed.contains(QStringLiteral("archive")));
    m_appNet.setAllowed(QStringLiteral("lunduke"), m_netAllowed.contains(QStringLiteral("lunduke")));
    m_appNet.setAllowed(QStringLiteral("recomps"), m_netAllowed.contains(QStringLiteral("recomps")));
    m_gridDb.close();
    m_appNet.setAllowed(QStringLiteral("steamgriddb"), m_netAllowed.contains(QStringLiteral("steamgriddb")));
    m_appNet.setAllowed(QStringLiteral("ai"), m_netAllowed.contains(QStringLiteral("ai")));
    m_appNet.setAllowed(QStringLiteral("cores"), m_netAllowed.contains(QStringLiteral("cores")));
    m_appNet.setAllowed(QStringLiteral("updates"), m_netAllowed.contains(QStringLiteral("updates")));
    m_notesy.setProfileDir(guest ? QString() : m_store.dirFor(m_profileId));    // her chat and folders: this computer only
#endif
    {   // the person's own SteamGridDB key (a file of its own in the profile; a guest has none)
        QString key;
        if (!guest) { QFile kf(gridDbKeyFile()); if (kf.open(QIODevice::ReadOnly)) key = QString::fromUtf8(kf.read(300)).trimmed(); }
#ifdef HOPTUNES_NET_APPS
        m_gridDb.setKey(key);
        m_gridDbHasKey = m_gridDb.hasKey();
#else
        m_gridDbHasKey = plausibleGridDbKey(key);
#endif
    }
    emit gridDbKeyChanged();
    emit appNetChanged();
    m_videoOrientation = s.value(QStringLiteral("videoOrientation")).toString();
    if (m_videoOrientation != QLatin1String("portrait") && m_videoOrientation != QLatin1String("landscape")) m_videoOrientation = QStringLiteral("auto");
    m_navStyle = s.value(QStringLiteral("navStyle")).toString() == QLatin1String("drawer") ? QStringLiteral("drawer") : QStringLiteral("bar");
    m_statusNote = s.value(QStringLiteral("statusNote")).toString().left(300);
    m_videoVolume = qBound(0, s.value(QStringLiteral("videoVolume")).toInt(100), 150);
    m_videoChat = s.value(QStringLiteral("videoChat")).toBool(false);
    m_videoChatLook = s.value(QStringLiteral("videoChatLook")).toString() == QLatin1String("lively") ? QStringLiteral("lively") : QStringLiteral("clean");
    m_loadingSettings = false;
    emit videoChatChanged();
    emit videoOrientationChanged();
    emit navStyleChanged();
    emit statusNoteChanged();
    emit videoVolumeChanged();
    emit videoCategoryChanged();
    m_videoComments = [&] { const QString m = s.value(QStringLiteral("videoComments")).toString();
                            return m == QLatin1String("mine") || m == QLatin1String("populated") ? m : QStringLiteral("off"); }();
    emit videoCommentsChanged();
    emit videoViewStyleChanged();
    emit gamesShelfModeChanged();
    emit appearanceChanged();
    const QString dbPath = guest ? QStringLiteral(":memory:") : m_store.dirFor(id) + QStringLiteral("/profile.sqlite");
    if (!m_db.open(dbPath) && !guest) {
        // Damaged: keep it aside for recovery and start this profile's lists afresh,
        // rather than running without playlists and play counts at all.
        qWarning("hop-tunes: profile database unreadable (%s); set aside, starting a new one", qPrintable(m_db.lastError()));
        m_db.close();   // Windows will not rename a file that is still open
        setAside(dbPath);
        if (!m_db.open(dbPath)) qWarning("hop-tunes: cannot open profile database: %s", qPrintable(m_db.lastError()));
    }
    m_stats = m_db.allStats();
    m_albumOverrides = m_db.albumOverrides();
    m_played = m_db.playedItems();
    m_videoThumbOverrides = m_db.videoThumbOverrides();
    m_videoMeta.clear();
    const QHash<QString, QString> metas = m_db.videoMetas();
    for (auto it = metas.cbegin(); it != metas.cend(); ++it) {
        const QJsonDocument doc = QJsonDocument::fromJson(it.value().toUtf8());
        if (doc.isObject()) m_videoMeta.insert(it.key(), doc.object());
    }
    m_gameCovers = m_db.gameCoverOverrides();
    m_gameMeta.clear();
    const QHash<QString, QString> gmetas = m_db.gameMetas();
    for (auto it = gmetas.cbegin(); it != gmetas.cend(); ++it) {
        const QJsonDocument doc = QJsonDocument::fromJson(it.value().toUtf8());
        if (doc.isObject()) m_gameMeta.insert(it.key(), doc.object());
    }
    m_mediaNotes.clear();
    const QHash<QString, QString> mnotes = m_db.mediaNotes();
    for (auto it = mnotes.cbegin(); it != mnotes.cend(); ++it) {
        const QJsonDocument doc = QJsonDocument::fromJson(it.value().toUtf8());
        if (doc.isObject()) m_mediaNotes.insert(it.key(), doc.object());
    }
    m_songOrder = m_db.songOrder();
    m_search.clear();
    m_djSeed.clear();
    m_selPlaylist = QStringLiteral("auto:hearted");
    emit searchChanged();
    emit djChanged();
    emit playlistsChanged();
    emit statsChanged();
    emit profileChanged();
    emit foldersChanged();
    reload();
    rescan();
    if (!m_pendingOpen.isEmpty()) { const QStringList p = m_pendingOpen; m_pendingOpen.clear(); openFiles(p); }
}

void App::leaveProfile()
{
    if (!profileReady()) return;
    saveProfileSettings();
    m_listen = {};                // plays are counted as they happen; leaving is not a skip
    flushResume();
    if (m_book.isOpen()) closeBook(0.0);
    m_player.setQueue({}, 0);
    m_listen = {};
    m_scanner.cancel();
    m_videoScanner.cancel();
    for (auto &sec : m_sec) sec->scanner.cancel();
    m_gameScanner.cancel();
    m_videoPlayerOpen = false;
    m_db.close();
    m_stats.clear();
    m_albumOverrides.clear();
    m_played.clear();
    m_videoThumbOverrides.clear();
    m_videoMeta.clear();
    m_gameCovers.clear();
    m_gameMeta.clear();
    m_mediaNotes.clear();
    m_detailPath.clear();
    m_songOrder.clear();
    m_search.clear();
    m_selPlaylist.clear();
    m_djSeed.clear();
    m_profileId.clear();
    m_guest = false;
    m_theme = QStringLiteral("dark");
    m_reduceMotion = false;
    m_gamesPauseMusic = true;
    m_notesyOn = false;
    m_notesyChat = false;
    m_notesyRate = 1;
    m_voiceOn = false;
    m_voiceWake = QStringLiteral("computer");
    m_voiceAliases.clear();
    m_voiceDevice.clear();
    m_voiceCaption.clear(); m_voiceHeard.clear();
    emit voiceChanged();
    updateVoiceListening();
    emit notesyEnabledChanged();
    emit notesyInChatChanged();
    m_nowPlaying = {};
    m_albumFall.setPaused(true);
    m_pinball.setPaused(true);
    emit gameSettingsChanged();
    m_videoViewStyle = QStringLiteral("window");
    m_gamesShelfMode = QStringLiteral("covers");
    m_recompsShelfMode = QStringLiteral("covers");
    m_androidGamesOn = false;
    m_blurHidden = false;
    m_androidGames.clear();
    m_appsEnabled = false;
    emit appsEnabledChanged();
    m_netAllowed.clear();
#ifdef HOPTUNES_NET_APPS
    m_dock.stop();
    m_kick.close();
    m_appNet.setAllowed(QStringLiteral("kick"), false);
    m_kick.setListsJson(QJsonObject{});
    m_da.close();
    m_appNet.setAllowed(QStringLiteral("deviantart"), false);
    m_da.setListsJson(QJsonObject{});
    m_archive.close();
    m_appNet.setAllowed(QStringLiteral("archive"), false);
    m_archive.setListsJson(QJsonObject{});
    m_lunduke.close();
    m_reader.stop();
    m_appNet.setAllowed(QStringLiteral("lunduke"), false);
    m_lunduke.setListsJson(QJsonObject{});
    m_recomps.close();
    m_appNet.setAllowed(QStringLiteral("recomps"), false);
    m_recomps.setDataDir(QString());
    m_recomps.setInstallRoot(QString());
    m_recomps.setListsJson(QJsonObject{});
    m_gridDb.close();
    m_gridDb.setKey(QString());
    m_appNet.setAllowed(QStringLiteral("steamgriddb"), false);
    m_appNet.setAllowed(QStringLiteral("ai"), false);
    m_appNet.setAllowed(QStringLiteral("cores"), false);
    m_cores.cancel();
    m_updates.cancel();
    m_appNet.setAllowed(QStringLiteral("updates"), false);
    m_notesy.unload();
#endif
    m_gridDbHasKey = false;
    emit gridDbKeyChanged();
    emit appNetChanged();
    m_videoOrientation = QStringLiteral("auto");
    m_navStyle = QStringLiteral("bar");
    m_statusNote.clear();
    m_videoChat = false;
    m_videoChatLook = QStringLiteral("clean");
    emit videoChatChanged();
    emit videoOrientationChanged();
    emit navStyleChanged();
    emit statusNoteChanged();
    m_videoVolume = 100;
    m_videoChat = false;
    m_videoChatLook = QStringLiteral("clean");
    emit videoChatChanged();
    emit videoVolumeChanged();
    m_videoComments = QStringLiteral("off");
    emit videoCommentsChanged();
    emit videoViewStyleChanged();
    emit gamesShelfModeChanged();
    emit androidGamesChanged();
    emit appearanceChanged();
    m_folders.clear();
    m_videoFolders.clear();
    m_videoFoldersOwn = false;
    m_albumNames.clear();
    resetSlots();
    m_artistMerges.clear();
    m_albumMoves.clear();
    m_songMoves.clear();
    m_qpShow.clear();
    m_videoCatFolders.clear();
    m_videoCategory = QStringLiteral("movies");
    for (auto &sec : m_sec) { sec->scanner.cancel(); sec->folders.clear(); }
    m_gameScanner.cancel();
    m_gameFolders.clear();
    m_gameFolderKinds.clear();
    m_gameCovers.clear();
    m_gameMeta.clear();
    m_gameLaunch.clear();
    m_emulators.clear();
    m_programs.clear();                               // (no signal: the page is not shown, and the next profile's load announces its own)
    reload();
    emit foldersChanged();
    emit sectionFoldersChanged();
    emit profileChanged();
}

QString App::saveScheme(const QString &which)
{
    if (which != QLatin1String("apps") && which != QLatin1String("games") && which != QLatin1String("recompsLibrary") && which != QLatin1String("recompsInstalled")) return QStringLiteral("unknown page");
    if (m_profileId.isEmpty()) return QStringLiteral("a guest keeps nothing: open a profile to save a scheme");
    if (which == QLatin1String("recompsLibrary") || which == QLatin1String("recompsInstalled")) {
        const int i = which == QLatin1String("recompsInstalled") ? 1 : 0;
        m_recompSchemes[i] = m_recompLayouts[i].toJson();
        saveProfileSettings();
        return {};
    }
    (which == QLatin1String("apps") ? m_appsScheme : m_gamesScheme) = (which == QLatin1String("apps") ? m_appsLayout : m_gamesLayout).toJson();
    saveProfileSettings();
    return {};
}

void App::saveProfileSettings()
{
    if (m_profileId.isEmpty()) return;   // guest mode keeps nothing
    QJsonObject s = m_store.settings(m_profileId);
    s.insert(QStringLiteral("folders"), QJsonArray::fromStringList(m_folders));
    if (m_videoFoldersOwn) s.insert(QStringLiteral("videoFolders"), QJsonArray::fromStringList(m_videoFolders));
    QJsonObject merges, moves;
    for (auto it = m_artistMerges.constBegin(); it != m_artistMerges.constEnd(); ++it) merges.insert(it.key(), it.value());
    for (auto it = m_albumMoves.constBegin(); it != m_albumMoves.constEnd(); ++it) moves.insert(it.key(), it.value());
    s.insert(QStringLiteral("artistMerges"), merges);
    s.insert(QStringLiteral("albumMoves"), moves);
    QJsonObject songMoves;
    for (auto it = m_songMoves.constBegin(); it != m_songMoves.constEnd(); ++it) songMoves.insert(it.key(), it.value());
    s.insert(QStringLiteral("songMoves"), songMoves);
    QJsonObject qpOff;
    for (auto it = m_qpShow.constBegin(); it != m_qpShow.constEnd(); ++it) if (!it.value()) qpOff.insert(it.key(), false);
    if (qpOff.isEmpty()) s.remove(QStringLiteral("quickplayShow")); else s.insert(QStringLiteral("quickplayShow"), qpOff);
    QJsonObject an;
    for (auto it = m_albumNames.constBegin(); it != m_albumNames.constEnd(); ++it) an.insert(it.key(), it.value());
    s.insert(QStringLiteral("pictureAlbumNames"), an);
    QJsonObject cats;
    for (auto it = m_videoCatFolders.constBegin(); it != m_videoCatFolders.constEnd(); ++it)
        if (!it.value().isEmpty()) cats.insert(it.key(), QJsonArray::fromStringList(it.value()));
    s.insert(QStringLiteral("videoCategoryFolders"), cats);
    for (const auto &sec : m_sec)
        s.insert(sectionKey(sec->kind) + QStringLiteral("Folders"), QJsonArray::fromStringList(sec->folders));
    s.insert(QStringLiteral("gamesFolders"), QJsonArray::fromStringList(m_gameFolders));
    { QJsonObject kinds; for (auto it = m_gameFolderKinds.cbegin(); it != m_gameFolderKinds.cend(); ++it) kinds.insert(it.key(), it.value()); s.insert(QStringLiteral("gamesFolderKinds"), kinds); }
    s.insert(QStringLiteral("volume"), m_player.volume());
    s.insert(QStringLiteral("crossfadeMs"), m_player.crossfadeMs());
    s.insert(QStringLiteral("replayGain"), m_player.replayGainMode());
    s.insert(QStringLiteral("replayGainPreamp"), m_player.replayGainPreamp());
    s.insert(QStringLiteral("repeat"), m_player.repeatMode());
    s.insert(QStringLiteral("shuffle"), m_player.shuffle());
    s.insert(QStringLiteral("theme"), m_theme);
    s.insert(QStringLiteral("reduceMotion"), m_reduceMotion);
    s.insert(QStringLiteral("gamesPauseMusic"), m_gamesPauseMusic);
    s.insert(QStringLiteral("controllerNav"), m_padNav.enabled());
    s.insert(QStringLiteral("keyboardMode"), m_keyboard.mode());
    s.insert(QStringLiteral("bigPictureStart"), m_bigPictureStart);
    { QJsonObject b; for (auto it = m_builtinCore.cbegin(); it != m_builtinCore.cend(); ++it) b.insert(it.key(), it.value()); s.insert(QStringLiteral("builtinCores"), b); }
    s.insert(QStringLiteral("notesyOn"), m_notesyOn);
    s.insert(QStringLiteral("notesyChat"), m_notesyChat);
    s.insert(QStringLiteral("notesyRate"), m_notesyRate);
    s.insert(QStringLiteral("voiceOn"), m_voiceOn);
    s.insert(QStringLiteral("voiceWake"), m_voiceWake);
    s.insert(QStringLiteral("voiceDevice"), m_voiceDevice);
    { QJsonArray al; for (const VoiceCommands::Alias &a : std::as_const(m_voiceAliases)) al.append(QJsonObject{{QStringLiteral("from"), a.from}, {QStringLiteral("to"), a.to}, {QStringLiteral("group"), a.group}}); s.insert(QStringLiteral("voiceAliases"), al); }
    s.insert(QStringLiteral("nowPlaying"), m_nowPlaying);
    s.insert(QStringLiteral("videoViewStyle"), m_videoViewStyle);
    s.insert(QStringLiteral("gamesShelfMode"), m_gamesShelfMode);
    s.insert(QStringLiteral("recompsShelfMode"), m_recompsShelfMode);
    s.insert(QStringLiteral("recompsBackground"), m_recompsBg);
    s.insert(QStringLiteral("recompsDim"), m_recompsDim);
    s.insert(QStringLiteral("recompsTileSize"), m_recompsTileSize);
    s.insert(QStringLiteral("recompsLibraryLayout"), m_recompLayouts[0].toJson());
    s.insert(QStringLiteral("recompsInstalledLayout"), m_recompLayouts[1].toJson());
    if (!m_recompSchemes[0].isEmpty()) s.insert(QStringLiteral("recompsLibraryScheme"), m_recompSchemes[0]);
    if (!m_recompSchemes[1].isEmpty()) s.insert(QStringLiteral("recompsInstalledScheme"), m_recompSchemes[1]);
    s.insert(QStringLiteral("androidGames"), m_androidGamesOn);
    s.insert(QStringLiteral("blurHiddenProfiles"), m_blurHidden);
    s.insert(QStringLiteral("appsEnabled"), m_appsEnabled);
    s.insert(QStringLiteral("appHints"), m_appHints);
    s.insert(QStringLiteral("appsBackground"), m_appsBg);
    s.insert(QStringLiteral("appsDim"), m_appsDim);
    s.insert(QStringLiteral("gamesBackground"), m_gamesBg);
    s.insert(QStringLiteral("gamesDim"), m_gamesDim);
    {
        QJsonObject tc;
        for (auto it = m_textColors.cbegin(); it != m_textColors.cend(); ++it) tc.insert(it.key(), it.value().toString());
        s.insert(QStringLiteral("textColors"), tc);
        s.insert(QStringLiteral("mainBackground"), m_mainBg);
        s.insert(QStringLiteral("mainDim"), m_mainDim);
    }
    s.insert(QStringLiteral("appsTileSize"), m_appsTileSize);
    s.insert(QStringLiteral("gamesTileSize"), m_gamesTileSize);
    s.insert(QStringLiteral("appsLayout"), m_appsLayout.toJson());
    s.insert(QStringLiteral("gamesLayout"), m_gamesLayout.toJson());
    if (!m_appsScheme.isEmpty()) s.insert(QStringLiteral("appsScheme"), m_appsScheme);
    if (!m_gamesScheme.isEmpty()) s.insert(QStringLiteral("gamesScheme"), m_gamesScheme);
    {
        QJsonArray bgs;
        for (const AppsBg &b : std::as_const(m_appsBgs)) bgs.append(QJsonObject{{QStringLiteral("id"), b.id}, {QStringLiteral("luma"), b.luma}});
        s.insert(QStringLiteral("appsBackgrounds"), bgs);
    }
    {
        QJsonObject net;
        for (const QString &a : m_netAllowed) net.insert(a, true);
        s.insert(QStringLiteral("appsNet"), net);
#ifdef HOPTUNES_NET_APPS
        s.insert(QStringLiteral("kick"), m_kick.listsJson());
        s.insert(QStringLiteral("deviantart"), m_da.listsJson());
        s.insert(QStringLiteral("archive"), m_archive.listsJson());
        s.insert(QStringLiteral("lunduke"), m_lunduke.listsJson());
        s.insert(QStringLiteral("recomps"), m_recomps.listsJson());
        s.insert(QStringLiteral("offline"), m_offline.toJson());
#endif
    }
    s.insert(QStringLiteral("videoOrientation"), m_videoOrientation);
    s.insert(QStringLiteral("navStyle"), m_navStyle);
    s.insert(QStringLiteral("statusNote"), m_statusNote);
    s.insert(QStringLiteral("videoVolume"), m_videoVolume);
    s.insert(QStringLiteral("videoChat"), m_videoChat);
    s.insert(QStringLiteral("videoChatLook"), m_videoChatLook);
    s.insert(QStringLiteral("videoComments"), m_videoComments);
    m_store.saveSettings(m_profileId, s);
}

QString App::renameProfile(const QString &name)
{
    if (m_profileId.isEmpty()) return QStringLiteral("no profile open");
    if (!ProfileStore::isValidName(name)) return QStringLiteral("give the profile a name (up to 40 characters)");
    for (const Profile &p : m_store.profiles())
        if (p.id != m_profileId && p.name.compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            return QStringLiteral("there is already a profile with that name");
    if (!m_store.rename(m_profileId, name)) return m_store.lastError();
    emit profileChanged();
    emit profilesChanged();
    return {};
}

QString App::setProfileAccent(const QString &accent)
{
    if (m_profileId.isEmpty() || !m_store.setAccent(m_profileId, accent)) return QStringLiteral("could not change the colour");
    emit profileChanged();
    emit profilesChanged();
    return {};
}

QString App::setProfilePin(const QString &currentPin, const QString &newPin)
{
    if (m_profileId.isEmpty()) return QStringLiteral("no profile open");
    if (profileNeedsPin(m_profileId) && !m_store.checkPin(m_profileId, currentPin)) return QStringLiteral("current PIN is wrong");
    if (!newPin.isEmpty() && !ProfileStore::isValidPin(newPin)) return QStringLiteral("a PIN is 4 to 8 digits");
    if (!m_store.setPin(m_profileId, newPin)) return m_store.lastError();
    emit profileChanged();
    emit profilesChanged();
    return {};
}

QString App::setProfileAvatar(const QUrl &image)
{
    if (m_profileId.isEmpty()) return QStringLiteral("no profile open");
    if (image.isEmpty()) {
        m_store.setHasAvatar(m_profileId, false);
    } else {
        QImage img(image.isLocalFile() ? image.toLocalFile() : image.toString());
        if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
        const int side = qMin(img.width(), img.height());
        img = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side)
                 .scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (!img.save(m_store.avatarPath(m_profileId), "PNG")) return QStringLiteral("could not save the picture");
        QFile::setPermissions(m_store.avatarPath(m_profileId), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        m_store.setHasAvatar(m_profileId, true);
    }
    emit profileChanged();
    emit profilesChanged();
    return {};
}

QString App::removeProfile()
{
    if (m_profileId.isEmpty()) return QStringLiteral("no profile open");
    const QString id = m_profileId;
    m_listen = {};
    m_player.setQueue({}, 0);
    m_listen = {};
    m_scanner.cancel();
    m_videoScanner.cancel();
    m_gameScanner.cancel();
    m_videoPlayerOpen = false;
    m_db.close();
    m_stats.clear();
    m_profileId.clear();          // nothing is written back for a profile being removed
    m_folders.clear();
    m_videoFolders.clear();
    m_videoFoldersOwn = false;
    m_albumNames.clear();
    resetSlots();
    m_artistMerges.clear();
    m_albumMoves.clear();
    m_songMoves.clear();
    m_qpShow.clear();
    m_videoCatFolders.clear();
    m_videoCategory = QStringLiteral("movies");
    for (auto &sec : m_sec) sec->folders.clear();
    reload();
    emit foldersChanged();
    emit sectionFoldersChanged();
    const bool ok = m_store.remove(id);
    emit profilesChanged();
    emit profileChanged();
    return ok ? QString() : m_store.lastError();
}

// ---- eject / export / import ------------------------------------------------------------------

namespace {
QString fileTarget(const QUrl &u) { return u.isLocalFile() ? u.toLocalFile() : u.toString(); }
}

QString App::suggestedExportName() const
{
    QString n = m_store.find(m_profileId) ? m_store.find(m_profileId)->name : QStringLiteral("profile");
    n.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]+")), QStringLiteral("-"));
    return QStringLiteral("hop-tunes-%1-%2.hoptunes.json").arg(n, QDate::currentDate().toString(Qt::ISODate));
}

QVariantMap App::exportProfileTo(const QUrl &file)
{
    auto bad = [](const QString &why) { return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), why}}; };
    const Profile *p = m_store.find(m_profileId);
    if (!p || !m_db.isOpen()) return bad(QStringLiteral("open a profile first (a guest keeps nothing to save)"));
    if (file.isEmpty()) return bad(QStringLiteral("choose where to save the file"));
    m_exportVerifiedFor.clear();
    saveProfileSettings();

    ProfileArchive a;
    a.name = p->name;
    a.accent = p->accent;
    a.appVersion = QCoreApplication::applicationVersion();
    a.exportedAt = QDateTime::currentMSecsSinceEpoch();
    if (p->hasAvatar) {
        QFile av(m_store.avatarPath(p->id));
        if (av.open(QIODevice::ReadOnly)) a.avatarPng = av.readAll();
    }
    a.settings = m_store.settings(p->id);
    a.data = m_db.exportData();
    return saveArchiveVerified(a, file, p->id);
}

QVariantMap App::saveArchiveVerified(const ProfileArchive &a, const QUrl &file, const QString &profileId)
{
    auto bad = [](const QString &why) { return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), why}}; };
    const QByteArray bytes = a.toBytes();
    const QString target = fileTarget(file);
    {
        QFile out(target);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return bad(QStringLiteral("could not write there: %1").arg(out.errorString()));
        if (out.write(bytes) != bytes.size() || !out.flush()) return bad(QStringLiteral("the file could not be written completely"));
    }
    // Read it back and check it, so "saved" means saved.
    QFile in(target);
    if (!in.open(QIODevice::ReadOnly)) return bad(QStringLiteral("the file was written but cannot be read back"));
    const QByteArray back = in.readAll();
    ProfileArchive check;
    QString err;
    if (back != bytes || !ProfileArchive::parse(back, &check, &err))
        return bad(QStringLiteral("the saved file did not check out. nothing was removed"));
    m_exportVerifiedFor = profileId;
    const QString where = file.isLocalFile() ? QFileInfo(target).absoluteFilePath() : QFileInfo(file.path()).fileName();
    return {{QStringLiteral("ok"), true}, {QStringLiteral("error"), QString()}, {QStringLiteral("name"), a.name},
            {QStringLiteral("bytes"), qint64(bytes.size())}, {QStringLiteral("where"), where}};
}

QVariantMap App::exportProfileById(const QString &id, const QString &pin, const QUrl &file)
{
    auto bad = [](const QString &why) { return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), why}}; };
    const Profile *p = m_store.find(id);
    if (!p) return bad(QStringLiteral("that profile no longer exists"));
    if (id == m_profileId) return exportProfileTo(file);                   // (it is the open one: the settings way)
    const QString denied = checkPinLocked(id, pin);
    if (!denied.isEmpty()) return bad(denied);
    if (file.isEmpty()) return bad(QStringLiteral("choose where to save the file"));
    m_exportVerifiedFor.clear();

    ProfileArchive a;
    a.name = p->name;
    a.accent = p->accent;
    a.appVersion = QCoreApplication::applicationVersion();
    a.exportedAt = QDateTime::currentMSecsSinceEpoch();
    if (p->hasAvatar) {
        QFile av(m_store.avatarPath(p->id));
        if (av.open(QIODevice::ReadOnly)) a.avatarPng = av.readAll();
    }
    a.settings = m_store.settings(p->id);
    {
        ProfileDb db;                                                       // (nothing is open here, so the profile's own database is free to read)
        if (!db.open(m_store.dirFor(id) + QStringLiteral("/profile.sqlite"))) return bad(QStringLiteral("could not read the profile's data: %1").arg(db.lastError()));
        a.data = db.exportData();
    }
    return saveArchiveVerified(a, file, p->id);
}

QString App::ejectProfileById(const QString &id, const QString &pin, bool haveTheFile)
{
    if (id == m_profileId) return ejectProfile(haveTheFile);
    if (!m_store.find(id)) return QStringLiteral("that profile no longer exists");
    if (!haveTheFile) return QStringLiteral("confirm that you have the file first");
    if (m_exportVerifiedFor != id) return QStringLiteral("save the profile to a file first");
    const QString denied = checkPinLocked(id, pin);                          // (asked again: the file alone does not remove a secured profile)
    if (!denied.isEmpty()) return denied;
    m_exportVerifiedFor.clear();
    const bool ok = m_store.remove(id);
    emit profilesChanged();
    return ok ? QString() : m_store.lastError();
}

QString App::ejectProfile(bool haveTheFile)
{
    if (m_profileId.isEmpty()) return QStringLiteral("no profile open");
    if (!haveTheFile) return QStringLiteral("confirm that you have the file first");
    if (m_exportVerifiedFor != m_profileId) return QStringLiteral("save the profile to a file first");
    m_exportVerifiedFor.clear();
    return removeProfile();
}

QVariantMap App::inspectProfileFile(const QUrl &file)
{
    auto bad = [](const QString &why) { return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), why}}; };
    QFile in(fileTarget(file));
    if (!in.open(QIODevice::ReadOnly)) return bad(QStringLiteral("could not open that file"));
    if (in.size() > ProfileArchive::kMaxFileBytes) return bad(QStringLiteral("that file is too big to be a hop-tunes profile"));
    ProfileArchive a;
    QString err;
    if (!ProfileArchive::parse(in.readAll(), &a, &err)) return bad(err);
    // Prove the data would import before offering to: try it on a throwaway in-memory database.
    ProfileDb probe;
    if (!probe.open(QStringLiteral(":memory:")) || !probe.importData(a.data, &err)) return bad(err);
    QStringList folders = a.folders(), missing;
    for (const QString &f : folders) if (!QFileInfo(f).isDir()) missing << f;
    QString suggested = a.name;
    for (int n = 2;; ++n) {
        bool taken = false;
        for (const Profile &pr : m_store.profiles()) taken = taken || pr.name.compare(suggested, Qt::CaseInsensitive) == 0;
        if (!taken) break;
        suggested = QStringLiteral("%1 (%2)").arg(a.name).arg(n);
    }
    return {{QStringLiteral("ok"), true}, {QStringLiteral("error"), QString()}, {QStringLiteral("name"), a.name},
            {QStringLiteral("suggestedName"), suggested}, {QStringLiteral("accent"), a.accent},
            {QStringLiteral("playlists"), a.rowCount(QStringLiteral("playlist"))},
            {QStringLiteral("songsPlayed"), a.rowCount(QStringLiteral("stats"))},
            {QStringLiteral("history"), a.rowCount(QStringLiteral("history"))},
            {QStringLiteral("pins"), a.rowCount(QStringLiteral("pin"))},
            {QStringLiteral("folders"), folders}, {QStringLiteral("missing"), missing},
            {QStringLiteral("exportedAt"), a.exportedAt}, {QStringLiteral("version"), a.appVersion}};
}

QString App::importProfile(const QUrl &file, const QString &name, const QString &pin)
{
    QFile in(fileTarget(file));
    if (!in.open(QIODevice::ReadOnly)) return QStringLiteral("could not open that file");
    ProfileArchive a;
    QString err;
    if (in.size() > ProfileArchive::kMaxFileBytes || !ProfileArchive::parse(in.readAll(), &a, &err)) return err.isEmpty() ? QStringLiteral("that file is too big") : err;
    const QString chosen = name.trimmed().isEmpty() ? a.name : name.trimmed();
    if (!ProfileStore::isValidName(chosen)) return QStringLiteral("give the profile a name (up to 40 characters)");
    for (const Profile &p : m_store.profiles())
        if (p.name.compare(chosen, Qt::CaseInsensitive) == 0) return QStringLiteral("there is already a profile with that name. pick another name, nothing was changed");
    if (!pin.isEmpty() && !ProfileStore::isValidPin(pin)) return QStringLiteral("a PIN is 4 to 8 digits");

    const QString id = m_store.create(chosen, a.accent, pin);
    if (id.isEmpty()) return m_store.lastError();
    auto undo = [&](const QString &why) { m_store.remove(id); emit profilesChanged(); return why; };

    {
        ProfileDb db;
        if (!db.open(m_store.dirFor(id) + QStringLiteral("/profile.sqlite")) || !db.importData(a.data, &err))
            return undo(err.isEmpty() ? db.lastError() : err);
    }
    if (!a.avatarPng.isEmpty()) {
        QFile av(m_store.avatarPath(id));
        if (av.open(QIODevice::WriteOnly) && av.write(a.avatarPng) == a.avatarPng.size()) {
            av.close();
            QFile::setPermissions(av.fileName(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            m_store.setHasAvatar(id, true);
        }
    }
    if (!m_store.saveSettings(id, a.settings)) return undo(m_store.lastError());
    emit profilesChanged();
    activate(id, false);
    return {};
}

// ---- Now playing: visualizer, games, high scores ------------------------------------------------

// The visualizer and the games are available when the player can tap the sound, the person has not switched them off and the
// last run did not end while the tap was on.
void App::updateAnalysisAvailable()
{
    const bool wanted = m_nowPlaying.value(QStringLiteral("settings")).toObject().value(QStringLiteral("visualizerGames")).toBool(true);
    const bool on = m_player.analysisAvailable() && wanted && !m_analysisSafeMode;
    m_audio.setAvailable(on);
    if (!on && m_audio.active()) m_audio.setActive(false);
    emit gameSettingsChanged();
}

QVariantMap App::gameSettings() const
{
    QVariantMap out{{QStringLiteral("vizStyle"), QStringLiteral("bars")}, {QStringLiteral("vizColor"), QStringLiteral("accent")},
                    {QStringLiteral("vizIntensity"), 1.0}, {QStringLiteral("vizBackdrop"), false}, {QStringLiteral("chat"), false},
                    {QStringLiteral("stage"), QStringLiteral("art")}, {QStringLiteral("game"), QStringLiteral("albumfall")},
                    {QStringLiteral("autoNowPlaying"), true}, {QStringLiteral("phoneViz"), false}, {QStringLiteral("visualizerGames"), true}, {QStringLiteral("textReactMusic"), false}};   // a controller is connected: starting a song opens Now playing
    const QJsonObject o = m_nowPlaying.value(QStringLiteral("settings")).toObject();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) if (out.contains(it.key())) out.insert(it.key(), it.value().toVariant());
    return out;
}

void App::setGameSetting(const QString &key, const QVariant &value)
{
    static const QSet<QString> known = {QStringLiteral("vizStyle"), QStringLiteral("vizColor"), QStringLiteral("vizIntensity"),
                                        QStringLiteral("vizBackdrop"), QStringLiteral("chat"), QStringLiteral("stage"), QStringLiteral("game"), QStringLiteral("autoNowPlaying"), QStringLiteral("phoneViz"), QStringLiteral("visualizerGames"), QStringLiteral("textReactMusic")};
    if (!known.contains(key)) return;
    QVariant v = value;
    if (key == QLatin1String("vizIntensity")) v = qBound(0.3, value.toDouble(), 2.0);
    else if (key == QLatin1String("vizBackdrop") || key == QLatin1String("chat") || key == QLatin1String("autoNowPlaying") || key == QLatin1String("phoneViz") || key == QLatin1String("visualizerGames") || key == QLatin1String("textReactMusic")) v = value.toBool();
    else {
        static const QHash<QString, QStringList> allowed = {{QStringLiteral("vizStyle"), {QStringLiteral("bars"), QStringLiteral("mirror"), QStringLiteral("rings")}},
            {QStringLiteral("vizColor"), {QStringLiteral("accent"), QStringLiteral("rainbow"), QStringLiteral("white")}},
            {QStringLiteral("stage"), {QStringLiteral("art"), QStringLiteral("visualizer"), QStringLiteral("albumfall"), QStringLiteral("pinball")}},
            {QStringLiteral("game"), {QStringLiteral("albumfall"), QStringLiteral("pinball")}}};
        if (!allowed.value(key).contains(value.toString())) return;
        v = value.toString();
    }
    QJsonObject o = m_nowPlaying.value(QStringLiteral("settings")).toObject();
    if (o.value(key).toVariant() == v) return;
    o.insert(key, QJsonValue::fromVariant(v));
    m_nowPlaying.insert(QStringLiteral("settings"), o);
    saveProfileSettings();
    if (key == QLatin1String("visualizerGames") && v.toBool() && m_analysisSafeMode) { m_analysisGuard.clear(); m_analysisSafeMode = false; }
    updateAnalysisAvailable();
}

QVariantList App::gameScores(const QString &game) const
{
    QVariantList out;
    for (const QJsonValue &v : m_nowPlaying.value(QStringLiteral("scores")).toObject().value(game).toArray()) out.append(v.toObject().toVariantMap());
    return out;
}

int App::submitScore(const QString &game, int score, int lines)
{
    if (m_guest || score <= 0 || game.isEmpty() || game.size() > 30) return 0;
    QJsonObject all = m_nowPlaying.value(QStringLiteral("scores")).toObject();
    QJsonArray list = all.value(game).toArray();
    QVector<QJsonObject> rows;
    for (const QJsonValue &v : list) rows.append(v.toObject());
    QJsonObject mine{{QStringLiteral("score"), score}, {QStringLiteral("lines"), lines}, {QStringLiteral("at"), double(QDateTime::currentMSecsSinceEpoch())}};
    rows.append(mine);
    std::stable_sort(rows.begin(), rows.end(), [](const QJsonObject &a, const QJsonObject &b) { return a.value(QStringLiteral("score")).toInt() > b.value(QStringLiteral("score")).toInt(); });
    int rank = 0;
    for (int i = 0; i < rows.size(); ++i) if (rows[i] == mine) { rank = i + 1; break; }
    if (rank == 0 || rank > 5) return 0;      // keeps the top five
    QJsonArray top;
    for (int i = 0; i < qMin(5, int(rows.size())); ++i) top.append(rows[i]);
    all.insert(game, top);
    m_nowPlaying.insert(QStringLiteral("scores"), all);
    saveProfileSettings();
    emit gameSettingsChanged();
    return rank;
}

// ---- fixing artist names ------------------------------------------------------------------------

ArtistMap App::artistMap() const
{
    ArtistMap map;
    for (auto it = m_artistMerges.constBegin(); it != m_artistMerges.constEnd(); ++it)
        map.merges.insert(it.key().toCaseFolded(), it.value());
    for (auto it = m_albumMoves.constBegin(); it != m_albumMoves.constEnd(); ++it)
        map.albumMoves.insert(it.key().toCaseFolded(), it.value());
    for (auto it = m_songMoves.constBegin(); it != m_songMoves.constEnd(); ++it)
        map.songMoves.insert(it.key(), it.value());
    return map;
}

void App::artistsChanged()
{
    saveProfileSettings();
    m_fullCollection.build(m_library, artistMap());
    m_mosaicArt.clear();
    for (const Album &a : m_fullCollection.albums())
        if (!a.art.isEmpty()) m_mosaicArt << QUrl::fromLocalFile(a.art).toString();
    applySearch();
    refreshQuickplay();
}

QStringList App::artistNames() const
{
    QStringList out;
    for (const Artist &a : m_fullCollection.artists()) out << a.name;
    return out;
}

bool App::artistExists(const QString &name) const
{
    for (const Artist &a : m_fullCollection.artists())
        if (a.name.compare(name.trimmed(), Qt::CaseInsensitive) == 0) return true;
    return false;
}

QString App::mergeArtist(const QString &from, const QString &into)
{
    const QString a = from.trimmed(), b = into.trimmed();
    if (a.isEmpty() || b.isEmpty()) return QStringLiteral("pick two artists");
    if (a.compare(b, Qt::CaseInsensitive) == 0) return QStringLiteral("that is the same artist");
    if (artistMap().resolve(b, QString()).compare(a, Qt::CaseInsensitive) == 0)   // b already ends up at a: a loop
        return QStringLiteral("%1 was already merged into %2. split that back first").arg(b, a);
    // key on the name as it is shown now, so it still matches after earlier merges
    m_artistMerges.insert(a, b);
    if (m_db.isOpen()) m_db.copyArtistRefs(a, b);
    artistsChanged();
    return {};
}

QString App::renameArtist(const QString &from, const QString &name)
{
    const QString a = from.trimmed(), n = name.simplified().left(80);
    if (n.isEmpty()) return QStringLiteral("type a name");
    if (n == a) return QStringLiteral("that is the name already");
    if (n.compare(a, Qt::CaseInsensitive) == 0) {   // only the capitals change: just show the new spelling
        m_artistMerges.insert(a, n);
        artistsChanged();
        return {};
    }
    return mergeArtist(a, n);   // a new name is a rename; an existing one takes this artist in
}

QString App::moveAlbumToArtist(const QString &albumRef, const QString &artist)
{
    const int cut = albumRef.indexOf(kRefSep);
    const QString to = artist.trimmed();
    if (cut <= 0 || to.isEmpty()) return QStringLiteral("pick an album and an artist");
    const QString fromArtist = albumRef.left(cut), title = albumRef.mid(cut + 1);
    if (fromArtist.compare(to, Qt::CaseInsensitive) == 0) return QStringLiteral("that album is already there");
    m_albumMoves.insert(albumRef, to);
    if (m_db.isOpen()) m_db.copyAlbumRefs(albumRef, to + kRefSep + title);
    artistsChanged();
    return {};
}

QString App::moveSongToArtist(const QString &path, const QString &artist)
{
    const QString to = artist.simplified().left(80);
    if (path.isEmpty() || to.isEmpty()) return QStringLiteral("pick a song and an artist");
    const Track *t = nullptr;
    for (const Track &x : m_library) if (x.path == path) { t = &x; break; }
    if (!t) return QStringLiteral("that song is not in the library");
    const QString own = t->albumArtist.isEmpty() ? t->displayArtist() : t->albumArtist;
    const QString shownNow = artistMap().resolve(m_songMoves.contains(path) ? m_songMoves.value(path) : own, t->displayAlbum());
    if (shownNow.compare(to, Qt::CaseInsensitive) == 0) return QStringLiteral("that song is already there");
    if (own.compare(to, Qt::CaseInsensitive) == 0) m_songMoves.remove(path);          // back to where the scan had it
    else m_songMoves.insert(path, to);
    artistsChanged();
    return {};
}

QString App::undoSongMove(const QString &path)
{
    if (m_songMoves.remove(path) == 0) return QStringLiteral("nothing to put back");
    artistsChanged();
    return {};
}

QVariantList App::mergedInto(const QString &artist) const
{
    QVariantList out;
    for (auto it = m_artistMerges.constBegin(); it != m_artistMerges.constEnd(); ++it)
        if (it.value().compare(artist, Qt::CaseInsensitive) == 0)
            out.append(QVariantMap{{QStringLiteral("from"), it.key()}, {QStringLiteral("album"), QString()}, {QStringLiteral("ref"), QString()}});
    for (auto it = m_albumMoves.constBegin(); it != m_albumMoves.constEnd(); ++it)
        if (it.value().compare(artist, Qt::CaseInsensitive) == 0) {
            const int cut = it.key().indexOf(kRefSep);
            out.append(QVariantMap{{QStringLiteral("from"), it.key().left(cut)}, {QStringLiteral("album"), it.key().mid(cut + 1)}, {QStringLiteral("ref"), it.key()}});
        }
    for (auto it = m_songMoves.constBegin(); it != m_songMoves.constEnd(); ++it)           // single songs dragged here
        if (it.value().compare(artist, Qt::CaseInsensitive) == 0) {
            QString title = QFileInfo(it.key()).completeBaseName(), from;
            for (const Track &x : m_library) if (x.path == it.key()) { title = x.displayTitle(); from = x.albumArtist.isEmpty() ? x.displayArtist() : x.albumArtist; break; }
            out.append(QVariantMap{{QStringLiteral("from"), from}, {QStringLiteral("album"), title}, {QStringLiteral("ref"), QString()}, {QStringLiteral("song"), it.key()}});
        }
    return out;
}

QString App::unmerge(const QString &from, const QString &albumRef)
{
    const bool had = albumRef.isEmpty() ? m_artistMerges.remove(from) > 0 : m_albumMoves.remove(albumRef) > 0;
    if (!had) return QStringLiteral("nothing to split back");
    artistsChanged();
    return {};
}

bool App::pictureInPictureSupported() const
{
#ifdef Q_OS_ANDROID
    return QJniObject::callStaticMethod<jboolean>("io/github/thestylewithin/hoptunes/HopActivity", "pipSupported", "()Z");
#else
    return false;
#endif
}

void App::setPictureInPictureAllowed(bool on, int w, int h)
{
#ifdef Q_OS_ANDROID
    QJniObject::callStaticMethod<void>("io/github/thestylewithin/hoptunes/HopActivity", "setPip", "(ZII)V", jboolean(on), jint(w), jint(h));
#else
    Q_UNUSED(on); Q_UNUSED(w); Q_UNUSED(h);
#endif
}

bool App::enterPictureInPicture()
{
#ifdef Q_OS_ANDROID
    return QJniObject::callStaticMethod<jboolean>("io/github/thestylewithin/hoptunes/HopActivity", "enterPipNow", "()Z");
#else
    return false;
#endif
}

#ifdef Q_OS_ANDROID
namespace {
App *g_pipApp = nullptr;
void jniPip(JNIEnv *, jclass, jboolean inPip)
{
    if (App *a = g_pipApp) QMetaObject::invokeMethod(a, [a, inPip] { a->setInPictureInPicture(inPip); }, Qt::QueuedConnection);
}
void jniPipToggle(JNIEnv *, jclass)
{
    if (App *a = g_pipApp) QMetaObject::invokeMethod(a, [a] { a->pipToggle(); }, Qt::QueuedConnection);
}
void jniPipClosed(JNIEnv *, jclass)
{
    if (App *a = g_pipApp) QMetaObject::invokeMethod(a, [a] { a->pipClosed(); }, Qt::QueuedConnection);
}
void jniLife(JNIEnv *env, jclass, jstring what)
{
    const char *c = env->GetStringUTFChars(what, nullptr);      // (written straight away, from this thread: a crash right after still leaves it)
    DiagLog::note(QString::fromUtf8(c));
    env->ReleaseStringUTFChars(what, c);
}
}
#endif

void App::registerPictureInPicture()
{
#ifdef Q_OS_ANDROID
    g_pipApp = this;
    QJniEnvironment env;
    const JNINativeMethod methods[] = {{"nativePip", "(Z)V", reinterpret_cast<void *>(jniPip)},
                                       {"nativePipClosed", "()V", reinterpret_cast<void *>(jniPipClosed)},
                                       {"nativePipToggle", "()V", reinterpret_cast<void *>(jniPipToggle)},
                                       {"nativeLife", "(Ljava/lang/String;)V", reinterpret_cast<void *>(jniLife)}};
    env.registerNativeMethods("io/github/thestylewithin/hoptunes/HopActivity", methods, 4);
#endif
}

void App::setInPictureInPicture(bool on)
{
    if (on == m_inPip) return;
    m_inPip = on;
    DiagLog::note(QStringLiteral("picture in picture: %1").arg(on ? QStringLiteral("on") : QStringLiteral("off")));
    emit inPictureInPictureChanged();
}

void App::pipToggle()
{
    DiagLog::note(QStringLiteral("picture in picture: play/pause pressed"));
    emit pictureInPictureToggle();
}

void App::diagNote(const QString &text) const { DiagLog::note(text); }

void App::setPictureInPicturePlaying(bool playing)
{
#ifdef Q_OS_ANDROID
    QJniObject::callStaticMethod<void>("io/github/thestylewithin/hoptunes/HopActivity", "setPipPlaying", "(Z)V", jboolean(playing));
#else
    Q_UNUSED(playing);
#endif
}

void App::setStreamPlaying(bool playing)
{
    if (playing == m_streamPlaying) return;
    m_streamPlaying = playing;
    updatePlaybackService();
}

// Android: sound is playing (a song, or a stream) -> a foreground service keeps the app alive while it is out of sight; it ends with the sound
void App::updatePlaybackService()
{
#ifdef Q_OS_ANDROID
    const bool on = m_player.isPlaying() || m_streamPlaying;
    if (on == m_serviceOn) return;
    m_serviceOn = on;
    DiagLog::note(QStringLiteral("background playback service: %1").arg(on ? QStringLiteral("on") : QStringLiteral("off")));
    QJniObject::callStaticMethod<void>("io/github/thestylewithin/hoptunes/HopActivity", "setPlaybackService", "(Z)V", jboolean(on));
#endif
}

void App::pipClosed()
{
    DiagLog::note(QStringLiteral("picture in picture: closed with its X (only the picture goes: the app stays, the sound goes on)"));
    setInPictureInPicture(false);
    emit pictureInPictureClosed();
}

void App::setImmersive(bool on)
{
#ifdef Q_OS_ANDROID
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([on] {
        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return;
        const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        const QJniObject view = window.callObjectMethod("getDecorView", "()Landroid/view/View;");
        const jint flags = on ? (0x1000 | 0x2 | 0x4 | 0x100 | 0x200 | 0x400) : 0;      // immersive sticky, no navigation bar, no status bar, laid out under them
        view.callMethod<void>("setSystemUiVisibility", "(I)V", flags);
    });
#else
    Q_UNUSED(on);
#endif
}

void App::setGameScreen(bool on)
{
#ifdef Q_OS_ANDROID
    // 6 = SCREEN_ORIENTATION_SENSOR_LANDSCAPE, -1 = back to whatever the phone does; the bars are hidden with the immersive flags
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([on] {
        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return;
        activity.callMethod<void>("setRequestedOrientation", "(I)V", jint(on ? 6 : -1));
        const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        const QJniObject view = window.callObjectMethod("getDecorView", "()Landroid/view/View;");
        // IMMERSIVE_STICKY | HIDE_NAVIGATION | FULLSCREEN | LAYOUT_* so the picture really uses all of the screen
        const jint flags = on ? (0x1000 | 0x2 | 0x4 | 0x100 | 0x200 | 0x400) : 0;
        view.callMethod<void>("setSystemUiVisibility", "(I)V", flags);
    });
#else
    Q_UNUSED(on);
#endif
}

QString App::version() const { return QCoreApplication::applicationVersion(); }

void App::addFolder(const QUrl &folder)
{
    const QString path = QFileInfo(Paths::folderPath(folder))
                             .canonicalFilePath();
    DiagLog::note(QStringLiteral("addFolder %1 -> %2").arg(folder.toString(), path.isEmpty() ? QStringLiteral("(not readable)") : path));
    if (path.isEmpty() || m_folders.contains(path)) return;
    m_folders << path;
    saveFolders();
    emit foldersChanged();
#ifdef Q_OS_ANDROID
    // let the screen paint after the chooser's return before the scan starts (a freshly resumed window)
    QMetaObject::invokeMethod(this, [this] { rescan(); }, Qt::QueuedConnection);
#else
    rescan();
#endif
}

void App::removeFolder(const QString &path)
{
    if (!m_folders.removeAll(path)) return;
    saveFolders();
    emit foldersChanged();
    reload();
}

void App::addVideoFolder(const QUrl &folder)
{
    const QString path = QFileInfo(Paths::folderPath(folder))
                             .canonicalFilePath();
    const QStringList current = videoFolders();
    if (path.isEmpty() || current.contains(path)) return;
    // First video folder of its own: start from what videos already scan (the shared media
    // folders), so nothing disappears from the library; the user can then remove what they don't want.
    if (!m_videoFoldersOwn) { m_videoFolders = current; m_videoFoldersOwn = true; }
    m_videoFolders << path;
    saveFolders();
    emit foldersChanged();
    rescan();
}

int App::sectionIndexOf(const QString &kind) const
{
    SectionKind k;
    if (!sectionFromKey(kind, &k)) return -1;
    for (int i = 0; i < 4; ++i) if (m_sec[i]->kind == k) return i;
    return -1;
}

QVariantMap App::sectionFolders() const
{
    QVariantMap out;
    for (const auto &sec : m_sec) out.insert(sectionKey(sec->kind), sec->folders);
    return out;
}

QVariantMap App::sectionStatus() const
{
    QVariantMap out;
    for (const auto &sec : m_sec)
        out.insert(sectionKey(sec->kind), QVariantMap{{QStringLiteral("scanning"), sec->scanner.isRunning()},
                                                      {QStringLiteral("done"), sec->done},
                                                      {QStringLiteral("total"), sec->total}});
    return out;
}

void App::addSectionFolder(const QString &kind, const QUrl &folder)
{
    const int i = sectionIndexOf(kind);
    if (i < 0) return;
    const QString path = QFileInfo(Paths::folderPath(folder))
                             .canonicalFilePath();
    if (path.isEmpty() || m_sec[i]->folders.contains(path)) return;
    m_sec[i]->folders << path;
    saveFolders();
    emit sectionFoldersChanged();
    rescan();
}

void App::removeSectionFolder(const QString &kind, const QString &path)
{
    const int i = sectionIndexOf(kind);
    if (i < 0 || !m_sec[i]->folders.removeAll(path)) return;
    saveFolders();
    emit sectionFoldersChanged();
    reloadSection(i);
}

void App::playSectionItem(const QString &kind, int row)
{
    const int i = sectionIndexOf(kind);
    if (i < 0 || !profileReady()) return;
    const SectionKind k = m_sec[i]->kind;
    if (k != SectionKind::Audiobooks && k != SectionKind::Podcasts) return;
    const QString path = m_sec[i]->model.pathAt(row);
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    flushResume();
    const int lib = m_libraryIndex.value(path, -1);
    Track t = lib >= 0 ? m_library[lib] : TagReader::read(QFileInfo(path));
    t.path = path;
    const VideoProgress p = m_db.isOpen() ? m_db.videoProgress(path) : VideoProgress{};
    m_djSeed.clear();
    emit djChanged();
    m_resumePath = path;
    m_resumeSavedMs = m_resumeLastMs = p.positionMs;
    m_resumeDurationMs = p.durationMs;
    m_player.playFrom(t, p.positionMs);
}

QStringList App::bookChapterTitles()
{
    QStringList t;
    for (int i = 0; i < m_book.chapterCount(); ++i) t << m_book.chapterTitle(i);
    return t;
}

// Reading positions share the per-path resume table: chapter * 1e6 + fraction of the chapter,
// out of chapters * 1e6, so the list's progress bar is simply position / duration.
namespace { constexpr qint64 kChapterScale = 1'000'000; }

void App::openBook(int row)
{
    const int i = sectionIndexOf(QStringLiteral("ebooks"));
    if (i < 0 || !profileReady()) return;
    const QString path = m_sec[i]->model.pathAt(row);
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    if (QFileInfo(path).suffix().toLower() != QLatin1String("epub")) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));   // PDFs: the default viewer
        return;
    }
    if (!m_book.open(path, Paths::cacheDir() + QStringLiteral("/epub"))) {
        qWarning("hop-tunes: cannot open %s: %s", qPrintable(path), qPrintable(m_book.lastError()));
        return;
    }
    m_bookPath = path;
    m_bookChapter = 0;
    m_bookResumeFraction = 0.0;
    const VideoProgress p = m_db.isOpen() ? m_db.videoProgress(path) : VideoProgress{};
    if (p.positionMs > 0) {
        m_bookChapter = qBound<int>(0, int(p.positionMs / kChapterScale), m_book.chapterCount() - 1);
        m_bookResumeFraction = double(p.positionMs % kChapterScale) / double(kChapterScale - 1);
    }
    emit bookChanged();
}

void App::goToBookChapter(int index)
{
    if (!m_book.isOpen() || index < 0 || index >= m_book.chapterCount()) return;
    m_bookChapter = index;
    m_bookResumeFraction = 0.0;
    emit bookChanged();
    saveBookProgress(0.0);
}

void App::saveBookProgress(double fraction)
{
    if (!m_book.isOpen() || m_bookPath.isEmpty() || !m_db.isOpen() || m_guest) return;
    fraction = qBound(0.0, fraction, 1.0);
    const int n = m_book.chapterCount();
    const qint64 pos = qint64(m_bookChapter) * kChapterScale + qint64(fraction * double(kChapterScale - 1));
    m_db.setVideoProgress(m_bookPath, pos, qint64(n) * kChapterScale);
    const bool finished = m_bookChapter == n - 1 && fraction >= 0.99;
    for (auto &sec : m_sec) sec->model.setProgress(m_bookPath, finished ? 0.0 : (double(m_bookChapter) + fraction) / double(n));
    if (finished && !m_played.contains(m_bookPath)) {
        m_played.insert(m_bookPath);
        m_db.setItemPlayed(m_bookPath, true);
        for (auto &sec : m_sec) sec->model.setPlayed(m_bookPath, true);
    }
}

void App::closeBook(double fraction)
{
    saveBookProgress(fraction);
    m_book.close();
    m_bookPath.clear();
    m_bookChapter = 0;
    m_bookResumeFraction = 0.0;
    emit bookChanged();
}

void App::reloadSections() { for (int i = 0; i < 4; ++i) reloadSection(i); }

void App::reloadSection(int i)
{
    SectionState &sec = *m_sec[i];
    const QList<SectionItem> items = m_sectionIndex.itemsUnder(sec.kind, reachable(sec.folders));
    QHash<QString, double> progress;
    if (sec.kind != SectionKind::Pictures && m_db.isOpen()) {
        for (const SectionItem &it : items) {
            const VideoProgress p = m_db.videoProgress(it.path);   // same per-path resume table videos use
            if (p.durationMs > 0 && p.positionMs > 0) progress.insert(it.path, double(p.positionMs) / double(p.durationMs));
        }
    }
    sec.model.setItems(items, progress, m_played);
    if (sec.kind == SectionKind::Pictures) rebuildPictureAlbums(items);
    else if (sec.kind == SectionKind::Audiobooks || sec.kind == SectionKind::Podcasts) rebuildSectionSlots(sec, items, progress);
}

// Audiobooks and podcasts are shown as folder slots too: one per folder, named by the folder unless renamed.
// Slots are cheap (a few strings per folder) and rebuilt with every reload, like the picture albums.
static QVariantList makeSlots(const QMap<QString, int> &counts, const QMap<QString, QString> &covers, const QHash<QString, QString> &names)
{
    QHash<QString, int> same;   // two folders can share a name: those also show their parent
    for (auto d = counts.constBegin(); d != counts.constEnd(); ++d) ++same[QFileInfo(d.key()).fileName().toLower()];
    QList<QVariantMap> shelf;
    for (auto d = counts.constBegin(); d != counts.constEnd(); ++d) {
        const QFileInfo fi(d.key());
        QString name = fi.fileName().isEmpty() ? d.key() : fi.fileName();
        if (same.value(fi.fileName().toLower()) > 1) name += QStringLiteral(" (") + QFileInfo(fi.absolutePath()).fileName() + QLatin1Char(')');
        const bool named = names.contains(d.key());
        if (named) name = names.value(d.key());
        shelf.append({{QStringLiteral("dir"), d.key()}, {QStringLiteral("name"), name}, {QStringLiteral("renamed"), named},
                      {QStringLiteral("count"), d.value()}, {QStringLiteral("cover"), covers.value(d.key())}});
    }
    std::sort(shelf.begin(), shelf.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value(QStringLiteral("name")).toString().compare(b.value(QStringLiteral("name")).toString(), Qt::CaseInsensitive) < 0;
    });
    QVariantList out;
    for (const QVariantMap &s : shelf) out.append(s);
    return out;
}

void App::rebuildSectionSlots(SectionState &sec, const QList<SectionItem> &items, const QHash<QString, double> &progress)
{
    QMap<QString, int> counts;
    for (const SectionItem &it : items) ++counts[QFileInfo(it.path).absolutePath()];
    const QString kind = sectionKey(sec.kind);
    m_sectionSlots.insert(kind, makeSlots(counts, {}, m_albumNames));
    // keep an open slot in step with a rescan; if its folder is gone, go back to the list
    if (!sec.openSlot.isEmpty() && !counts.contains(sec.openSlot)) { sec.openSlot.clear(); sec.slotItems.setItems({}); }
    if (!sec.openSlot.isEmpty()) {
        QList<SectionItem> mine;
        for (const SectionItem &it : items) if (QFileInfo(it.path).absolutePath() == sec.openSlot) mine.append(it);
        sec.slotItems.setItems(mine, progress, m_played);
    }
    m_sectionOpenSlot.insert(kind, sec.openSlot);
    emit sectionSlotsChanged();
}

void App::resetSlots()
{
    m_videoSlot.clear();
    m_videoSlots.clear();
    m_sectionSlots.clear();
    m_sectionOpenSlot.clear();
    for (auto &sec : m_sec) { sec->openSlot.clear(); sec->slotItems.setItems({}); }
}

void App::openSlot(const QString &kind, const QString &dir)
{
    const int i = sectionIndexOf(kind);
    if (i < 0) return;
    SectionState &sec = *m_sec[i];
    QList<SectionItem> mine;
    for (const SectionItem &it : sec.model.items()) if (QFileInfo(it.path).absolutePath() == dir) mine.append(it);
    if (mine.isEmpty()) return;
    QHash<QString, double> progress;
    if (m_db.isOpen())
        for (const SectionItem &it : mine) {
            const VideoProgress p = m_db.videoProgress(it.path);
            if (p.durationMs > 0 && p.positionMs > 0) progress.insert(it.path, double(p.positionMs) / double(p.durationMs));
        }
    sec.slotItems.setItems(mine, progress, m_played);
    sec.openSlot = dir;
    m_sectionOpenSlot.insert(kind, dir);
    emit sectionSlotsChanged();
}

void App::closeSlot(const QString &kind)
{
    const int i = sectionIndexOf(kind);
    if (i < 0 || m_sec[i]->openSlot.isEmpty()) return;
    m_sec[i]->openSlot.clear();
    m_sec[i]->slotItems.setItems({});
    m_sectionOpenSlot.insert(kind, QString());
    emit sectionSlotsChanged();
}

SectionListModel *App::sectionSlotItems(const QString &kind)
{
    const int i = sectionIndexOf(kind);
    if (i < 0) return nullptr;
    QQmlEngine::setObjectOwnership(&m_sec[i]->slotItems, QQmlEngine::CppOwnership);   // a member: QML must never delete it
    return &m_sec[i]->slotItems;
}

int App::sectionRow(const QString &kind, const QString &path) const
{
    const int i = sectionIndexOf(kind);
    if (i < 0) return -1;
    const QList<SectionItem> &items = m_sec[i]->model.items();
    for (int r = 0; r < items.size(); ++r) if (items[r].path == path) return r;
    return -1;
}

void App::renameSlot(const QString &dir, const QString &name)
{
    if (m_guest) return;
    const QString n = name.simplified().left(60);
    if (n.isEmpty()) { if (!m_albumNames.remove(dir)) return; }
    else if (m_albumNames.value(dir) == n) return;
    else m_albumNames.insert(dir, n);
    saveProfileSettings();
    reloadSections();
    reloadVideos();
}

void App::openVideoSlot(const QString &dir)
{
    if (dir.isEmpty() || m_videoSlot == dir) return;
    m_videoSlot = dir;
    if (!m_detailPath.isEmpty()) closeVideoDetail();
    reloadVideos();
}

void App::closeVideoSlot()
{
    if (m_videoSlot.isEmpty()) return;
    m_videoSlot.clear();
    if (!m_detailPath.isEmpty()) closeVideoDetail();
    reloadVideos();
}

// Pictures are shown as albums, one per folder they sit in; clicking one opens its pictures.
void App::rebuildPictureAlbums(const QList<SectionItem> &items)
{
    QMap<QString, QList<SectionItem>> byDir;   // folder -> its pictures, in the index's order
    for (const SectionItem &it : items) byDir[QFileInfo(it.path).absolutePath()].append(it);
    QHash<QString, int> names;   // two folders can share a name: those also show their parent
    for (auto d = byDir.constBegin(); d != byDir.constEnd(); ++d) ++names[QFileInfo(d.key()).fileName().toLower()];
    QList<QVariantMap> albums;
    for (auto d = byDir.constBegin(); d != byDir.constEnd(); ++d) {
        const QFileInfo fi(d.key());
        QString name = fi.fileName().isEmpty() ? d.key() : fi.fileName();
        if (names.value(fi.fileName().toLower()) > 1) name += QStringLiteral(" (") + QFileInfo(fi.absolutePath()).fileName() + QLatin1Char(')');
        const bool named = m_albumNames.contains(d.key());
        if (named) name = m_albumNames.value(d.key());
        albums.append({{QStringLiteral("dir"), d.key()}, {QStringLiteral("name"), name}, {QStringLiteral("renamed"), named}, {QStringLiteral("count"), d.value().size()},
                       {QStringLiteral("cover"), QUrl::fromLocalFile(d.value().first().path).toString()}});
    }
    std::sort(albums.begin(), albums.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value(QStringLiteral("name")).toString().compare(b.value(QStringLiteral("name")).toString(), Qt::CaseInsensitive) < 0;
    });
    m_pictureAlbums.clear();
    for (const QVariantMap &a : albums) m_pictureAlbums.append(a);
    emit pictureAlbumsChanged();
    // keep an open album in step with a rescan; if its folder is gone, go back to the list
    if (!m_pictureAlbum.isEmpty()) {
        if (byDir.contains(m_pictureAlbum)) m_albumItems.setItems(byDir.value(m_pictureAlbum));
        else closePictureAlbum();
    }
}

void App::openPictureAlbum(const QString &dir)
{
    QList<SectionItem> mine;
    for (const SectionItem &it : m_sec[0]->model.items())
        if (QFileInfo(it.path).absolutePath() == dir) mine.append(it);
    if (mine.isEmpty()) return;
    m_albumItems.setItems(mine);
    m_pictureAlbum = dir;
    emit pictureAlbumChanged();
}

void App::renamePictureAlbum(const QString &dir, const QString &name)
{
    if (m_guest) return;
    const QString n = name.simplified().left(60);
    if (n.isEmpty()) { if (!m_albumNames.remove(dir)) return; }
    else if (m_albumNames.value(dir) == n) return;
    else m_albumNames.insert(dir, n);
    saveProfileSettings();
    rebuildPictureAlbums(m_sec[0]->model.items());
}

void App::closePictureAlbum()
{
    if (m_pictureAlbum.isEmpty()) return;
    m_pictureAlbum.clear();
    m_albumItems.setItems({});
    emit pictureAlbumChanged();
}

QStringList App::videoCategories()
{
    return {QStringLiteral("movies"), QStringLiteral("shows"), QStringLiteral("cartoons"), QStringLiteral("anime"), QStringLiteral("other")};
}

QStringList App::allVideoFolders() const
{
    QStringList all = videoFolders();
    for (const QString &c : videoCategories())
        for (const QString &f : m_videoCatFolders.value(c)) if (!all.contains(f)) all << f;
    return all;
}

QVariantMap App::videoCategoryFolders() const
{
    QVariantMap out;
    for (const QString &c : videoCategories())
        out.insert(c, c == QLatin1String("movies") ? videoFolders() : m_videoCatFolders.value(c));
    return out;
}

// A video belongs to the category whose folder is its closest parent; anything else that is scanned is a movie.
QString App::categoryOfVideo(const QString &path) const
{
    QString best = QStringLiteral("movies");
    int bestLen = -1;
    for (const QString &c : videoCategories()) {
        const QStringList fs = c == QLatin1String("movies") ? videoFolders() : m_videoCatFolders.value(c);
        for (const QString &f : fs) {
            QString d = f;
            while (d.size() > 1 && d.endsWith(QLatin1Char('/'))) d.chop(1);
            if (path.startsWith(d + QLatin1Char('/')) && d.size() > bestLen) { best = c; bestLen = d.size(); }
        }
    }
    return best;
}

void App::setVideoCategory(const QString &c)
{
    if (!videoCategories().contains(c) || c == m_videoCategory) return;
    m_videoCategory = c;
    m_videoSlot.clear();
    if (!m_detailPath.isEmpty()) closeVideoDetail();
    emit videoCategoryChanged();
    reloadVideos();
}

void App::addVideoCategoryFolder(const QString &category, const QUrl &folder)
{
    if (category == QLatin1String("movies")) { addVideoFolder(folder); return; }
    if (!videoCategories().contains(category)) return;
    const QString path = QFileInfo(Paths::folderPath(folder)).canonicalFilePath();
    if (path.isEmpty() || m_videoCatFolders.value(category).contains(path)) return;
    m_videoCatFolders[category] << path;
    saveFolders();
    emit foldersChanged();
    rescan();
}

void App::removeVideoCategoryFolder(const QString &category, const QString &path)
{
    if (category == QLatin1String("movies")) { removeVideoFolder(path); return; }
    if (!m_videoCatFolders[category].removeAll(path)) return;
    saveFolders();
    emit foldersChanged();
    reloadVideos();
}

void App::removeVideoFolder(const QString &path)
{
    if (!m_videoFoldersOwn) { m_videoFolders = m_folders; m_videoFoldersOwn = true; }
    if (!m_videoFolders.removeAll(path)) return;
    saveFolders();
    emit foldersChanged();
    reloadVideos();
}

QStringList App::watchedFolders() const
{
    QStringList all = m_folders;
    for (const QString &f : allVideoFolders()) if (!all.contains(f)) all << f;
    for (const auto &sec : m_sec)
        for (const QString &f : sec->folders) if (!all.contains(f)) all << f;
    return all;                                                // (the game folders are watched too, but only near the top: see refreshWatcher)
}

void App::refreshWatcher()
{
    m_watcher.setFolders(watchedFolders(), m_gameFolders);
}

// ---- drives that come and go ----------------------------------------------------------------------

QStringList App::reachable(const QStringList &folders) const
{
    QStringList out;
    for (const QString &f : folders)
        if (QFileInfo(f).isDir()) out << f;
    return out;
}

QStringList App::everyFolder() const
{
    QStringList all = m_folders;
    for (const QString &f : allVideoFolders()) if (!all.contains(f)) all << f;
    for (const auto &sec : m_sec) for (const QString &f : sec->folders) if (!all.contains(f)) all << f;
    for (const QString &f : m_gameFolders) if (!all.contains(f)) all << f;
    return all;
}

QStringList App::missingFolders() const
{
    QStringList out;
    for (const QString &f : everyFolder())
        if (!QFileInfo(f).isDir()) out << f;
    return out;
}

bool App::folderMissing(const QString &path) const { return !QFileInfo(path).isDir(); }

// Called every few seconds while a profile is open: a drive that was pulled hides its media at once; one that was plugged
// in is scanned and its media appears. Nothing is deleted either way (the index keeps its rows for the drive).
void App::checkDrives()
{
    if (!profileReady() || (QGuiApplication::instance() && QGuiApplication::applicationState() == Qt::ApplicationSuspended)) return;
    QSet<QString> now;
    for (const QString &f : reachable(everyFolder())) now.insert(f);
    if (!m_driveStateKnown) { m_reachableNow = now; m_driveStateKnown = true; return; }
    if (now == m_reachableNow) return;
    const bool appeared = !(now - m_reachableNow).isEmpty();
    m_reachableNow = now;
    DiagLog::note(QStringLiteral("drives changed: %1 folders reachable%2").arg(now.size()).arg(appeared ? QStringLiteral(", scanning what came back") : QString()));
    reload();
    reloadVideos();
    reloadSections();
    reloadGames();
    if (appeared) rescan();
    emit drivesChanged();
}

void App::rescan()
{
    for (auto &sec : m_sec) {
        if (sec->folders.isEmpty()) continue;
        if (sec->scanner.isRunning()) sec->rescanPending = true;
        else { sec->done = sec->total = 0; sec->scanner.start(sec->folders); }
    }
    if (m_androidGamesOn) refreshAndroidGames();
    if (!m_gameFolders.isEmpty()) {
        if (m_gameScanner.isRunning()) m_gameRescanPending = true;
        else { m_gameScanDone = m_gameScanTotal = 0; m_gameScanner.start(m_gameFolders); }
    }
    if (m_folders.isEmpty() && allVideoFolders().isEmpty()) { refreshWatcher(); return; }
    if (!m_folders.isEmpty()) {
        if (m_scanner.isRunning()) m_rescanPending = true;   // e.g. right after a profile switch
        else {
            m_scanDone = m_scanTotal = 0;
            emit scanProgressChanged();
            m_scanner.start(m_folders);
        }
    }
    if (!allVideoFolders().isEmpty()) {
        if (m_videoScanner.isRunning()) m_videoScanRescanPending = true;
        else {
            m_videoScanDone = m_videoScanTotal = 0;
            emit videoScanProgressChanged();
            m_videoScanner.start(allVideoFolders());
        }
    }
    refreshWatcher();
}

void App::playSongs(int row)
{
    if (row < 0 || row >= m_songs.count()) return;
    m_djSeed.clear(); emit djChanged();
    m_player.setQueue(m_songs.tracks(), row);
}

void App::shuffleAll()
{
    QList<Track> q = m_songs.tracks();
    if (q.isEmpty()) return;
    std::shuffle(q.begin(), q.end(), *QRandomGenerator::global());
    m_djSeed.clear(); emit djChanged();
    m_player.setQueue(q, 0);
}

void App::reload()
{
    m_library = m_index.tracksUnder(reachable(m_folders));
    if (!m_songOrder.isEmpty()) {
        QHash<QString, Track> byPath;
        for (const Track &t : m_library) byPath.insert(t.path, t);
        QList<Track> reordered;
        QSet<QString> placed;
        for (const QString &p : m_songOrder) {
            const auto it = byPath.constFind(p);
            if (it == byPath.constEnd()) continue;
            reordered.append(it.value());
            placed.insert(p);
        }
        for (const Track &t : m_library)
            if (!placed.contains(t.path)) reordered.append(t);
        m_library = reordered;
    }
    m_libraryIndex.clear();
    for (int i = 0; i < m_library.size(); ++i) m_libraryIndex.insert(m_library[i].path, i);
    applySongGenres();
    m_fullCollection.build(m_library, artistMap());
    m_mosaicArt.clear();
    for (const Album &a : m_fullCollection.albums())
        if (!a.art.isEmpty()) m_mosaicArt << QUrl::fromLocalFile(a.art).toString();
    applySearch();
    refreshPlaylist();
    refreshQuickplay();
    reloadVideos();
    reloadSections();
    reloadGames();
}

void App::reloadVideos()
{
    QList<Video> all = m_videoIndex.videosUnder(reachable(allVideoFolders()));
    QList<Video> list;
    for (Video &v : all) {
        if (categoryOfVideo(v.path) != m_videoCategory) continue;
        list.append(v);
    }
    for (Video &v : list) {
        v.customTitle = m_videoMeta.value(v.path).value(QStringLiteral("title")).toString();
        const auto it = m_videoThumbOverrides.constFind(v.path);
        if (it == m_videoThumbOverrides.constEnd() || !QFile::exists(it.value())) continue;
        v.thumb = it.value();
        v.customThumb = true;
    }
    // folder slots: one per folder this category's videos sit in; an open slot narrows the grid to its folder
    QMap<QString, int> counts;
    QMap<QString, QString> covers;
    for (const Video &v : list) {
        const QString dir = QFileInfo(v.path).absolutePath();
        ++counts[dir];
        if (!covers.contains(dir) && !v.thumb.isEmpty()) covers.insert(dir, QUrl::fromLocalFile(v.thumb).toString());
    }
    m_catVideos = list;
    m_videoSlots = makeSlots(counts, covers, m_albumNames);
    if (!m_videoSlot.isEmpty() && !counts.contains(m_videoSlot)) m_videoSlot.clear();   // its folder is gone
    if (!m_videoSlot.isEmpty()) {
        QList<Video> mine;
        for (const Video &v : list) if (QFileInfo(v.path).absolutePath() == m_videoSlot) mine.append(v);
        list = mine;
    }
    m_videos.setVideos(list);
    emit videoSlotsChanged();
    if (!m_detailPath.isEmpty()) emit videoDetailChanged();   // a picked poster, a new scan
}

QString App::setVideoThumb(int row, const QUrl &image)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    if (row < 0 || row >= m_videos.count()) return QStringLiteral("no video selected");
    const QString videoPath = m_videos.videos()[row].path;
    QImage img(image.isLocalFile() ? image.toLocalFile() : image.toString());
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (img.width() > 1280 || img.height() > 1280)
        img = img.scaled(1280, 1280, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QString dir = m_store.dirFor(m_profileId) + QStringLiteral("/video-thumbs");
    QDir().mkpath(dir);
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(videoPath.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString path = dir + QLatin1Char('/') + hash + QStringLiteral(".jpg");
    if (!img.save(path, "JPG", 85)) return QStringLiteral("could not save the picture");
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!m_db.setVideoThumbOverride(videoPath, path)) return QStringLiteral("could not save the change");
    m_videoThumbOverrides[videoPath] = path;
    reloadVideos();
    return {};
}

void App::clearVideoThumb(int row)
{
    if (!profileReady() || m_guest || row < 0 || row >= m_videos.count()) return;
    const QString videoPath = m_videos.videos()[row].path;
    if (!m_db.setVideoThumbOverride(videoPath, QString())) return;
    QFile::remove(m_videoThumbOverrides.take(videoPath));
    reloadVideos();
}

QString App::videoPlayerTitle() const
{
    if (m_videoPlayerPath.isEmpty()) return {};
    const QString mine = m_videoMeta.value(m_videoPlayerPath).value(QStringLiteral("title")).toString();
    return mine.isEmpty() ? QFileInfo(m_videoPlayerPath).completeBaseName() : mine;
}

QString App::videoEngine() const
{
#if defined(HOPTUNES_HAVE_MPV)
    return QStringLiteral("mpv");
#elif defined(Q_OS_ANDROID)
    return QStringLiteral("qt");   // Qt Multimedia (AndroidVideoSurface.qml)
#else
    return GstVideoPlayer::available() ? QStringLiteral("gstreamer") : QStringLiteral("none");
#endif
}

void App::playVideo(int row)
{
    if (row < 0 || row >= m_videos.count()) return;
    openVideoFile(m_videos.videos()[row].path);
}

void App::openVideoFile(const QString &path)
{
    m_videoPlayerPath = path;
    m_videoPlayerResumeMs = m_db.isOpen() ? m_db.videoProgress(path).positionMs : 0;
    m_videoPlayerOpen = true;
    emit videoPlayerChanged(); emit myVideoCommentsChanged();
}

void App::switchVideo(int row, qint64 positionMs, qint64 durationMs)
{
    if (row < 0 || row >= m_videos.count()) return;
    saveVideoProgress(positionMs, durationMs);
    openVideoFile(m_videos.videos()[row].path);
}

void App::setVideoOrientation(const QString &mode)
{
    const QString v = mode == QLatin1String("portrait") || mode == QLatin1String("landscape") ? mode : QStringLiteral("auto");
    if (v == m_videoOrientation) return;
    m_videoOrientation = v;
    saveProfileSettings();
    emit videoOrientationChanged();
}

void App::requestOrientation(const QString &mode)
{
#ifdef Q_OS_ANDROID
    // android.content.pm.ActivityInfo: SCREEN_ORIENTATION_LANDSCAPE 0, PORTRAIT 1, SENSOR 4 (turns with the phone, even when the system
    // rotation lock is on: for a wide video in full screen), UNSPECIFIED -1 (follows the phone's own setting)
    const jint v = mode == QLatin1String("landscape") ? 0 : (mode == QLatin1String("portrait") ? 1 : (mode == QLatin1String("sensor") ? 4 : -1));
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (activity.isValid()) activity.callMethod<void>("setRequestedOrientation", "(I)V", v);
#else
    Q_UNUSED(mode)
#endif
}

QString App::diagLog() const { return DiagLog::current(); }
QString App::diagPreviousLog() const { return DiagLog::previous(); }
void App::copyText(const QString &text) { if (QClipboard *c = QGuiApplication::clipboard()) c->setText(text); }

bool App::pickAndroidFolder(const QString &token)
{
    DiagLog::note(QStringLiteral("folder chooser opened (token %1)").arg(token));
#ifdef Q_OS_ANDROID
    // ACTION_OPEN_DOCUMENT_TREE: the system's own folder chooser. It returns a tree address that
    // Paths::folderPath turns into a plain path (the media permissions make that path readable).
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V",
                      QJniObject::fromString(QStringLiteral("android.intent.action.OPEN_DOCUMENT_TREE")).object<jstring>());
    if (!intent.isValid()) return false;
    constexpr int kRequest = 4711;
    QtAndroidPrivate::startActivity(intent, kRequest, [this, token](int, int resultCode, const QJniObject &data) {
        QUrl url;
        if (resultCode == -1 /* RESULT_OK */ && data.isValid()) {
            const QJniObject uri = data.callObjectMethod("getData", "()Landroid/net/Uri;");
            if (uri.isValid()) url = QUrl(uri.toString());
        }
        DiagLog::note(QStringLiteral("folder chooser answered: result %1, %2").arg(resultCode).arg(url.isEmpty() ? QStringLiteral("no folder") : url.toString()));
        QMetaObject::invokeMethod(this, [this, token, url] { emit androidFolderPicked(token, url); }, Qt::QueuedConnection);
    });
    return true;
#else
    Q_UNUSED(token)
    return false;
#endif
}

void App::setNavStyle(const QString &style)
{
    const QString v = style == QLatin1String("drawer") ? QStringLiteral("drawer") : QStringLiteral("bar");
    if (v == m_navStyle) return;
    m_navStyle = v;
    saveProfileSettings();
    emit navStyleChanged();
}

void App::setStatusNote(const QString &text)
{
    const QString t = text.left(300);
    if (t == m_statusNote) return;
    m_statusNote = t;
    saveProfileSettings();   // a guest keeps nothing, like every other setting
    emit statusNoteChanged();
}

void App::setVideoVolume(int percent)
{
    const int v = qBound(0, percent, 150);
    if (v == m_videoVolume) return;
    m_videoVolume = v;
    saveProfileSettings();
    emit videoVolumeChanged();
}

void App::setVideoChat(bool on)
{
    if (on == m_videoChat) return;
    m_videoChat = on;
    saveProfileSettings();
    emit videoChatChanged();
}

void App::setVideoComments(const QString &mode)
{
    const QString m = mode == QLatin1String("mine") || mode == QLatin1String("populated") ? mode : QStringLiteral("off");
    if (m == m_videoComments) return;
    m_videoComments = m;
    saveProfileSettings();
    emit videoCommentsChanged();
}

QVariantList App::myVideoComments() const
{
    QVariantList out;
    if (m_videoPlayerPath.isEmpty()) return out;
    for (const VideoComment &c : m_db.videoComments(m_videoPlayerPath))
        out.append(QVariantMap{{QStringLiteral("id"), c.id}, {QStringLiteral("text"), c.text}, {QStringLiteral("at"), c.at}});
    return out;
}

void App::addVideoComment(const QString &text)
{
    const QString t = text.trimmed().left(500);
    if (t.isEmpty() || m_videoPlayerPath.isEmpty() || m_videoComments == QLatin1String("off")) return;
    if (m_db.addVideoComment(m_videoPlayerPath, t, QDateTime::currentMSecsSinceEpoch())) emit myVideoCommentsChanged();
}

void App::removeVideoComment(qint64 id)
{
    if (m_db.removeVideoComment(id)) emit myVideoCommentsChanged();
}

void App::setVideoChatLook(const QString &look)
{
    const QString l = look == QLatin1String("lively") ? look : QStringLiteral("clean");
    if (l == m_videoChatLook) return;
    m_videoChatLook = l;
    saveProfileSettings();
    emit videoChatChanged();
}

void App::setVideoViewStyle(const QString &style)
{
    const QString s = (style == QLatin1String("theater") || style == QLatin1String("fullscreen")) ? style : QStringLiteral("window");
    if (s == m_videoViewStyle) return;
    m_videoViewStyle = s;
    saveProfileSettings();
    emit videoViewStyleChanged();
}

void App::setGamesShelfMode(const QString &mode)
{
    const QString m = (mode == QLatin1String("bookshelf") || mode == QLatin1String("menu") || mode == QLatin1String("recomps")) ? mode : QStringLiteral("covers");
    if (m == m_gamesShelfMode) return;
    m_gamesShelfMode = m;
    saveProfileSettings();
    emit gamesShelfModeChanged();
}

void App::setAppHints(bool on)
{
    if (on == m_appHints) return;
    m_appHints = on;
    saveProfileSettings();
    emit appHintsChanged();
}

// ---- everyday programs on the apps page ----------------------------------------------------------------------------------------------------

// the name of a program in words: "My_Editor-x86_64.AppImage" -> "My Editor"
static QString friendlyProgramName(const QString &path)
{
    QString name = QFileInfo(path).completeBaseName();
    static const QRegularExpression arch(QStringLiteral("[-_.](x86[-_]64|amd64|aarch64|arm64|i[3-6]86|linux|portable)\\b"), QRegularExpression::CaseInsensitiveOption);
    name.remove(arch);
    name.replace(QLatin1Char('_'), QLatin1Char(' '));
    return name.simplified().left(40);
}

QString App::programsFile() const { return m_store.dirFor(m_profileId) + QStringLiteral("/programs.json"); }
QString App::programIconDir() const { return m_store.dirFor(m_profileId) + QStringLiteral("/program-icons"); }

QString App::programsProblem() const
{
    if (m_guest || m_profileId.isEmpty()) return QStringLiteral("a guest keeps nothing: open your profile to add programs");
    if (Launcher::inSandbox() && !m_launchBackend) return Launcher::sandboxMessage();
    return {};
}

void App::loadPrograms()
{
    m_programs.clear();
    if (!m_guest && !m_profileId.isEmpty()) {
        QFile f(programsFile());
        if (f.open(QIODevice::ReadOnly) && f.size() < 4 * 1024 * 1024) {
            static const QRegularExpression okId(QStringLiteral("^p[0-9a-f]{32}$"));
            static const QRegularExpression okIcon(QStringLiteral("^[a-z0-9._-]{1,80}$"));
            for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
                const QJsonObject o = v.toObject();
                Program p{o.value(QStringLiteral("id")).toString(), o.value(QStringLiteral("name")).toString().simplified().left(40),
                          o.value(QStringLiteral("path")).toString(), o.value(QStringLiteral("icon")).toString()};
                if (!okId.match(p.id).hasMatch() || p.name.isEmpty() || QDir::isRelativePath(p.path) || m_programs.size() >= 100) continue;
                if (!okIcon.match(p.icon).hasMatch()) p.icon.clear();
                bool dup = false;
                for (const Program &q : m_programs) if (q.id == p.id) dup = true;
                if (!dup) m_programs.append(p);
            }
        }
    }
    emit programsChanged();
}

void App::savePrograms()
{
    if (m_guest || m_profileId.isEmpty()) return;
    QJsonArray a;
    for (const Program &p : m_programs)
        a.append(QJsonObject{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name}, {QStringLiteral("path"), p.path}, {QStringLiteral("icon"), p.icon}});
    QSaveFile f(programsFile());                                           // (never in settings.json: that is exported; this stays on this computer)
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.commit();
}

QVariantList App::programs() const
{
    QVariantList out;
    for (const Program &p : m_programs) {
        const QString icon = p.icon.isEmpty() ? QString() : programIconDir() + QLatin1Char('/') + p.icon;
        out.append(QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name}, {QStringLiteral("blurb"), p.path},
                               {QStringLiteral("icon"), !icon.isEmpty() && QFile::exists(icon) ? QUrl::fromLocalFile(icon).toString() : QString()},
                               {QStringLiteral("program"), true}, {QStringLiteral("net"), false},
                               {QStringLiteral("letter"), p.name.left(1).toUpper()}});
    }
    return out;
}

// What a drop or a file dialog hands over can arrive as a QUrl, a string ("file:///x", "file://host/x", "/x"), percent-encoded,
// or (from some file managers) nothing usable at all. Returns the local path, or "" with `why` set to a plain reason.
static QString droppedLocalPath(const QVariant &v, QString *why)
{
    QUrl url;
    QString text;
    if (v.metaType().id() == QMetaType::QUrl) url = v.toUrl();
    else {
        text = v.toString();
        if (text.isEmpty()) { const QVariant j = v.value<QJSValue>().toVariant(); if (j.metaType().id() == QMetaType::QUrl) url = j.toUrl(); else text = j.toString(); }
    }
    text = text.trimmed();
    if (text.startsWith(QLatin1Char('/'))) return text;                           // a plain path
    if (url.isEmpty() && !text.isEmpty()) url = QUrl(text, QUrl::TolerantMode);
    if (url.isEmpty()) { *why = QStringLiteral("the file manager did not hand over a file: try the add button instead"); return {}; }
    if (url.scheme() == QLatin1String("file") && !url.path().isEmpty()) return url.path();   // not toLocalFile(): a host name in the url (file://host/x) would become //host/x
    *why = QStringLiteral("only files on this computer can be added");
    return {};
}

// Launcher::problemWith for a file the person picked: when the only thing wrong is that it is not marked as a program yet, the file is remembered so the
// screen can offer to mark it (settings never do it on their own: makeRunnable() runs only when the person presses the button).
QString App::pickedProblem(const QString &program)
{
    const QString why = Launcher::problemWith(program);
    const QString was = m_notRunnable;
    m_notRunnable = (!why.isEmpty() && Launcher::needsExecBit(program)) ? program : QString();
    if (m_notRunnable != was) emit notRunnableChanged();
    return why;
}

QString App::makeRunnable()
{
    const QString path = m_notRunnable;                                                 // only the file that was just refused, never a path from the screen
    if (path.isEmpty()) return QStringLiteral("there is no file waiting to be marked");
    const QString err = Launcher::makeRunnable(path);
    DiagLog::note(err.isEmpty() ? QStringLiteral("marked a file as a program (the person pressed the button)") : QStringLiteral("could not mark a file as a program: ") + err);
    if (err.isEmpty()) { m_notRunnable.clear(); emit notRunnableChanged(); return QStringLiteral("done: ") + QFileInfo(path).fileName() + QStringLiteral(" is marked as a program. try again"); }
    return err;
}

void App::dismissRunnable()
{
    if (m_notRunnable.isEmpty()) return;
    m_notRunnable.clear();
    emit notRunnableChanged();
}

QString App::addPrograms(const QVariantList &urls)
{
    const QString problem = programsProblem();
    if (!problem.isEmpty()) return problem;
    QStringList left;                                                      // what was not added, each with its reason
    int added = 0;
    for (const QVariant &v : urls) {
        QString badWhy;
        const QString path = droppedLocalPath(v, &badWhy);
        if (path.isEmpty()) { left << badWhy; continue; }
        const QFileInfo fi(path);
        const QString shown = fi.fileName().isEmpty() ? path : fi.fileName();
        const QString canon = fi.canonicalFilePath();
        if (canon.isEmpty()) { left << shown + QStringLiteral(": that file is not there"); continue; }
        const QString why = pickedProblem(canon);
        if (!why.isEmpty()) { left << shown + QStringLiteral(": ") + why; continue; }
        bool have = false;
        for (const Program &p : m_programs) if (p.path == canon) have = true;
        if (have) { left << shown + QStringLiteral(": already on the page"); continue; }
        if (m_programs.size() >= 100) { left << shown + QStringLiteral(": the page holds up to 100 programs"); continue; }
        const QString name = friendlyProgramName(canon).isEmpty() ? shown : friendlyProgramName(canon);
        m_programs.append(Program{QStringLiteral("p") + QUuid::createUuid().toString(QUuid::Id128), name, canon, QString()});
        ++added;
    }
    if (added > 0) { savePrograms(); emit programsChanged(); }
    return left.join(QStringLiteral("\n"));
}

QString App::renameProgram(const QString &id, const QString &name)
{
    const QString n = name.simplified().left(40);
    if (n.isEmpty()) return QStringLiteral("a program needs a name");
    for (Program &p : m_programs) if (p.id == id) {
        if (p.name == n) return {};
        p.name = n;
        savePrograms();
        emit programsChanged();
        return {};
    }
    return QStringLiteral("that program is no longer on the page");
}

// ---- playing games ----
static QStringList jsonStrings(const QJsonArray &a)
{
    QStringList out;
    for (const QJsonValue &v : a) if (v.isString()) out << v.toString();
    return out;
}

QString App::gameLaunchFile() const { return m_store.dirFor(m_profileId) + QStringLiteral("/gamelaunch.json"); }

QString App::gameActivityFile() const { return m_store.dirFor(m_profileId) + QStringLiteral("/gameactivity.json"); }

void App::loadGameActivity()
{
    m_gameActivity.clear();
    QFile f(gameActivityFile());
    if (m_guest || m_profileId.isEmpty() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonObject e = it.value().toObject();
        GameActivity a;
        a.launches = qBound(0, e.value(QStringLiteral("launches")).toInt(), 10000000);
        a.last = qMax<qint64>(0, qint64(e.value(QStringLiteral("last")).toDouble()));
        a.seconds = qBound<qint64>(0, qint64(e.value(QStringLiteral("seconds")).toDouble()), 1000LL * 24 * 3600 * 365);
        a.first = qMax<qint64>(0, qint64(e.value(QStringLiteral("first")).toDouble()));
        a.beaten = qMax<qint64>(0, qint64(e.value(QStringLiteral("beaten")).toDouble()));
        a.beatenSeconds = qBound<qint64>(0, qint64(e.value(QStringLiteral("beatenSeconds")).toDouble()), 1000LL * 24 * 3600 * 365);
        if (a.launches > 0 || a.seconds > 0 || a.beaten > 0) m_gameActivity.insert(it.key(), a);
    }
}

void App::saveGameActivity()
{
    if (m_guest || m_profileId.isEmpty()) return;
    QJsonObject o;
    for (auto it = m_gameActivity.cbegin(); it != m_gameActivity.cend(); ++it)
        o.insert(it.key(), QJsonObject{{QStringLiteral("launches"), it.value().launches}, {QStringLiteral("last"), double(it.value().last)},
                                       {QStringLiteral("seconds"), double(it.value().seconds)},
                                       {QStringLiteral("first"), double(it.value().first)}, {QStringLiteral("beaten"), double(it.value().beaten)},
                                       {QStringLiteral("beatenSeconds"), double(it.value().beatenSeconds)}});
    QSaveFile f(gameActivityFile());                                       // (never in settings.json or game details: those are exported)
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.commit();
}

void App::noteGameStarted(const QString &path)
{
    if (m_guest || m_profileId.isEmpty()) return;
    GameActivity &a = m_gameActivity[path];
    ++a.launches;
    a.last = QDateTime::currentMSecsSinceEpoch();
    if (a.first == 0) a.first = a.last;
    saveGameActivity();
    emit gameDetailChanged();
}

void App::addGamePlaytime(const QString &path, qint64 seconds)
{
    if (m_guest || m_profileId.isEmpty() || seconds <= 0 || !m_games.entryForPath(path)) return;
    GameActivity &a = m_gameActivity[path];
    a.seconds += qMin<qint64>(seconds, 7 * 24 * 3600);
    if (a.first == 0) a.first = QDateTime::currentMSecsSinceEpoch();
    saveGameActivity();
    emit gameDetailChanged();
}

QVariantMap App::gameActivity(const QString &path) const
{
    const GameActivity a = m_gameActivity.value(path);
    QString text, recent;
    if (a.last > 0) {
        const QDateTime when = QDateTime::fromMSecsSinceEpoch(a.last);
        const qint64 days = when.date().daysTo(QDate::currentDate());
        text = days <= 0 ? QStringLiteral("today") : days == 1 ? QStringLiteral("yesterday") : days < 30 ? QStringLiteral("%1 days ago").arg(days) : when.date().toString(Qt::ISODate);
        if (days <= 0) recent = QStringLiteral("today"); else if (days == 1) recent = QStringLiteral("yesterday");   // (older than that is not shown: too much to read)
    }
    auto day = [](qint64 ms) { return ms > 0 ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(ms).date(), QLocale::ShortFormat) : QString(); };
    return {{QStringLiteral("launches"), a.launches}, {QStringLiteral("lastPlayed"), double(a.last)}, {QStringLiteral("lastPlayedText"), text}, {QStringLiteral("seconds"), double(a.seconds)},
            {QStringLiteral("recent"), recent}, {QStringLiteral("firstText"), day(a.first)}, {QStringLiteral("beaten"), a.beaten > 0},
            {QStringLiteral("beatenText"), day(a.beaten)}, {QStringLiteral("beatenSeconds"), double(a.beatenSeconds)},
            {QStringLiteral("daysToBeat"), (a.beaten > 0 && a.first > 0) ? int(QDateTime::fromMSecsSinceEpoch(a.first).date().daysTo(QDateTime::fromMSecsSinceEpoch(a.beaten).date())) + 1 : 0}};
}

bool App::setGameBeaten(const QString &path, bool beaten)
{
    if (m_guest || m_profileId.isEmpty() || !m_games.entryForPath(path)) return false;
    GameActivity &a = m_gameActivity[path];
    if (beaten) { a.beaten = QDateTime::currentMSecsSinceEpoch(); a.beatenSeconds = a.seconds; }
    else { a.beaten = 0; a.beatenSeconds = 0; }
    if (a.launches == 0 && a.seconds == 0 && a.beaten == 0) m_gameActivity.remove(path);
    saveGameActivity();
    emit gameDetailChanged();
    return true;
}

void App::clearGameActivity(const QString &path)
{
    if (m_gameActivity.remove(path)) { saveGameActivity(); emit gameDetailChanged(); }
}

void App::loadGameLaunch()
{
    m_gameLaunch.clear();
    QFile f(gameLaunchFile());
    if (m_guest || m_profileId.isEmpty() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonObject e = it.value().toObject();
        const QString prog = e.value(QStringLiteral("program")).toString();
        if (!prog.isEmpty()) m_gameLaunch.insert(it.key(), GameLaunch{prog, e.value(QStringLiteral("ask")).toBool(true), e.value(QStringLiteral("template")).toString(),
                                                                     jsonStrings(e.value(QStringLiteral("args")).toArray()), e.value(QStringLiteral("label")).toString()});
    }
}

void App::saveGameLaunch()
{
    if (m_guest || m_profileId.isEmpty()) return;
    QJsonObject o;
    for (auto it = m_gameLaunch.cbegin(); it != m_gameLaunch.cend(); ++it)
        o.insert(it.key(), QJsonObject{{QStringLiteral("program"), it.value().program}, {QStringLiteral("ask"), it.value().ask}, {QStringLiteral("template"), it.value().tmpl},
                                  {QStringLiteral("args"), QJsonArray::fromStringList(it.value().args)}, {QStringLiteral("label"), it.value().label}});
    QSaveFile f(gameLaunchFile());                                         // (never in settings.json or game details: those are exported)
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.commit();
}

QVariantMap App::gameLaunch(const QString &path) const
{
    QVariantMap m{{QStringLiteral("how"), QString()}, {QStringLiteral("canPlay"), false}, {QStringLiteral("problem"), QString()},
                  {QStringLiteral("command"), QString()}, {QStringLiteral("ask"), false}};
    const GameListModel::Entry *e = m_games.entryForPath(path);
    if (!e) { m[QStringLiteral("problem")] = QStringLiteral("that game is not on the shelf"); return m; }
    const bool isRom = e->game.source == QLatin1String("rom");
    auto emulatorCase = [&](const QString &program, const QStringList &pre, const QString &label, const QString &tmpl, bool ask) {
        m[QStringLiteral("how")] = QStringLiteral("emulator");
        m[QStringLiteral("ask")] = ask;
        bool ok = false; QString whyNot;
        const QStringList args = Launcher::splitTemplate(tmpl, isRom ? path : QString(QStringLiteral("(the game's file)")), &ok, &whyNot);
        QStringList shown{program}; shown += pre; shown += args;
        m[QStringLiteral("command")] = shown.join(QLatin1Char(' '));
        m[QStringLiteral("emulatorLabel")] = label;
        QString why = (Launcher::inSandbox() && !m_launchBackend) ? Launcher::sandboxMessage() : Launcher::problemWith(program);
        if (why.isEmpty() && !ok) why = whyNot;
        if (why.isEmpty() && !isRom) why = QStringLiteral("this game has no file to give the emulator");
        if (why.isEmpty() && !QFileInfo(path).isFile()) why = QStringLiteral("the game's file is not there: is its drive connected?");
        m[QStringLiteral("problem")] = why;
        m[QStringLiteral("canPlay")] = why.isEmpty();
    };
    if (m_gameLaunch.contains(path) && !m_gameLaunch[path].tmpl.isEmpty()) { emulatorCase(m_gameLaunch[path].program, m_gameLaunch[path].args, m_gameLaunch[path].label, m_gameLaunch[path].tmpl, false); return m; }
    if (m_gameLaunch.contains(path)) {
        const GameLaunch &g = m_gameLaunch[path];
        m[QStringLiteral("how")] = QStringLiteral("program");
        m[QStringLiteral("command")] = g.program;
        m[QStringLiteral("ask")] = g.ask;
        const QString why = (Launcher::inSandbox() && !m_launchBackend) ? Launcher::sandboxMessage() : Launcher::problemWith(g.program);
        m[QStringLiteral("problem")] = why;
        m[QStringLiteral("canPlay")] = why.isEmpty();
        return m;
    }
    const QString src = e->game.source;
    if (src == QLatin1String("steam")) {
        const QUrl url = Launcher::steamUrl(e->game.appId);
        m[QStringLiteral("how")] = QStringLiteral("steam");
        m[QStringLiteral("command")] = url.toString();
        m[QStringLiteral("problem")] = url.isEmpty() ? QStringLiteral("this Steam game has no usable id") : QString();
        m[QStringLiteral("canPlay")] = !url.isEmpty();
        return m;
    }
    if (isRom && m_emulators.contains(e->game.system)) { emulatorCase(m_emulators[e->game.system].program, m_emulators[e->game.system].args, m_emulators[e->game.system].label, m_emulators[e->game.system].tmpl, false); return m; }
    if (isRom) {                                                                 // no emulator program chosen: a built-in core, when one is installed for this system
        QString coreName, corePath;
        const QString coreId = builtinCoreFor(e->game.system, &coreName, &corePath);
        if (!coreId.isEmpty()) {
            m[QStringLiteral("how")] = QStringLiteral("builtin");
            m[QStringLiteral("command")] = QStringLiteral("built-in emulator: %1").arg(coreName);
            const QString why = !QFileInfo(path).isFile() ? QStringLiteral("the game's file is not there: is its drive connected?") : QString();
            m[QStringLiteral("problem")] = why;
            m[QStringLiteral("canPlay")] = why.isEmpty();
            m[QStringLiteral("emulatorLabel")] = coreName;
            return m;
        }
    }
    if (isRom) { m[QStringLiteral("how")] = QStringLiteral("setup"); m[QStringLiteral("problem")] = QStringLiteral("choose the emulator that plays %1 games to start this one").arg(gameSystemName(e->game.system)); return m; }
    if (src == QLatin1String("android")) { m[QStringLiteral("problem")] = QStringLiteral("starting phone games from here is not built yet: open it from the phone's own home screen"); return m; }
    if (src == QLatin1String("gog")) { m[QStringLiteral("problem")] = QStringLiteral("GOG games cannot be started from here yet: attach the game's program to start it"); return m; }
    m[QStringLiteral("problem")] = QStringLiteral("nothing starts this game yet: attach its program to start it");
    return m;
}

// A recomp builds itself from the person's own copy of the game the first time it runs (it asks for the file in its own window): Hop-tunes only
// starts it, through the same Launcher as every other program (no shell, a clean environment, detached) and never touches the game files.
QString App::openRecompFolder(const QString &id, const QString &which)
{
    if (m_guest || m_profileId.isEmpty()) return QStringLiteral("a guest keeps nothing");
    QString dir;
    if (which == QLatin1String("root")) { dir = m_recomps.installRootPath(); if (!dir.isEmpty()) QDir().mkpath(dir); }
    else if (which == QLatin1String("saves")) dir = m_recomps.savesFolderOf(id);
    else if (which == QLatin1String("install")) dir = m_recomps.folderOf(id);
    else if (which == QLatin1String("data")) { dir = m_recomps.savesInfo(id).value(QStringLiteral("dataFolder")).toString(); QDir().mkpath(dir); }
    if (dir.isEmpty() || !QDir(dir).exists()) return QStringLiteral("there is no folder to open yet");
    const QUrl url = QUrl::fromLocalFile(dir);
    const bool ok = m_urlOpener ? m_urlOpener(url) : QDesktopServices::openUrl(url);
    return ok ? QString() : QStringLiteral("could not open the folder: open it yourself from %1").arg(dir);
}

QString App::launchRecomp(const QString &id)
{
    if (m_guest || m_profileId.isEmpty()) return QStringLiteral("a guest keeps nothing: open your profile to install and start recomps");
    if (Launcher::inSandbox() && !m_launchBackend) return Launcher::sandboxMessage();
    const QString sys = m_recomps.installedSystem(id);
    if (sys.isEmpty()) return QStringLiteral("this recomp is not installed");
    if (sys != thisComputersSystem())
        return QStringLiteral("this is the %1 build: it cannot start on %2. install the %2 build from \"get another build\" instead").arg(sys, thisComputersSystem());
    const QVariantMap spec = m_recomps.launchSpec(id);
    if (!spec.value(QStringLiteral("problem")).toString().isEmpty()) return spec.value(QStringLiteral("problem")).toString();
    Launcher::Request r;
    r.program = spec.value(QStringLiteral("program")).toString();
    r.args = spec.value(QStringLiteral("args")).toStringList();
    r.env = spec.value(QStringLiteral("env")).toStringList();
    r.workDir = spec.value(QStringLiteral("workDir")).toString();
    const QString err = Launcher::launch(r, m_launchBackend);
    return err;
}

// The options Steam starts Hop-tunes with for one recomp: `--play-recomp <install folder> <id>`. Steam on Linux reads them like a shell would, so the folder goes in
// single quotes (nothing inside is special); on Windows Steam hands them over as a command line, so double quotes (a folder name cannot hold one there).
static QString recompSteamOptions(const QString &root, const QString &id)
{
#ifdef Q_OS_WIN
    return QStringLiteral("--play-recomp \"%1\" %2").arg(QDir::toNativeSeparators(root), id);
#else
    QString quoted = root;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QStringLiteral("--play-recomp '%1' %2").arg(quoted, id);
#endif
}

QVariantMap App::recompSteamInfo(const QString &id) const
{
    QVariantMap m = steamAddInfo();
    const QString root = m_recomps.installRootPath();
    const QString name = m_recomps.detail(id).value(QStringLiteral("name")).toString();
    m.insert(QStringLiteral("name"), name.isEmpty() ? id : name);
    m.insert(QStringLiteral("options"), root.isEmpty() ? QString() : recompSteamOptions(root, id));
    m.insert(QStringLiteral("inSteam"), false);
    if (!m.value(QStringLiteral("available")).toBool()) return m;
    auto no = [&](const QString &why) { m.insert(QStringLiteral("available"), false); m.insert(QStringLiteral("why"), why); return m; };
    if (m_guest || m_profileId.isEmpty() || root.isEmpty()) return no(QStringLiteral("a guest keeps nothing: open your profile first"));
    const QString sys = m_recomps.installedSystem(id);
    if (sys.isEmpty()) return no(QStringLiteral("install this recomp first: Steam can only start a recomp that is installed"));
    if (sys != thisComputersSystem()) return no(QStringLiteral("the installed build is for %1, not for this computer: install the %2 build first").arg(sys, thisComputersSystem()));
    const QString program = m.value(QStringLiteral("program")).toString();
    const QString shown = m.value(QStringLiteral("name")).toString();
    for (const QString &file : hop::SteamShortcuts::shortcutFiles(m_steamRoots)) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) continue;
        bool ok = false;
        for (const QVariantMap &e : hop::SteamShortcuts::read(f.readAll(), &ok))
            if (ok && e.value(QStringLiteral("exe")).toString().remove(QLatin1Char('"')) == program
                && e.value(QStringLiteral("launchOptions")).toString() == m.value(QStringLiteral("options")).toString()) { m.insert(QStringLiteral("inSteam"), true); return m; }
    }
    // the game is in Steam already, from RecompLauncher: the button will point that entry at Hop-tunes instead of adding a second one
    const QVariantMap d = m_recomps.detail(id);
    const QStringList names{shown, d.value(QStringLiteral("game")).toString()};
    int foreign = 0;
    for (const QString &file : hop::SteamShortcuts::shortcutFiles(m_steamRoots)) foreign += hop::SteamShortcuts::countRecompLauncherEntries(file, id, names);
    m.insert(QStringLiteral("fromRecompLauncher"), foreign);
    return m;
}

QString App::addRecompToSteam(const QString &id)
{
    const QVariantMap info = recompSteamInfo(id);
    if (!info.value(QStringLiteral("available")).toBool()) return info.value(QStringLiteral("why")).toString();
    if (info.value(QStringLiteral("steamRunning")).toBool())
        return QStringLiteral("steam is running: close Steam completely, then press this again (Steam rewrites its shortcuts when it closes, which would undo the change)");
    const QString program = info.value(QStringLiteral("program")).toString();
    const QString name = info.value(QStringLiteral("name")).toString();
    const QVariantMap d = m_recomps.detail(id);
    const QStringList names{name, d.value(QStringLiteral("game")).toString()};
    const hop::SteamShortcuts::Entry entry{name, program, QFileInfo(program).absolutePath(), QString(), info.value(QStringLiteral("options")).toString()};
    int added = 0, already = 0, moved = 0;
    QString problem;
    for (const QString &file : hop::SteamShortcuts::shortcutFiles(m_steamRoots)) {
        // RecompLauncher's own entry for this game is pointed at Hop-tunes (it keeps its pictures, place and play time) instead of adding a second one
        int changed = 0;
        QString err = hop::SteamShortcuts::retargetRecompLauncher(file, id, names, entry, &changed);
        if (err.isEmpty() && changed > 0) { moved += changed; continue; }
        bool have = false;
        if (err.isEmpty()) err = hop::SteamShortcuts::addTo(file, entry, &have);
        if (!err.isEmpty()) { problem = err; DiagLog::note(QStringLiteral("add a recomp to steam: ") + err); continue; }
        if (have) ++already; else ++added;
    }
    DiagLog::note(QStringLiteral("add a recomp to steam: added for %1 account(s), %2 already had it, %3 entries from RecompLauncher pointed at hop-tunes").arg(added).arg(already).arg(moved));
    if (moved > 0 && added == 0)
        return QStringLiteral("%1 was already in Steam from RecompLauncher: that entry now starts the recomp through hop-tunes instead, and keeps its pictures, its place in your library and its play time, so the game is there once. a copy of Steam's shortcuts file as it was is kept next to it").arg(name)
               + (problem.isEmpty() ? QString() : QStringLiteral(". one account could not be changed: ") + problem);
    if (added > 0)
        return QStringLiteral("%1 is in Steam for %2 account%3, as its own game under non-Steam games. it starts the recomp directly, without opening hop-tunes. a copy of Steam's shortcuts file as it was is kept next to it")
                   .arg(name).arg(added).arg(added == 1 ? QString() : QStringLiteral("s")) + (problem.isEmpty() ? QString() : QStringLiteral(". one account could not be changed: ") + problem);
    if (already > 0 && problem.isEmpty()) return QStringLiteral("%1 is already in Steam").arg(name);
    return problem.isEmpty() ? QStringLiteral("nothing was added") : problem;
}

QString App::launchGame(const QString &path)
{
    const QVariantMap info = gameLaunch(path);
    const QString how = info.value(QStringLiteral("how")).toString();
    if (how.isEmpty()) return info.value(QStringLiteral("problem")).toString();
    if (!info.value(QStringLiteral("canPlay")).toBool()) return info.value(QStringLiteral("problem")).toString();
    QString err;
    if (how == QLatin1String("steam")) {
        const QUrl url(info.value(QStringLiteral("command")).toString());
        const bool ok = m_urlOpener ? m_urlOpener(url) : QDesktopServices::openUrl(url);
        if (!ok) err = QStringLiteral("could not ask Steam to start the game: is Steam installed?");
    } else if (how == QLatin1String("builtin")) {
        const GameListModel::Entry *e = m_games.entryForPath(path);
        QString coreName, corePath;
        const QString coreId = builtinCoreFor(e->game.system, &coreName, &corePath);
        if (coreId.isEmpty()) err = QStringLiteral("the built-in emulator for this system is not installed");
        else {
            if (m_player.isPlaying() && m_gamesPauseMusic) m_player.pause();
            err = m_emu.start(corePath, coreId, path, e->game.title);
        }
    } else if (how == QLatin1String("emulator")) {
        const GameListModel::Entry *e = m_games.entryForPath(path);
        const bool own = m_gameLaunch.contains(path) && !m_gameLaunch[path].tmpl.isEmpty();
        const QString prog = own ? m_gameLaunch[path].program : m_emulators.value(e->game.system).program;
        const QString tmpl = own ? m_gameLaunch[path].tmpl : m_emulators.value(e->game.system).tmpl;
        QStringList args = own ? m_gameLaunch[path].args : m_emulators.value(e->game.system).args;      // (for a Flatpak emulator: "run", its id)
        bool ok = false;
        const QStringList more = Launcher::splitTemplate(tmpl, path, &ok, &err);
        if (ok) { args += more; err = Launcher::launch(Launcher::Request{prog, args, {}}, m_launchBackend); }
    } else {
        err = Launcher::launch(Launcher::Request{m_gameLaunch.value(path).program, {}, {}}, m_launchBackend);
    }
    if (err.isEmpty() && m_gamesPauseMusic && m_player.isPlaying()) m_player.pause();       // the game has the sound now; the setting lets the music play on
    if (err.isEmpty()) noteGameStarted(path);
    DiagLog::note(err.isEmpty() ? QStringLiteral("started a game (%1)").arg(how) : QStringLiteral("could not start a game (%1): %2").arg(how, err));
    return err;
}

// The program Steam should start for Hop-tunes: the AppImage file when run from one (not the temporary folder it unpacks into), else this program.
static QString hopTunesProgram()
{
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty() && QFileInfo(appImage).isFile()) return QFileInfo(appImage).absoluteFilePath();
    return QCoreApplication::applicationFilePath();
}

QVariantMap App::steamAddInfo() const
{
    QVariantMap m{{QStringLiteral("available"), true}, {QStringLiteral("why"), QString()}, {QStringLiteral("program"), hopTunesProgram()},
                  {QStringLiteral("accounts"), 0}, {QStringLiteral("steamRunning"), false}};
#if defined(Q_OS_ANDROID)
    m.insert(QStringLiteral("available"), false); m.insert(QStringLiteral("why"), QStringLiteral("a phone has no Steam to add it to"));
    return m;
#else
    if (Launcher::inSandbox()) {
        m.insert(QStringLiteral("available"), false);
        m.insert(QStringLiteral("why"), QStringLiteral("this build of hop-tunes runs inside a sandbox (Flatpak) and cannot reach Steam's folders. in Steam, choose games, add a non-Steam game, and pick Hop-tunes from the list"));
        return m;
    }
    m.insert(QStringLiteral("accounts"), hop::SteamShortcuts::shortcutFiles(m_steamRoots).size());
    m.insert(QStringLiteral("steamRunning"), m_steamRunningOverride != 0 ? m_steamRunningOverride > 0 : hop::SteamShortcuts::steamRunning());
    if (m.value(QStringLiteral("accounts")).toInt() == 0) {
        m.insert(QStringLiteral("available"), false);
        m.insert(QStringLiteral("why"), QStringLiteral("no Steam account was found on this computer. start Steam once and sign in, then come back"));
    }
    return m;
#endif
}

QString App::addToSteam()
{
    const QVariantMap info = steamAddInfo();
    if (!info.value(QStringLiteral("available")).toBool()) return info.value(QStringLiteral("why")).toString();
    if (info.value(QStringLiteral("steamRunning")).toBool()) return QStringLiteral("steam is running: close Steam completely, then press this again (Steam rewrites its shortcuts when it closes, which would undo the change)");
    const QString program = info.value(QStringLiteral("program")).toString();
    int added = 0, already = 0;
    QString problem;
    for (const QString &file : hop::SteamShortcuts::shortcutFiles(m_steamRoots)) {
        bool have = false;
        const QString err = hop::SteamShortcuts::addTo(file, {QStringLiteral("Hop-tunes"), program, QFileInfo(program).absolutePath(), QString(), QString()}, &have);
        if (!err.isEmpty()) { problem = err; DiagLog::note(QStringLiteral("add to steam: ") + err); continue; }
        if (have) ++already; else ++added;
    }
    DiagLog::note(QStringLiteral("add to steam: added for %1 account(s), %2 already had it").arg(added).arg(already));
    if (added > 0)
        return QStringLiteral("added to Steam for %1 account%2. open Steam and look under non-Steam games in your library (it also shows in Gaming Mode on a Steam Deck). a copy of Steam's shortcuts file as it was is kept next to it").arg(added).arg(added == 1 ? QString() : QStringLiteral("s"))
               + (problem.isEmpty() ? QString() : QStringLiteral(". one account could not be changed: ") + problem);
    if (already > 0 && problem.isEmpty()) return QStringLiteral("Hop-tunes is already in Steam");
    return problem.isEmpty() ? QStringLiteral("nothing was added") : problem;
}

QString App::setGameProgram(const QString &path, const QUrl &file)
{
    if (!profileReady() || m_guest) return QStringLiteral("a guest keeps nothing: open your profile first");
    if (!m_games.entryForPath(path)) return QStringLiteral("no game selected");
    if (Launcher::inSandbox() && !m_launchBackend) return Launcher::sandboxMessage();
    const QString canon = QFileInfo(file.isLocalFile() ? file.toLocalFile() : file.toString()).canonicalFilePath();
    if (canon.isEmpty()) return QStringLiteral("that file is not there");
    const QString why = pickedProblem(canon);
    if (!why.isEmpty()) return why;
    m_gameLaunch.insert(path, GameLaunch{canon, true, {}, {}, {}});
    saveGameLaunch();
    emit gameDetailChanged();
    return {};
}

void App::clearGameProgram(const QString &path)
{
    if (m_gameLaunch.remove(path)) { saveGameLaunch(); emit gameDetailChanged(); }
}

// ---- built-in emulators (libretro cores) -----------------------------------------------------------------------------------------------------

QString App::builtinCoreFor(const QString &system, QString *name, QString *path) const
{
    auto usable = [&](const CoreInfo &c) { return c.system == system && !c.needsGpu && !CoreInstall::installedPath(c.id).isEmpty(); };
    const CoreInfo *pick = nullptr;
    const auto chosen = m_builtinCore.constFind(system);
    if (chosen != m_builtinCore.constEnd()) if (const CoreInfo *c = CoreCatalog::byId(chosen.value())) if (usable(*c) && c->system == system) pick = c;
    static const QList<CoreInfo> all = CoreCatalog::all();
    if (!pick) for (const CoreInfo &c : all) if (usable(c)) { pick = &c; break; }
    if (!pick) return {};
    if (name) *name = pick->name;
    if (path) *path = CoreInstall::installedPath(pick->id);
    return pick->id;
}

void App::emuClosed() { m_emu.stop(); }

bool App::builtinAvailable() const { return !CoreCatalog::buildbotPlatform().isEmpty(); }
QString App::biosFolder() const { return EmuPaths::biosFolder(); }

QVariantList App::builtinSystems() const
{
    QVariantList out;
    for (const QString &sys : CoreCatalog::systems()) {
        const GameSystem *gs = gameSystemByKey(sys);
        if (!gs) continue;
        const QString inUse = builtinCoreFor(sys);
        QVariantList cores;
        for (const CoreInfo &c : CoreCatalog::forSystem(sys))
            cores.append(QVariantMap{{QStringLiteral("id"), c.id}, {QStringLiteral("name"), c.name}, {QStringLiteral("licence"), c.licence}, {QStringLiteral("free"), c.freeLicence},
                                     {QStringLiteral("needsGpu"), c.needsGpu}, {QStringLiteral("bios"), c.bios}, {QStringLiteral("note"), c.note},
                                     {QStringLiteral("installed"), !CoreInstall::installedPath(c.id).isEmpty()}, {QStringLiteral("chosen"), c.id == inUse}});
        out.append(QVariantMap{{QStringLiteral("key"), sys}, {QStringLiteral("name"), gameSystemName(sys)}, {QStringLiteral("cores"), cores}});
    }
    return out;
}

QString App::installCore(const QString &id)
{
#ifdef HOPTUNES_NET_APPS
    if (m_guest) return QStringLiteral("a guest keeps nothing: open your profile first");
    const QString why = m_cores.download(id);
    if (why.isEmpty()) {
        connect(&m_cores, &CoreClient::statusChanged, this, &App::coresChanged, Qt::UniqueConnection);
        emit coresChanged();
    }
    return why;
#else
    Q_UNUSED(id);
    return QStringLiteral("this build has no downloads");
#endif
}

void App::cancelCoreInstall()
{
#ifdef HOPTUNES_NET_APPS
    m_cores.cancel();
#endif
}

QString App::removeCore(const QString &id)
{
    if (!CoreCatalog::byId(id)) return QStringLiteral("that core is not on the list");
    if (m_emu.running()) return QStringLiteral("close the running game first");
    if (!CoreInstall::remove(id)) return QStringLiteral("that core is not installed");
    for (auto it = m_builtinCore.begin(); it != m_builtinCore.end();) { if (it.value() == id) it = m_builtinCore.erase(it); else ++it; }
    saveProfileSettings();
    emit coresChanged();
    emit gameDetailChanged();
    return {};
}

QString App::chooseBuiltinCore(const QString &system, const QString &id)
{
    const CoreInfo *c = CoreCatalog::byId(id);
    if (!c || c->system != system) return QStringLiteral("that core does not play this system");
    if (c->needsGpu) return QStringLiteral("this core needs the graphics card, which Hop-tunes cannot use yet");
    if (CoreInstall::installedPath(id).isEmpty()) return QStringLiteral("install it first");
    m_builtinCore.insert(system, id);
    saveProfileSettings();
    emit coresChanged();
    emit gameDetailChanged();
    return {};
}

QString App::emulatorsFile() const { return m_store.dirFor(m_profileId) + QStringLiteral("/emulators.json"); }

void App::loadEmulators()
{
    m_emulators.clear();
    QFile f(emulatorsFile());
    if (m_guest || m_profileId.isEmpty() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonObject e = it.value().toObject();
        if (gameSystemByKey(it.key()) && !e.value(QStringLiteral("program")).toString().isEmpty())
            m_emulators.insert(it.key(), Emulator{e.value(QStringLiteral("program")).toString(), e.value(QStringLiteral("template")).toString(),
                                                  jsonStrings(e.value(QStringLiteral("args")).toArray()), e.value(QStringLiteral("label")).toString()});
    }
}

void App::saveEmulators()
{
    if (m_guest || m_profileId.isEmpty()) return;
    QJsonObject o;
    for (auto it = m_emulators.cbegin(); it != m_emulators.cend(); ++it)
        o.insert(it.key(), QJsonObject{{QStringLiteral("program"), it.value().program}, {QStringLiteral("template"), it.value().tmpl},
                                       {QStringLiteral("args"), QJsonArray::fromStringList(it.value().args)}, {QStringLiteral("label"), it.value().label}});
    QSaveFile f(emulatorsFile());                                          // (this computer only: never exported, never imported)
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.commit();
}

QVariantMap App::emulatorFor(const QString &system) const
{
    QVariantMap m{{QStringLiteral("set"), false}, {QStringLiteral("program"), QString()}, {QStringLiteral("template"), QString()}, {QStringLiteral("problem"), QString()}};
    if (!m_emulators.contains(system)) return m;
    const Emulator &e = m_emulators[system];
    m[QStringLiteral("set")] = true; m[QStringLiteral("program")] = e.program; m[QStringLiteral("template")] = e.tmpl;
    m[QStringLiteral("args")] = e.args; m[QStringLiteral("label")] = e.label.isEmpty() ? e.program : e.label;
    m[QStringLiteral("problem")] = Launcher::problemWith(e.program);
    return m;
}

QVariantList App::emulatorPresets(const QString &system) const
{
    QVariantList out;
    for (const QVariantMap &p : Launcher::emulatorPresets(system)) out.append(p);
    return out;
}

QVariantList App::installedEmulators(const QString &system) const
{
    QVariantList out;
    for (const QVariantMap &e : Launcher::installedEmulators(system)) out.append(e);
    return out;
}

// What the person chose as an emulator, checked: a program they picked (or one the list found) and the words that go before the game's own.
QString App::checkedEmulator(const QVariantMap &emulator, QString *program, QStringList *args, QString *label)
{
    const QVariant raw = emulator.value(QStringLiteral("program"));
    const QUrl url = raw.toUrl();
    const QString canon = QFileInfo(url.isLocalFile() ? url.toLocalFile() : raw.toString()).canonicalFilePath();
    if (canon.isEmpty()) return QStringLiteral("that file is not there");
    const QString why = pickedProblem(canon);
    if (!why.isEmpty()) return why;
    const QStringList pre = emulator.value(QStringLiteral("args")).toStringList();
    if (pre.size() > 8) return QStringLiteral("that is a lot of arguments before the game");
    // a Flatpak emulator is `flatpak run <id>`: only that exact shape, with a valid id (so nothing else can be run through the flatpak program)
    if (QFileInfo(canon).fileName() == QLatin1String("flatpak")) {
        if (pre.size() != 2 || pre.first() != QLatin1String("run") || !Launcher::validFlatpakId(pre.last())) return QStringLiteral("a Flatpak emulator is started with its application id (flatpak run <id>)");
    } else if (!pre.isEmpty()) {
        for (const QString &a : pre) if (a.size() > 300) return QStringLiteral("an argument is too long");
    }
    *program = canon; *args = pre;
    *label = emulator.value(QStringLiteral("label")).toString().simplified().left(80);
    return {};
}

QString App::setEmulator(const QString &system, const QVariantMap &emulator, const QString &argumentTemplate)
{
    if (!profileReady() || m_guest) return QStringLiteral("a guest keeps nothing: open your profile first");
    if (Launcher::inSandbox() && !m_launchBackend) return Launcher::sandboxMessage();
    if (!gameSystemByKey(system)) return QStringLiteral("unknown system");
    QString program, label; QStringList args;
    const QString bad = checkedEmulator(emulator, &program, &args, &label);
    if (!bad.isEmpty()) return bad;
    bool ok = false; QString whyNot;
    Launcher::splitTemplate(argumentTemplate, QStringLiteral("/x"), &ok, &whyNot);
    if (!ok) return whyNot;
    m_emulators.insert(system, Emulator{program, argumentTemplate.trimmed().left(500), args, label});
    saveEmulators();
    emit gameDetailChanged();
    return {};
}

void App::clearEmulator(const QString &system)
{
    if (m_emulators.remove(system)) { saveEmulators(); emit gameDetailChanged(); }
}

QString App::testEmulator(const QString &system)
{
    if (!m_emulators.contains(system)) return QStringLiteral("no emulator chosen for this system yet");
    if (Launcher::inSandbox() && !m_launchBackend) return Launcher::sandboxMessage();
    const QString err = Launcher::launch(Launcher::Request{m_emulators[system].program, m_emulators[system].args, {}}, m_launchBackend);
    DiagLog::note(err.isEmpty() ? QStringLiteral("started an emulator on its own (test)") : QStringLiteral("could not start an emulator (test): %1").arg(err));
    return err;
}

QString App::setGameEmulator(const QString &path, const QVariantMap &emulator, const QString &argumentTemplate)
{
    if (!profileReady() || m_guest) return QStringLiteral("a guest keeps nothing: open your profile first");
    const GameListModel::Entry *e = m_games.entryForPath(path);
    if (!e || e->game.source != QLatin1String("rom")) return QStringLiteral("only a rom or disc image starts in an emulator");
    if (Launcher::inSandbox() && !m_launchBackend) return Launcher::sandboxMessage();
    QString program, label; QStringList args;
    const QString bad = checkedEmulator(emulator, &program, &args, &label);
    if (!bad.isEmpty()) return bad;
    bool ok = false; QString whyNot;
    Launcher::splitTemplate(argumentTemplate, QStringLiteral("/x"), &ok, &whyNot);
    if (!ok) return whyNot;
    m_gameLaunch.insert(path, GameLaunch{program, false, argumentTemplate.trimmed().left(500), args, label});
    saveGameLaunch();
    emit gameDetailChanged();
    return {};
}

void App::setGameLaunchAsk(const QString &path, bool ask)
{
    auto it = m_gameLaunch.find(path);
    if (it == m_gameLaunch.end() || it->ask == ask) return;
    it->ask = ask;
    saveGameLaunch();
    emit gameDetailChanged();
}

QString App::addGamesByUrls(const QVariantList &urls)
{
    if (!profileReady() || m_guest) return QStringLiteral("a guest keeps nothing: open your profile to add games");
    if (Launcher::inSandbox() && !m_launchBackend) return Launcher::sandboxMessage();
    QStringList left;
    int added = 0;
    for (const QVariant &v : urls) {
        QString badWhy;
        const QString raw = droppedLocalPath(v, &badWhy);
        if (raw.isEmpty()) { left << badWhy; continue; }
        const QFileInfo fi(raw);
        const QString shown = fi.fileName().isEmpty() ? raw : fi.fileName();
        const QString canon = fi.canonicalFilePath();
        if (canon.isEmpty()) { left << shown + QStringLiteral(": that file is not there"); continue; }
        const QString why = pickedProblem(canon);
        if (!why.isEmpty()) { left << shown + QStringLiteral(": ") + why; continue; }
        bool have = false;
        for (auto it = m_gameLaunch.cbegin(); it != m_gameLaunch.cend(); ++it) if (it.value().program == canon && m_games.entryForPath(it.key())) have = true;
        if (have) { left << shown + QStringLiteral(": already on the shelf"); continue; }
        QString gamePath;
        const QString err = addManualGameImpl(friendlyProgramName(canon).isEmpty() ? shown : friendlyProgramName(canon), QString(), &gamePath);
        if (!err.isEmpty()) { left << shown + QStringLiteral(": ") + err; continue; }
        m_gameLaunch.insert(gamePath, GameLaunch{canon, true, {}, {}, {}});
        ++added;
    }
    if (added > 0) { saveGameLaunch(); emit gameDetailChanged(); }
    return left.join(QStringLiteral("\n"));
}

QString App::setProgramIcon(const QString &id, const QUrl &image)
{
    if (m_guest || m_profileId.isEmpty()) return QStringLiteral("a guest keeps nothing: open your profile first");
    Program *prog = nullptr;
    for (Program &p : m_programs) if (p.id == id) prog = &p;
    if (!prog) return QStringLiteral("that program is no longer on the page");
    const QString file = image.isLocalFile() ? image.toLocalFile() : image.toString();
    const QFileInfo fi(file);
    if (!fi.isFile()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (fi.size() > 40 * 1024 * 1024) return QStringLiteral("that picture is too large (over 40 MB)");
    QImageReader reader(file);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (sz.isValid() && qint64(sz.width()) * sz.height() > 120'000'000) return QStringLiteral("that picture is too large");
    QImage img = reader.read();
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (img.width() > 256 || img.height() > 256) img = img.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QDir().mkpath(programIconDir());
    const QString name = id + QStringLiteral("-") + QString::number(QDateTime::currentMSecsSinceEpoch(), 36) + QStringLiteral(".png");   // (a new name each time, so the page shows the new one)
    const QString out = programIconDir() + QLatin1Char('/') + name;
    if (!img.save(out, "PNG")) return QStringLiteral("could not save the picture");
    QFile::setPermissions(out, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!prog->icon.isEmpty()) QFile::remove(programIconDir() + QLatin1Char('/') + prog->icon);
    prog->icon = name;
    savePrograms();
    emit programsChanged();
    return {};
}

void App::clearProgramIcon(const QString &id)
{
    for (Program &p : m_programs) if (p.id == id && !p.icon.isEmpty()) {
        QFile::remove(programIconDir() + QLatin1Char('/') + p.icon);
        p.icon.clear();
        savePrograms();
        emit programsChanged();
        return;
    }
}

void App::removeProgram(const QString &id)
{
    for (int i = 0; i < m_programs.size(); ++i) if (m_programs.at(i).id == id) {
        if (!m_programs.at(i).icon.isEmpty()) QFile::remove(programIconDir() + QLatin1Char('/') + m_programs.at(i).icon);
        m_programs.removeAt(i);                                            // (only the entry: the program and its files are not touched)
        savePrograms();
        emit programsChanged();
        return;
    }
}

QString App::launchProgram(const QString &id)
{
    for (const Program &p : m_programs) if (p.id == id) {
        const QString problem = programsProblem();
        if (!problem.isEmpty()) return problem;
        const QString err = Launcher::launch(Launcher::Request{p.path, {}, {}}, m_launchBackend);
        DiagLog::note(err.isEmpty() ? QStringLiteral("launched a program from the apps page") : QStringLiteral("could not launch a program from the apps page: %1").arg(err));
        return err;
    }
    return QStringLiteral("that program is no longer on the page");
}

QString App::appsFolderDir() const { return m_store.dirFor(m_profileId) + QStringLiteral("/apps-folders"); }

QString App::appsFolderPictureUrl(const QString &file) const
{
    static const QRegularExpression ok(QStringLiteral("^[a-z0-9._-]{1,80}$"));
    if (file.isEmpty() || m_guest || m_profileId.isEmpty() || !ok.match(file).hasMatch()) return {};
    const QString path = appsFolderDir() + QLatin1Char('/') + file;
    return QFile::exists(path) ? QUrl::fromLocalFile(path).toString() : QString();
}

QString App::setAppsFolderPicture(const QString &folderId, const QUrl &image)
{
    if (m_guest || m_profileId.isEmpty()) return QStringLiteral("a guest keeps nothing: open your profile to give a folder a picture");
    if (m_appsLayout.folder(folderId).isEmpty()) return QStringLiteral("that folder no longer exists");
    const QString path = image.isLocalFile() ? image.toLocalFile() : image.toString();
    const QFileInfo fi(path);
    if (!fi.isFile()) return QStringLiteral("that file could not be found");
    if (fi.size() > 40LL * 1024 * 1024) return QStringLiteral("that picture is too big (over 40 MB)");
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (sz.isValid() && qint64(sz.width()) * sz.height() > 120LL * 1000 * 1000) return QStringLiteral("that picture is too big (over 120 megapixels)");
    QImage img = reader.read();
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    const int side = qMin(img.width(), img.height());                  // the middle square, small: it is only ever drawn as a tile
    img = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side).scaled(320, 320, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage rounded(320, 320, QImage::Format_ARGB32_Premultiplied);       // rounded corners are part of the copy, so the tile can show it as it is
    rounded.fill(Qt::transparent);
    {
        QPainter pt(&rounded);
        pt.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(0, 0, 320, 320), 58, 58);
        pt.setClipPath(clip);
        pt.drawImage(0, 0, img);
    }
    QDir().mkpath(appsFolderDir());
    const QString name = QStringLiteral("fp") + QString::number(QDateTime::currentMSecsSinceEpoch()) + QStringLiteral(".png");
    const QString file = appsFolderDir() + QLatin1Char('/') + name;
    if (!rounded.save(file, "PNG")) return QStringLiteral("could not save the picture");
    QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!m_appsLayout.setFolderPictureFile(folderId, name)) { QFile::remove(file); return QStringLiteral("could not use that picture"); }
    return {};
}

void App::removeAppsFolderPicture(const QString &folderId) { m_appsLayout.setFolderPictureFile(folderId, QString()); }

QString App::appsBgDir() const { return m_store.dirFor(m_profileId) + QStringLiteral("/apps-backgrounds"); }

QVariantList App::appsBackgrounds() const
{
    QVariantList out;
    for (const AppsBg &b : m_appsBgs)
        out << QVariantMap{{QStringLiteral("id"), b.id}, {QStringLiteral("url"), QUrl::fromLocalFile(appsBgDir() + QLatin1Char('/') + b.id + QStringLiteral(".jpg")).toString()}, {QStringLiteral("luma"), b.luma}};
    return out;
}

void App::setAppsDim(int percent)
{
    const int v = qBound(0, percent, 60);
    if (v == m_appsDim) return;
    m_appsDim = v;
    saveProfileSettings();
    emit appsBackgroundChanged();
}

void App::setGamesDim(int percent)
{
    const int v = qBound(0, percent, 60);
    if (v == m_gamesDim) return;
    m_gamesDim = v;
    saveProfileSettings();
    emit appsBackgroundChanged();
}

namespace {

double relativeLuminance(const QColor &c)
{
    auto f = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
}

double contrastBetween(const QColor &a, const QColor &b)
{
    double l1 = relativeLuminance(a), l2 = relativeLuminance(b);
    if (l1 < l2) std::swap(l1, l2);
    return (l1 + 0.05) / (l2 + 0.05);
}

constexpr double kMinContrast = 3.5;     // a text colour must be at least this far from every colour behind it (white on black is 21, the same colour is 1)

QString areaWords(const QString &area)
{
    static const QHash<QString, QString> w = {{QStringLiteral("sections"), QStringLiteral("section names")}, {QStringLiteral("tabs"), QStringLiteral("tabs")},
        {QStringLiteral("subtabs"), QStringLiteral("small tabs")}, {QStringLiteral("artists"), QStringLiteral("artist list")},
        {QStringLiteral("details"), QStringLiteral("albums and songs")}, {QStringLiteral("player"), QStringLiteral("player bar")}};
    return w.value(area, area);
}

} // namespace

QList<QColor> App::backdropColors(const QString &bg, int dim) const
{
    const bool light = lightTheme();
    if (bg.isEmpty()) return {QColor(light ? "#f4f4f6" : "#111113")};
    if (bg.startsWith(QLatin1Char('#'))) return {QColor::fromString(bg)};
    if (bg.startsWith(QLatin1String("grad:"))) {
        const QStringList two = bg.mid(5).split(QLatin1Char(','));
        if (two.size() == 2) return {QColor::fromString(two[0]), QColor::fromString(two[1])};
    }
    if (bg.startsWith(QLatin1String("photo:"))) {
        const QString id = bg.mid(6);
        for (const AppsBg &b : std::as_const(m_appsBgs))
            if (b.id == id) { const double l = qBound(0.0, b.luma * (1.0 - dim / 100.0), 1.0); return {QColor::fromRgbF(l, l, l)}; }    // (a picture: its average, darkened by the dim)
    }
    return {QColor(light ? "#f4f4f6" : "#111113")};
}

QString App::firstClash(const QVariantMap &colors, const QString &bg, int dim) const
{
    const QList<QColor> behind = backdropColors(bg, dim);
    const QColor themeText = lightTheme() ? QColor("#1a1a1e") : QColor("#e9e9ec");
    for (const QString &area : textColorAreas()) {
        const QString v = colors.value(area).toString();
        for (const QColor &b : behind) {
            if (isMovingStyle(v)) {               // the rainbow, fire and blue fire show on clearly dark or clearly light, not in the muddy middle
                const double l = relativeLuminance(b);
                if (l > 0.10 && l < 0.45) return area;
            } else {
                const QColor text = v.isEmpty() ? themeText : QColor::fromString(v);
                if (contrastBetween(text, b) < kMinContrast) return area;
            }
        }
    }
    return {};
}

double App::backdropLuma() const
{
    const QList<QColor> behind = backdropColors(m_mainBg, m_mainDim);
    double sum = 0;
    for (const QColor &c : behind) sum += relativeLuminance(c);
    return behind.isEmpty() ? 0.0 : sum / behind.size();
}

bool App::textColorAllowed(const QString &area, const QString &value) const
{
    if (!textColorAreas().contains(area)) return false;
    QVariantMap cand = m_textColors;
    const QString v = value.trimmed().toLower();
    if (v.isEmpty()) cand.remove(area); else cand.insert(area, v);
    return firstClash(cand, m_mainBg, m_mainDim) != area;
}

bool App::backgroundAllowed(const QString &value) const
{
    return validMainBackground(value.trimmed()) && firstClash(m_textColors, value.trimmed(), m_mainDim).isEmpty();
}

void App::enforceLook()
{
    QStringList put;
    // the theme's own text on this background: if it would not show (a light colour chosen, then the dark theme), the background goes back to the theme's own
    if (!m_mainBg.isEmpty() && !firstClash({}, m_mainBg, m_mainDim).isEmpty()) { m_mainBg.clear(); put << QStringLiteral("the background went back to the theme's own: the text would not show on it"); }
    for (const QString &area : textColorAreas()) {
        if (!m_textColors.contains(area)) continue;
        QVariantMap only; only.insert(area, m_textColors.value(area));
        if (firstClash(only, m_mainBg, m_mainDim).isEmpty()) continue;
        m_textColors.remove(area);
        put << QStringLiteral("the %1 text went back to the theme's colour: it would not show on this background").arg(areaWords(area));
    }
    m_lookProblem = put.join(QStringLiteral("; "));
    if (!put.isEmpty()) saveProfileSettings();
    emit lookChanged();
}

const QStringList &App::textColorAreas()
{
    // the six parts of the window the person can colour: the big section names, the tabs under them, the small tabs (artists, albums, ...),
    // the artist list, the albums and songs next to it, and the player bar
    static const QStringList areas = {QStringLiteral("sections"), QStringLiteral("tabs"), QStringLiteral("subtabs"), QStringLiteral("artists"),
                                      QStringLiteral("details"), QStringLiteral("player")};
    return areas;
}

bool App::setTextColor(const QString &area, const QString &value)
{
    if (!textColorAreas().contains(area)) return false;
    const QString v = value.trimmed().toLower();
    const QVariantMap before = m_textColors;
    if (v.isEmpty()) m_textColors.remove(area);
    else if (isMovingStyle(v)) m_textColors.insert(area, v);
    else if (v.startsWith(QLatin1Char('#')) && QColor::isValidColorName(v)) m_textColors.insert(area, QColor::fromString(v).name());
    else { m_textColors = before; return false; }
    if (firstClash(m_textColors, m_mainBg, m_mainDim) == area) {       // the hard rule: text that blends into what is behind it is never accepted
        m_textColors = before;
        m_lookProblem = QStringLiteral("that colour is too close to what is behind the %1 text, so it would not show. pick a lighter or a darker one.").arg(areaWords(area));
        emit lookChanged();
        return false;
    }
    m_lookProblem.clear();
    saveProfileSettings();
    emit lookChanged();
    return true;
}

void App::resetTextColors()
{
    if (m_textColors.isEmpty()) return;
    m_textColors.clear();
    m_lookProblem.clear();
    saveProfileSettings();
    emit lookChanged();
}

bool App::validMainBackground(const QString &v) const
{
    if (v.isEmpty()) return true;
    if (v.startsWith(QLatin1Char('#'))) return QColor::isValidColorName(v);
    if (v.startsWith(QLatin1String("grad:"))) {
        const QStringList two = v.mid(5).split(QLatin1Char(','));
        return two.size() == 2 && QColor::isValidColorName(two[0]) && QColor::isValidColorName(two[1]);
    }
    if (v.startsWith(QLatin1String("photo:"))) {
        const QString id = v.mid(6);
        for (const AppsBg &b : std::as_const(m_appsBgs)) if (b.id == id) return true;
    }
    return false;
}

bool App::setMainBackground(const QString &value)
{
    const QString v = value.trimmed();
    if (!validMainBackground(v)) return false;
    if (v == m_mainBg) return true;
    const QString clash = firstClash(m_textColors, v, m_mainDim);
    if (!clash.isEmpty()) {                                           // the hard rule: a background that swallows some text is never accepted
        m_lookProblem = QStringLiteral("that background would hide the %1 text. pick another background, or change that text colour first.").arg(areaWords(clash));
        emit lookChanged();
        return false;
    }
    m_lookProblem.clear();
    m_mainBg = v;
    saveProfileSettings();
    emit lookChanged();
    return true;
}

QString App::addMainBackground(const QUrl &image)
{
    const QString keepApps = m_appsBg, keepGames = m_gamesBg;
    const int before = m_appsBgs.size();
    const QString err = addAppsBackground(image);
    if (!err.isEmpty() || m_appsBgs.size() == before) return err;
    const QString added = QLatin1String("photo:") + m_appsBg;       // (the new picture is the one just added)
    m_appsBg = keepApps; m_gamesBg = keepGames;        // the apps grid and the games menu keep their own picks
    const QString clash = firstClash(m_textColors, added, m_mainDim);
    QString note;
    if (clash.isEmpty()) { m_mainBg = added; m_lookProblem.clear(); }
    else {                                              // kept with the other pictures, but not put behind a text it would swallow
        note = QStringLiteral("the picture is saved, but it is not used as the background: it would hide the %1 text. dim it or pick another text colour first.").arg(areaWords(clash));
        m_lookProblem = note;
    }
    saveProfileSettings();
    emit appsBackgroundChanged();
    emit lookChanged();
    return note;
}

void App::setMainDim(int percent)
{
    const int v = qBound(0, percent, 60);
    if (v == m_mainDim) return;
    const QString clash = firstClash(m_textColors, m_mainBg, v);
    if (!clash.isEmpty() || !firstClash({}, m_mainBg, v).isEmpty()) {   // the hard rule again: a dim that makes the text vanish is never accepted
        m_lookProblem = QStringLiteral("that dimming would hide some of the text on this picture.");
        emit lookChanged();
        return;
    }
    m_lookProblem.clear();
    m_mainDim = v;
    saveProfileSettings();
    emit lookChanged();
}

void App::setAppsTileSize(int size)
{
    const int v = qBound(1, size, 3);
    if (v == m_appsTileSize) return;
    m_appsTileSize = v;
    saveProfileSettings();
    emit tileSizeChanged();
}

void App::setGamesTileSize(int size)
{
    const int v = qBound(1, size, 3);
    if (v == m_gamesTileSize) return;
    m_gamesTileSize = v;
    saveProfileSettings();
    emit tileSizeChanged();
}

QObject *App::recompLayout(const QString &section)
{
    QObject *o = section == QLatin1String("installed") ? &m_recompLayouts[1] : &m_recompLayouts[0];
    QQmlEngine::setObjectOwnership(o, QQmlEngine::CppOwnership);     // (a member of this object: the script engine must never delete it)
    return o;
}

void App::setRecompsShelfMode(const QString &mode)
{
    const QString m = (mode == QLatin1String("bookshelf") || mode == QLatin1String("menu")) ? mode : QStringLiteral("covers");
    if (m == m_recompsShelfMode) return;
    m_recompsShelfMode = m;
    saveProfileSettings();
    emit recompsShelfModeChanged();
}

void App::setRecompsDim(int percent)
{
    const int v = qBound(0, percent, 60);
    if (v == m_recompsDim) return;
    m_recompsDim = v;
    saveProfileSettings();
    emit appsBackgroundChanged();
}

void App::setRecompsTileSize(int size)
{
    const int v = qBound(1, size, 3);
    if (v == m_recompsTileSize) return;
    m_recompsTileSize = v;
    saveProfileSettings();
    emit tileSizeChanged();
}

void App::setRecompsBackground(const QString &id)
{
    bool known = id.isEmpty();
    for (const AppsBg &b : std::as_const(m_appsBgs)) if (b.id == id) known = true;
    if (!known || id == m_recompsBg) return;
    m_recompsBg = id;
    saveProfileSettings();
    emit appsBackgroundChanged();
}

QString App::addRecompsBackground(const QUrl &image)
{
    const QString keepApps = m_appsBg;
    const int before = m_appsBgs.size();
    const QString err = addAppsBackground(image);
    if (!err.isEmpty() || m_appsBgs.size() == before) return err;
    m_recompsBg = m_appsBg;
    m_appsBg = keepApps;
    saveProfileSettings();
    emit appsBackgroundChanged();
    return {};
}

void App::setGamesBackground(const QString &id)
{
    bool known = id.isEmpty();
    for (const AppsBg &b : std::as_const(m_appsBgs)) if (b.id == id) known = true;
    if (!known || id == m_gamesBg) return;
    m_gamesBg = id;
    saveProfileSettings();
    emit appsBackgroundChanged();
}

QString App::addGamesBackground(const QUrl &image)
{
    const QString keepApps = m_appsBg;
    const int before = m_appsBgs.size();
    const QString err = addAppsBackground(image);
    if (!err.isEmpty() || m_appsBgs.size() == before) return err;
    m_gamesBg = m_appsBg;            // (the new picture is the one just added)
    m_appsBg = keepApps;
    saveProfileSettings();
    emit appsBackgroundChanged();
    return {};
}

void App::setAppsBackground(const QString &id)
{
    bool known = id.isEmpty();
    for (const AppsBg &b : std::as_const(m_appsBgs)) if (b.id == id) known = true;
    if (!known || id == m_appsBg) return;
    m_appsBg = id;
    saveProfileSettings();
    emit appsBackgroundChanged();
}

QString App::addAppsBackground(const QUrl &image)
{
    if (m_guest || m_profileId.isEmpty()) return QStringLiteral("a guest keeps nothing: open your profile to add pictures");
    if (m_appsBgs.size() >= kMaxAppsBackgrounds) return QStringLiteral("that is the most pictures you can keep (%1): remove one first").arg(kMaxAppsBackgrounds);
    const QString path = image.isLocalFile() ? image.toLocalFile() : image.toString();
    const QFileInfo fi(path);
    if (!fi.isFile()) return QStringLiteral("that file could not be found");
    if (fi.size() > 40LL * 1024 * 1024) return QStringLiteral("that picture is too big (over 40 MB)");
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (sz.isValid() && qint64(sz.width()) * sz.height() > 120LL * 1000 * 1000) return QStringLiteral("that picture is too big (over 120 megapixels)");
    QImage img = reader.read();
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (img.width() > 2560 || img.height() > 1600) img = img.scaled(2560, 1600, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    // how bright it is (a 24x24 average), so the grid can pick dark or light glass for it
    const QImage tiny = img.scaled(24, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    double sum = 0;
    for (int y = 0; y < tiny.height(); ++y) for (int x = 0; x < tiny.width(); ++x) { const QRgb p = tiny.pixel(x, y); sum += (0.2126 * qRed(p) + 0.7152 * qGreen(p) + 0.0722 * qBlue(p)) / 255.0; }
    const double luma = sum / (tiny.width() * tiny.height());
    QDir().mkpath(appsBgDir());
    const QString id = QStringLiteral("bg") + QString::number(QDateTime::currentMSecsSinceEpoch());
    const QString file = appsBgDir() + QLatin1Char('/') + id + QStringLiteral(".jpg");
    if (!img.convertToFormat(QImage::Format_RGB32).save(file, "JPG", 88)) return QStringLiteral("could not save the picture");
    QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    m_appsBgs.append({id, luma});
    m_appsBg = id;
    saveProfileSettings();
    emit appsBackgroundChanged();
    return {};
}

void App::removeAppsBackground(const QString &id)
{
    for (int i = 0; i < m_appsBgs.size(); ++i) {
        if (m_appsBgs.at(i).id != id) continue;
        QFile::remove(appsBgDir() + QLatin1Char('/') + id + QStringLiteral(".jpg"));
        m_appsBgs.removeAt(i);
        if (m_appsBg == id) m_appsBg.clear();
        if (m_gamesBg == id) m_gamesBg.clear();
        if (m_recompsBg == id) m_recompsBg.clear();
        if (m_mainBg == QLatin1String("photo:") + id) m_mainBg.clear();
        saveProfileSettings();
        emit lookChanged();
        emit appsBackgroundChanged();
        return;
    }
}

void App::setAppsEnabled(bool on)
{
    if (on == m_appsEnabled) return;
    m_appsEnabled = on;
#ifdef HOPTUNES_NET_APPS
    if (!on) { m_dock.stop(); m_kick.close(); m_da.close(); m_archive.close(); m_lunduke.close(); m_reader.stop(); }   // switching apps off drops any connection (and the stream window)
#endif
    saveProfileSettings();
    emit appsEnabledChanged();
}

void App::installImageProviders(QQmlEngine *engine)
{
#ifdef HOPTUNES_NET_APPS
    engine->addImageProvider(QStringLiteral("kick"), new KickImageProvider(&m_appNet));
    engine->addImageProvider(QStringLiteral("deviantart"), new KickImageProvider(&m_appNet, QStringLiteral("deviantart")));
    engine->addImageProvider(QStringLiteral("archive"), new KickImageProvider(&m_appNet, QStringLiteral("archive")));
    engine->addImageProvider(QStringLiteral("recomps"), new KickImageProvider(&m_appNet, QStringLiteral("recomps")));
    engine->addImageProvider(QStringLiteral("steamgriddb"), new KickImageProvider(&m_appNet, QStringLiteral("steamgriddb")));
#else
    Q_UNUSED(engine)
#endif
}

bool App::streamAllowed(const QString &app, const QString &url) const
{
#ifdef HOPTUNES_NET_APPS
    return AppNet::streamUrlAllowed(app, QUrl(url));
#else
    Q_UNUSED(app) Q_UNUSED(url)
    return false;
#endif
}

void App::setAppNetAllowed(const QString &app, bool on)
{
    if ((app != QLatin1String("kick") && app != QLatin1String("deviantart") && app != QLatin1String("archive") && app != QLatin1String("lunduke") && app != QLatin1String("recomps") && app != QLatin1String("steamgriddb") && app != QLatin1String("ai") && app != QLatin1String("cores") && app != QLatin1String("updates")) || on == m_netAllowed.contains(app)) return;
    if (on) m_netAllowed.insert(app); else m_netAllowed.remove(app);
#ifdef HOPTUNES_NET_APPS
    if (!on) { if (app == QLatin1String("kick")) { m_dock.stop(); m_kick.close(); } else if (app == QLatin1String("archive")) m_archive.close(); else if (app == QLatin1String("lunduke")) { m_lunduke.close(); m_reader.stop(); } else if (app == QLatin1String("recomps")) m_recomps.close(); else if (app == QLatin1String("steamgriddb")) m_gridDb.close(); else if (app == QLatin1String("ai")) m_notesy.cancelDownload(); else if (app == QLatin1String("cores")) m_cores.cancel(); else if (app == QLatin1String("updates")) m_updates.cancel(); else m_da.close(); }
    m_appNet.setAllowed(app, on);
#endif
    saveProfileSettings();                    // (guests keep nothing: this holds for the session only)
    emit appNetChanged();
}

void App::closeVideoPlayer(qint64 positionMs, qint64 durationMs)
{
    saveVideoProgress(positionMs, durationMs);
    m_videoPlayerOpen = false;
    m_videoPlayerPath.clear();
    emit videoPlayerChanged(); emit myVideoCommentsChanged();
}

void App::saveVideoProgress(qint64 positionMs, qint64 durationMs)
{
    if (m_db.isOpen() && !m_videoPlayerPath.isEmpty() && positionMs > 0) {
        m_db.setVideoProgress(m_videoPlayerPath, positionMs, durationMs);
        // Watched to (nearly) the end: remember it as watched; the resume position is forgotten then.
        if (durationMs > 0 && positionMs >= durationMs - 5000 && !m_played.contains(m_videoPlayerPath)) {
            m_played.insert(m_videoPlayerPath);
            m_db.setItemPlayed(m_videoPlayerPath, true);
        }
        if (m_videoPlayerPath == m_detailPath) emit videoDetailChanged();
    }
}

// ---- movie details: filled in by the user, saved per profile ------------------------------------------

namespace {

const QStringList kVideoFields = {QStringLiteral("title"),    QStringLiteral("year"),     QStringLiteral("rating"),
                                  QStringLiteral("score"),    QStringLiteral("tagline"),  QStringLiteral("overview"),
                                  QStringLiteral("genre"),    QStringLiteral("director"), QStringLiteral("writers"),
                                  QStringLiteral("studio"),   QStringLiteral("tags")};

QString hoursMinutes(qint64 ms)
{
    const qint64 mins = (ms + 30'000) / 60'000;
    if (mins >= 60) return QStringLiteral("%1h %2m").arg(mins / 60).arg(mins % 60);
    return QStringLiteral("%1m").arg(qMax<qint64>(1, mins));
}

} // namespace

int App::videoDetailRow() const
{
    if (m_detailPath.isEmpty()) return -1;
    const QList<Video> &vs = m_videos.videos();
    for (int i = 0; i < vs.size(); ++i) if (vs[i].path == m_detailPath) return i;
    return -1;
}

QVariantMap App::buildVideoDetail(const QString &path) const
{
    QVariantMap d;
    if (path.isEmpty()) return d;
    const QList<Video> &vs = m_videos.videos();
    int row = -1;
    for (int i = 0; i < vs.size(); ++i) if (vs[i].path == path) { row = i; break; }
    const Video *v = row >= 0 ? &vs[row] : nullptr;   // a file opened from outside the library has no row
    d[QStringLiteral("row")] = row;
    d[QStringLiteral("path")] = path;
    d[QStringLiteral("category")] = categoryOfVideo(path);
    d[QStringLiteral("fileName")] = v ? v->displayTitle() : QFileInfo(path).completeBaseName();
    d[QStringLiteral("thumb")] = v && !v->thumb.isEmpty() ? QUrl::fromLocalFile(v->thumb).toString() : QString();
    d[QStringLiteral("customThumb")] = v && v->customThumb;
    d[QStringLiteral("resolution")] = v ? VideoListModel::resolutionBadge(v->width, v->height) : QString();
    d[QStringLiteral("width")] = v ? v->width : 0;
    d[QStringLiteral("height")] = v ? v->height : 0;
    d[QStringLiteral("codec")] = v ? v->codec.toUpper() : QString();
    d[QStringLiteral("hdr")] = v && v->hdr;
    d[QStringLiteral("container")] = v ? v->container.toUpper() : QString();
    d[QStringLiteral("length")] = v && v->durationMs > 0 ? hoursMinutes(v->durationMs) : QString();
    d[QStringLiteral("size")] = v ? SectionListModel::formatSize(v->size) : QString();
    const VideoProgress p = m_db.isOpen() ? m_db.videoProgress(path) : VideoProgress{};
    d[QStringLiteral("resumeText")] = p.positionMs > 0 ? TrackListModel::formatDuration(p.positionMs) : QString();
    d[QStringLiteral("played")] = m_played.contains(path);

    const QJsonObject mo = m_videoMeta.value(path);
    QVariantMap meta;
    for (const QString &k : kVideoFields) meta[k] = mo.value(k).toString();
    d[QStringLiteral("meta")] = meta;
    QVariantList cast;
    for (const QJsonValue &c : mo.value(QStringLiteral("cast")).toArray()) {
        const QJsonObject co = c.toObject();
        const QString photo = co.value(QStringLiteral("photo")).toString();
        cast.append(QVariantMap{{QStringLiteral("name"), co.value(QStringLiteral("name")).toString()},
                                {QStringLiteral("role"), co.value(QStringLiteral("role")).toString()},
                                {QStringLiteral("photo"), photo.isEmpty() || !QFile::exists(photo) ? QString() : QUrl::fromLocalFile(photo).toString()}});
    }
    d[QStringLiteral("cast")] = cast;
    return d;
}

void App::openVideoDetail(int row)
{
    if (row < 0 || row >= m_videos.count()) return;
    m_detailPath = m_videos.videos()[row].path;
    emit videoDetailChanged();
}

void App::closeVideoDetail()
{
    if (m_detailPath.isEmpty()) return;
    m_detailPath.clear();
    emit videoDetailChanged();
}

// Writes this video's details; an object with nothing filled in is removed altogether.
void App::saveVideoMeta(const QString &path)
{
    QJsonObject &o = m_videoMeta[path];
    for (const QString &k : kVideoFields) if (o.value(k).toString().trimmed().isEmpty()) o.remove(k);
    if (o.value(QStringLiteral("cast")).toArray().isEmpty()) o.remove(QStringLiteral("cast"));
    if (o.isEmpty()) {
        m_videoMeta.remove(path);
        if (m_db.isOpen()) m_db.setVideoMeta(path, QString());
    } else if (m_db.isOpen()) {
        m_db.setVideoMeta(path, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
    }
    emit videoDetailChanged();
    if (path == m_videoPlayerPath) emit videoPlayerChanged();   // the player shows these details too
}

void App::setVideoField(const QString &key, const QString &value)
{
    if (m_detailPath.isEmpty() || !kVideoFields.contains(key)) return;
    const QString v = value.trimmed();
    if (m_videoMeta.value(m_detailPath).value(key).toString() == v) return;   // nothing changed: no write
    m_videoMeta[m_detailPath].insert(key, v);
    saveVideoMeta(m_detailPath);
    if (key == QLatin1String("title")) reloadVideos();   // the grid shows the title typed here
}

void App::addCastMember()
{
    if (m_detailPath.isEmpty()) return;
    QJsonObject &o = m_videoMeta[m_detailPath];
    QJsonArray cast = o.value(QStringLiteral("cast")).toArray();
    cast.append(QJsonObject{{QStringLiteral("name"), QString()}, {QStringLiteral("role"), QString()}});
    o.insert(QStringLiteral("cast"), cast);
    // An empty row is kept so the user can type into it; it is dropped again only by "remove".
    if (m_db.isOpen()) m_db.setVideoMeta(m_detailPath, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
    emit videoDetailChanged();
}

void App::setCastMember(int index, const QString &name, const QString &role)
{
    if (m_detailPath.isEmpty()) return;
    QJsonObject &o = m_videoMeta[m_detailPath];
    QJsonArray cast = o.value(QStringLiteral("cast")).toArray();
    if (index < 0 || index >= cast.size()) return;
    QJsonObject c = cast[index].toObject();
    if (c.value(QStringLiteral("name")).toString() == name.trimmed() && c.value(QStringLiteral("role")).toString() == role.trimmed()) return;
    c[QStringLiteral("name")] = name.trimmed();
    c[QStringLiteral("role")] = role.trimmed();
    cast[index] = c;
    o.insert(QStringLiteral("cast"), cast);
    if (m_db.isOpen()) m_db.setVideoMeta(m_detailPath, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
    emit videoDetailChanged();
}

void App::removeCastMember(int index)
{
    if (m_detailPath.isEmpty()) return;
    QJsonObject &o = m_videoMeta[m_detailPath];
    QJsonArray cast = o.value(QStringLiteral("cast")).toArray();
    if (index < 0 || index >= cast.size()) return;
    const QString photo = cast[index].toObject().value(QStringLiteral("photo")).toString();
    if (!photo.isEmpty()) QFile::remove(photo);
    cast.removeAt(index);
    o.insert(QStringLiteral("cast"), cast);
    saveVideoMeta(m_detailPath);
}

QString App::setCastPhoto(int index, const QUrl &image)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    if (m_detailPath.isEmpty()) return QStringLiteral("no movie open");
    QJsonObject &o = m_videoMeta[m_detailPath];
    QJsonArray cast = o.value(QStringLiteral("cast")).toArray();
    if (index < 0 || index >= cast.size()) return QStringLiteral("no such person");
    QImage img(image.isLocalFile() ? image.toLocalFile() : image.toString());
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (img.width() > 600 || img.height() > 600) img = img.scaled(600, 600, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QString dir = m_store.dirFor(m_profileId) + QStringLiteral("/video-cast");
    QDir().mkpath(dir);
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(m_detailPath.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString path = dir + QLatin1Char('/') + hash + QLatin1Char('_') + QString::number(QDateTime::currentMSecsSinceEpoch()) + QStringLiteral(".jpg");
    if (!img.save(path, "JPG", 85)) return QStringLiteral("could not save the picture");
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QJsonObject c = cast[index].toObject();
    const QString old = c.value(QStringLiteral("photo")).toString();
    if (!old.isEmpty()) QFile::remove(old);
    c[QStringLiteral("photo")] = path;
    cast[index] = c;
    o.insert(QStringLiteral("cast"), cast);
    if (m_db.isOpen()) m_db.setVideoMeta(m_detailPath, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
    emit videoDetailChanged();
    return {};
}

void App::toggleVideoWatched()
{
    if (m_detailPath.isEmpty() || !m_db.isOpen()) return;
    const bool now = !m_played.contains(m_detailPath);
    if (now) {
        m_played.insert(m_detailPath);
        m_db.setVideoProgress(m_detailPath, 1, 1);   // at the end: drops any resume position
    } else {
        m_played.remove(m_detailPath);
    }
    m_db.setItemPlayed(m_detailPath, now);
    emit videoDetailChanged();
}

void App::applySearch()
{
    // The raw (never-overridden) title, so re-selection below matches correctly even when
    // this album has a profile display-title override (see applyAlbumOverrides).
    const Album *keptAlbum = m_artistAlbums.at(m_selAlbum);
    const QString keepArtist = selectedArtistName(), keepAlbum = keptAlbum ? keptAlbum->title : QString();
    const QStringList tokens = searchTokens(m_search);
    if (tokens.isEmpty()) {
        m_songs.setTracks(m_library);
    } else {
        QList<Track> hits;
        for (const Track &t : m_library)
            if (matchesSearch(t, tokens)) hits.append(t);
        m_songs.setTracks(hits);
    }
    m_collection.build(m_songs.tracks(), artistMap());
    m_artists.setArtists(m_collection.artists());
    QList<Album> all;
    for (const Artist &ar : m_collection.artists())
        for (int i : ar.albumIndices) all.append(m_collection.albums()[i]);
    applyAlbumOverrides(all);
    m_allAlbums.setAlbums(all);
    emit libraryChanged();
    applySelection(keepArtist, keepAlbum);
}

void App::setSearchText(const QString &text)
{
    if (text == m_search) return;
    m_search = text;
    emit searchChanged();
    applySearch();
}

QList<Track> App::albumTracks(const Album &a) const
{
    QList<Track> out;
    for (int row : a.trackRows) out.append(m_songs.tracks()[row]);
    const QStringList order = m_db.albumTrackOrder(a.artist + kRefSep + a.title);
    if (order.isEmpty()) return out;
    // Profile's manual order first (paths that still exist), then anything new or missing
    // from that saved order, in its natural (tag-derived) position — never dropped.
    QHash<QString, Track> byPath;
    for (const Track &t : out) byPath.insert(t.path, t);
    QList<Track> reordered;
    QSet<QString> placed;
    for (const QString &p : order) {
        const auto it = byPath.constFind(p);
        if (it == byPath.constEnd()) continue;
        reordered.append(it.value());
        placed.insert(p);
    }
    for (const Track &t : out)
        if (!placed.contains(t.path)) reordered.append(t);
    return reordered;
}

void App::applyAlbumOverrides(QList<Album> &albums) const
{
    if (m_albumOverrides.isEmpty()) return;
    for (Album &a : albums) {
        const auto it = m_albumOverrides.constFind(a.artist + kRefSep + a.title);
        if (it == m_albumOverrides.constEnd()) continue;
        a.displayTitle = it->title;
        a.displayArt = it->art;
    }
}

void App::applySelection(const QString &artistName, const QString &albumTitle)
{
    const auto &artists = m_collection.artists();
    int ar = artists.isEmpty() ? -1 : 0;
    for (int i = 0; i < artists.size(); ++i)
        if (artists[i].name == artistName) { ar = i; break; }
    m_selArtist = ar;

    QList<Album> albums;
    if (ar >= 0)
        for (int i : artists[ar].albumIndices) albums.append(m_collection.albums()[i]);
    applyAlbumOverrides(albums);
    m_artistAlbums.setAlbums(albums);

    m_selAlbum = albums.isEmpty() ? -1 : 0;
    for (int i = 0; i < albums.size(); ++i)
        if (albums[i].title == albumTitle) { m_selAlbum = i; break; }
    m_albumSongs.setTracks(m_selAlbum >= 0 ? albumTracks(albums[m_selAlbum]) : QList<Track>{});
    emit selectionChanged();
}

void App::selectArtist(int row)
{
    if (row < 0 || row >= m_collection.artists().size()) return;
    applySelection(m_collection.artists()[row].name, {});
}

void App::selectAlbum(int row)
{
    const Album *a = m_artistAlbums.at(row);
    if (!a) return;
    m_selAlbum = row;
    m_albumSongs.setTracks(albumTracks(*a));
    emit selectionChanged();
}

void App::openAlbum(int allAlbumsRow)
{
    const Album *a = m_allAlbums.at(allAlbumsRow);
    if (a) applySelection(a->artist, a->title);
}

void App::playAlbum(int startRow)
{
    if (m_albumSongs.count() == 0) return;
    m_djSeed.clear(); emit djChanged();
    m_player.setQueue(m_albumSongs.tracks(), startRow);
}

QString App::selectedArtistName() const
{
    return (m_selArtist >= 0 && m_selArtist < m_collection.artists().size()) ? m_collection.artists()[m_selArtist].name : QString();
}

QString App::selectedAlbumTitle() const
{
    const Album *a = m_artistAlbums.at(m_selAlbum);
    if (!a) return {};
    return a->displayTitle.isEmpty() ? a->title : a->displayTitle;
}

QString App::selectedAlbumArt() const
{
    const Album *a = m_artistAlbums.at(m_selAlbum);
    if (!a) return {};
    const QString art = a->displayArt.isEmpty() ? a->art : a->displayArt;
    return art.isEmpty() ? QString() : QUrl::fromLocalFile(art).toString();
}

int App::selectedAlbumYear() const
{
    const Album *a = m_artistAlbums.at(m_selAlbum);
    return a ? a->year : 0;
}

void App::saveFolders() { saveProfileSettings(); refreshWatcher(); }

// ---- listening stats ----------------------------------------------------------------
// A play counts once half the song (or 4 minutes) has been heard; moving on before that
// counts as a skip. Hearts and counts feed smart playlists and the smart DJ.

void App::saveResume(bool force)
{
    if (m_resumePath.isEmpty() || !m_db.isOpen() || m_guest) return;
    if (!force && qAbs(m_resumeLastMs - m_resumeSavedMs) < 5000) return;
    m_resumeSavedMs = m_resumeLastMs;
    m_db.setVideoProgress(m_resumePath, m_resumeLastMs, m_resumeDurationMs);   // the same per-path resume table videos use
    const double frac = m_resumeDurationMs > 0 && m_resumeLastMs < m_resumeDurationMs - 5000
        ? double(m_resumeLastMs) / double(m_resumeDurationMs) : 0.0;
    for (auto &sec : m_sec) sec->model.setProgress(m_resumePath, frac);
    // Reaching the end counts as played; the resume position is forgotten at that point.
    if (m_resumeDurationMs > 0 && m_resumeLastMs >= m_resumeDurationMs - 5000 && !m_played.contains(m_resumePath)) {
        m_played.insert(m_resumePath);
        m_db.setItemPlayed(m_resumePath, true);
        for (auto &sec : m_sec) sec->model.setPlayed(m_resumePath, true);
    }
}

void App::toggleItemPlayed(const QString &path)
{
    if (path.isEmpty() || !m_db.isOpen() || m_guest) return;
    const bool now = !m_played.contains(path);
    if (now) m_played.insert(path); else m_played.remove(path);
    m_db.setItemPlayed(path, now);
    for (auto &sec : m_sec) sec->model.setPlayed(path, now);
}

// The tracked item stopped being the current track (or the profile is closing): save and forget it.
void App::flushResume()
{
    saveResume(true);
    m_resumePath.clear();
    m_resumeSavedMs = m_resumeLastMs = m_resumeDurationMs = 0;
}

void App::onPosition()
{
    if (!m_resumePath.isEmpty()) {
        const Track *cur = m_player.currentTrack();
        if (cur && cur->path == m_resumePath) {
            m_resumeLastMs = m_player.position();
            m_resumeDurationMs = m_player.duration();
            saveResume(false);
        }
    }
    if (m_listen.path.isEmpty() || m_listen.counted) return;
    m_listen.maxPos = qMax(m_listen.maxPos, m_player.position());
    const qint64 dur = m_listen.duration > 0 ? m_listen.duration : m_player.duration();
    if ((dur > 0 && m_listen.maxPos >= dur / 2) || m_listen.maxPos >= 240'000) {
        m_listen.counted = true;
        if (!m_qpShow.value(QStringLiteral("activity"), true)) return;                    // play activity is off for this person: nothing is counted
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        m_db.recordPlay(m_listen.path, now);
        TrackStats &st = m_stats[m_listen.path];
        st.playCount++;
        st.lastPlayed = now;
        for (TrackListModel *m : {&m_songs, &m_albumSongs, &m_playlistSongs, &m_genreSongs}) m->statsChanged(m_listen.path);
        refreshQuickplay();
    }
}

void App::onTrackChanged()
{
    if (!m_resumePath.isEmpty()) {
        const Track *cur = m_player.currentTrack();
        if (!cur || cur->path != m_resumePath) flushResume();
    }
    if (!m_listen.path.isEmpty() && !m_listen.counted && m_listen.maxPos >= 1000 && m_qpShow.value(QStringLiteral("activity"), true)) {
        m_db.recordSkip(m_listen.path);
        m_stats[m_listen.path].skipCount++;
    }
    const Track *t = m_player.currentTrack();
    m_listen = t ? Listen{t->path, 0, t->durationMs, false} : Listen{};
}

bool App::currentHearted() const
{
    const Track *t = m_player.currentTrack();
    return t && m_stats.value(t->path).hearted;
}

void App::toggleHeart(const QString &path)
{
    if (path.isEmpty() || !profileReady()) return;
    TrackStats &st = m_stats[path];
    st.hearted = !st.hearted;
    m_db.setHearted(path, st.hearted);
    for (TrackListModel *m : {&m_songs, &m_albumSongs, &m_playlistSongs, &m_genreSongs}) m->statsChanged(path);
    emit statsChanged();
    if (m_selPlaylist.startsWith(QLatin1String("auto:"))) refreshPlaylist();
    else emit playlistsChanged();
}

void App::toggleHeartCurrent()
{
    if (const Track *t = m_player.currentTrack()) toggleHeart(t->path);
}

// ---- queue ---------------------------------------------------------------------------

QList<Track> App::tracksForPaths(const QStringList &paths) const
{
    QList<Track> out;
    for (const QString &p : paths) {
        const int i = m_libraryIndex.value(p, -1);
        if (i >= 0) out.append(m_library[i]);
    }
    return out;
}

void App::playNextPaths(const QStringList &paths) { m_player.playNext(tracksForPaths(paths)); }
void App::enqueuePaths(const QStringList &paths) { m_player.enqueue(tracksForPaths(paths)); }

// ---- playlists -----------------------------------------------------------------------

static qint64 playlistId(const QString &key)
{
    return key.startsWith(QLatin1String("pl:")) ? key.mid(3).toLongLong() : 0;
}

QList<Track> App::playlistTracks(const QString &key) const
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (key.startsWith(QLatin1String("auto:"))) {
        for (const AutoList &a : autoLists())
            if (a.key == key) return a.rules.apply(m_library, m_stats, now);
        return {};
    }
    const Playlist p = m_db.playlist(playlistId(key));
    if (!p.id) return {};
    if (p.smart) return SmartRules::fromJson(p.rules).apply(m_library, m_stats, now, quint32(p.id));
    return tracksForPaths(m_db.playlistItems(p.id));
}

QVariantList App::playlists() const
{
    QVariantList out;
    for (const AutoList &a : autoLists())
        out.append(QVariantMap{{QStringLiteral("key"), a.key}, {QStringLiteral("name"), a.name},
                               {QStringLiteral("kind"), QStringLiteral("auto")}});
    for (const Playlist &p : m_db.playlists())
        out.append(QVariantMap{{QStringLiteral("key"), QStringLiteral("pl:") + QString::number(p.id)},
                               {QStringLiteral("name"), p.name},
                               {QStringLiteral("kind"), p.smart ? QStringLiteral("smart") : QStringLiteral("manual")}});
    return out;
}

QVariantMap App::selectedPlaylistInfo() const
{
    QVariantMap m{{QStringLiteral("key"), m_selPlaylist}, {QStringLiteral("count"), m_playlistSongs.count()}};
    qint64 ms = 0;
    for (const Track &t : m_playlistSongs.tracks()) ms += t.durationMs;
    m.insert(QStringLiteral("length"), TrackListModel::formatDuration(ms));
    if (m_selPlaylist.startsWith(QLatin1String("auto:"))) {
        for (const AutoList &a : autoLists())
            if (a.key == m_selPlaylist) { m.insert(QStringLiteral("name"), a.name); m.insert(QStringLiteral("kind"), QStringLiteral("auto")); }
        return m;
    }
    const Playlist p = m_db.playlist(playlistId(m_selPlaylist));
    if (!p.id) return {};
    m.insert(QStringLiteral("name"), p.name);
    m.insert(QStringLiteral("kind"), p.smart ? QStringLiteral("smart") : QStringLiteral("manual"));
    m.insert(QStringLiteral("rules"), p.rules);
    m.insert(QStringLiteral("pinned"), isPinned(QStringLiteral("playlist"), QString::number(p.id)));
    return m;
}

void App::refreshPlaylist()
{
    m_playlistSongs.setTracks(m_selPlaylist.isEmpty() ? QList<Track>{} : playlistTracks(m_selPlaylist));
    emit playlistSelectionChanged();
}

void App::selectPlaylist(const QString &key)
{
    m_selPlaylist = key;
    refreshPlaylist();
}

void App::playPlaylist(int startRow)
{
    if (m_playlistSongs.count() == 0) return;
    m_djSeed.clear(); emit djChanged();
    m_player.setQueue(m_playlistSongs.tracks(), startRow);
}

QString App::createPlaylist(const QString &name, const QStringList &paths)
{
    const qint64 id = m_db.createPlaylist(name);
    if (!id) return {};
    if (!paths.isEmpty()) m_db.setPlaylistItems(id, paths);
    emit playlistsChanged();
    return QStringLiteral("pl:") + QString::number(id);
}

QString App::createSmartPlaylist(const QString &name, const QString &rulesJson)
{
    const qint64 id = m_db.createPlaylist(name, true, SmartRules::fromJson(rulesJson).toJson());
    if (!id) return {};
    emit playlistsChanged();
    return QStringLiteral("pl:") + QString::number(id);
}

bool App::renamePlaylist(const QString &key, const QString &name)
{
    if (!m_db.renamePlaylist(playlistId(key), name)) return false;
    emit playlistsChanged();
    if (key == m_selPlaylist) emit playlistSelectionChanged();
    refreshQuickplay();
    return true;
}

bool App::setSmartRules(const QString &key, const QString &rulesJson)
{
    if (!m_db.setPlaylistRules(playlistId(key), SmartRules::fromJson(rulesJson).toJson())) return false;
    if (key == m_selPlaylist) refreshPlaylist();
    return true;
}

bool App::deletePlaylist(const QString &key)
{
    if (!m_db.deletePlaylist(playlistId(key))) return false;
    if (key == m_selPlaylist) { m_selPlaylist = QStringLiteral("auto:hearted"); refreshPlaylist(); }
    emit playlistsChanged();
    refreshQuickplay();
    return true;
}

bool App::addToPlaylist(const QString &key, const QStringList &paths)
{
    const Playlist p = m_db.playlist(playlistId(key));
    if (!p.id || p.smart || !m_db.addToPlaylist(p.id, paths)) return false;
    if (key == m_selPlaylist) refreshPlaylist();
    return true;
}

bool App::removeFromPlaylist(int row)
{
    const Playlist p = m_db.playlist(playlistId(m_selPlaylist));
    if (!p.id || p.smart) return false;
    // Rows can differ from stored positions when a file has gone missing; map by path.
    const QStringList items = m_db.playlistItems(p.id);
    if (row < 0 || row >= m_playlistSongs.count()) return false;
    const QString path = m_playlistSongs.tracks()[row].path;
    int seen = 0;
    for (int i = 0; i < items.size(); ++i) {
        if (!m_libraryIndex.contains(items[i])) continue;
        if (seen++ == row && items[i] == path) { m_db.removeFromPlaylist(p.id, i); break; }
    }
    refreshPlaylist();
    return true;
}

bool App::movePlaylistItem(int from, int to)
{
    const Playlist p = m_db.playlist(playlistId(m_selPlaylist));
    if (!p.id || p.smart) return false;
    QStringList visible;
    for (const Track &t : m_playlistSongs.tracks()) visible << t.path;
    if (from < 0 || to < 0 || from >= visible.size() || to >= visible.size()) return false;
    visible.move(from, to);
    // Missing files keep their place at the end so they come back if the drive returns.
    QStringList rest;
    for (const QString &i : m_db.playlistItems(p.id))
        if (!m_libraryIndex.contains(i)) rest << i;
    m_db.setPlaylistItems(p.id, visible + rest);
    refreshPlaylist();
    return true;
}

QString App::importPlaylist(const QUrl &file)
{
    if (!profileReady()) return QStringLiteral("no profile open");
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    const PlaylistIO::Parsed parsed = PlaylistIO::read(path);
    if (!parsed.error.isEmpty() && parsed.entries.isEmpty()) return QStringLiteral("could not read the playlist: ") + parsed.error;
    int missing = 0;
    const QStringList paths = PlaylistIO::resolve(parsed.entries, QFileInfo(path).absolutePath(), m_libraryIndex.keys(), &missing);
    if (paths.isEmpty()) return QStringLiteral("none of the %1 songs in that playlist are in your music folders").arg(parsed.entries.size());
    QString name = parsed.name;
    QStringList taken;
    for (const Playlist &p : m_db.playlists()) taken << p.name;
    for (int n = 2; taken.contains(name); ++n) name = parsed.name + QStringLiteral(" (%1)").arg(n);
    const QString key = createPlaylist(name, paths);
    if (key.isEmpty()) return QStringLiteral("could not save the playlist");
    selectPlaylist(key);
    return missing ? QStringLiteral("imported %1 songs; %2 were not found in your music folders").arg(paths.size()).arg(missing)
                   : QStringLiteral("imported %1 songs").arg(paths.size());
}

QString App::exportPlaylist(const QString &key, const QUrl &file)
{
    QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    if (!path.endsWith(QLatin1String(".m3u8"), Qt::CaseInsensitive) && !path.endsWith(QLatin1String(".m3u"), Qt::CaseInsensitive))
        path += QStringLiteral(".m3u8");
    QString name = key;
    for (const QVariant &v : playlists())
        if (v.toMap().value(QStringLiteral("key")) == key) name = v.toMap().value(QStringLiteral("name")).toString();
    QString err;
    if (!PlaylistIO::writeM3u8(path, name, playlistTracks(key), &err)) return QStringLiteral("could not save: ") + err;
    return QStringLiteral("saved ") + QFileInfo(path).fileName();
}

int App::smartPreviewCount(const QString &rulesJson) const
{
    return int(SmartRules::fromJson(rulesJson).apply(m_library, m_stats, QDateTime::currentSecsSinceEpoch()).size());
}

QStringList App::albumPaths(int allAlbumsRow) const
{
    QStringList out;
    if (const Album *a = m_allAlbums.at(allAlbumsRow))
        for (int row : a->trackRows) out << m_songs.tracks()[row].path;
    return out;
}

QStringList App::selectedAlbumPaths() const
{
    QStringList out;
    for (const Track &t : m_albumSongs.tracks()) out << t.path;
    return out;
}

// ---- quickplay -------------------------------------------------------------------------

QString App::albumRef(int allAlbumsRow) const
{
    const Album *a = m_allAlbums.at(allAlbumsRow);
    return a ? a->artist + kRefSep + a->title : QString();
}

QString App::selectedAlbumRef() const
{
    const Album *a = m_artistAlbums.at(m_selAlbum);
    return a ? a->artist + kRefSep + a->title : QString();
}

QList<Track> App::tracksForAlbumRef(const QString &ref) const
{
    const QString artist = ref.section(kRefSep, 0, 0), title = ref.section(kRefSep, 1);
    for (const Album &a : m_fullCollection.albums()) {
        if (a.artist != artist || a.title != title) continue;
        QList<Track> out;
        for (int row : a.trackRows) out.append(m_library[row]);
        return out;
    }
    return {};
}

// ---- per-profile album overrides (never seen by another profile) --------------------

QString App::setAlbumArt(const QString &ref, const QUrl &image)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    if (ref.isEmpty()) return QStringLiteral("no album selected");
    QImage img(image.isLocalFile() ? image.toLocalFile() : image.toString());
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    // Bound the file size; AlbumArt.qml crops/scales for display regardless of aspect ratio.
    if (img.width() > 1200 || img.height() > 1200)
        img = img.scaled(1200, 1200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QString dir = m_store.dirFor(m_profileId) + QStringLiteral("/album-art");
    QDir().mkpath(dir);
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(ref.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString path = dir + QLatin1Char('/') + hash + QStringLiteral(".jpg");
    if (!img.save(path, "JPG", 85)) return QStringLiteral("could not save the picture");
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!m_db.setAlbumOverrideArt(ref, path)) return QStringLiteral("could not save the change");
    m_albumOverrides[ref].art = path;
    applySearch();
    return {};
}

QString App::setAlbumTitle(const QString &ref, const QString &title)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    if (ref.isEmpty()) return QStringLiteral("no album selected");
    // Clears the override (back to the tagged title) when left blank.
    if (!m_db.setAlbumOverrideTitle(ref, title.trimmed())) return QStringLiteral("could not save the change");
    m_albumOverrides[ref].title = title.trimmed();
    applySearch();
    return {};
}

bool App::moveAlbumSong(int from, int to)
{
    const Album *a = m_artistAlbums.at(m_selAlbum);
    if (!a) return false;
    QList<Track> tracks = m_albumSongs.tracks();
    if (from < 0 || to < 0 || from >= tracks.size() || to >= tracks.size()) return false;
    tracks.move(from, to);
    // Reflect the new order right away regardless of whether it can be saved (guest mode
    // saves nothing, same as everywhere else — the reorder still works for this session).
    m_albumSongs.setTracks(tracks);
    if (profileReady() && !m_guest) {
        QStringList order;
        for (const Track &t : tracks) order << t.path;
        m_db.setAlbumTrackOrder(a->artist + kRefSep + a->title, order);
    }
    return true;
}

bool App::moveSong(int from, int to)
{
    QList<Track> visible = m_songs.tracks();
    if (from < 0 || to < 0 || from >= visible.size() || to >= visible.size()) return false;
    visible.move(from, to);
    // The songs tab can be search-filtered: reinsert the (possibly filtered) visible list in
    // its new order and leave every hidden track's relative position alone, the same trick
    // App::movePlaylistItem() uses for items missing from its current view.
    QSet<QString> seen;
    for (const Track &t : visible) seen.insert(t.path);
    QList<Track> reordered = visible;
    for (const Track &t : m_library)
        if (!seen.contains(t.path)) reordered.append(t);
    m_library = reordered;
    if (profileReady() && !m_guest) {
        QStringList order;
        for (const Track &t : m_library) order << t.path;
        m_db.setSongOrder(order);
        m_songOrder = order;
    }
    // Unlike moveAlbumSong(), this reorders the whole library, so artists/albums grouped
    // from it (and their trackRows into m_songs) need rebuilding too — applySearch() does
    // that and keeps the current selection, without touching the player's own queue.
    applySearch();
    return true;
}

QVariantMap App::tile(const QString &kind, const QString &ref, const QString &label) const
{
    QVariantMap m{{QStringLiteral("kind"), kind}, {QStringLiteral("ref"), ref}, {QStringLiteral("title"), label},
                  {QStringLiteral("subtitle"), QString()}, {QStringLiteral("art"), QString()},
                  {QStringLiteral("pinned"), isPinned(kind, ref)}};
    if (kind == QLatin1String("album")) {
        const QString artist = ref.section(kRefSep, 0, 0), title = ref.section(kRefSep, 1);
        const auto ov = m_albumOverrides.constFind(ref);
        const bool hasOv = ov != m_albumOverrides.constEnd();
        m[QStringLiteral("title")] = (hasOv && !ov->title.isEmpty()) ? ov->title
                                    : (title.isEmpty() ? QStringLiteral("unknown album") : title);
        m[QStringLiteral("subtitle")] = artist;
        for (const Album &a : m_fullCollection.albums())
            if (a.artist == artist && a.title == title) {
                const QString art = (hasOv && !ov->art.isEmpty()) ? ov->art : a.art;
                if (!art.isEmpty()) m[QStringLiteral("art")] = QUrl::fromLocalFile(art).toString();
                m[QStringLiteral("available")] = true;
            }
    } else if (kind == QLatin1String("artist")) {
        m[QStringLiteral("title")] = ref;
        m[QStringLiteral("subtitle")] = QStringLiteral("artist");
        for (const Artist &a : m_fullCollection.artists())
            if (a.name == ref) {
                if (!a.art.isEmpty()) m[QStringLiteral("art")] = QUrl::fromLocalFile(a.art).toString();
                m[QStringLiteral("subtitle")] = QStringLiteral("%1 songs").arg(a.songCount);
                m[QStringLiteral("available")] = true;
            }
    } else if (kind == QLatin1String("playlist")) {
        const Playlist p = m_db.playlist(ref.toLongLong());
        m[QStringLiteral("title")] = p.id ? p.name : label;
        m[QStringLiteral("subtitle")] = p.smart ? QStringLiteral("smart playlist") : QStringLiteral("playlist");
        m[QStringLiteral("available")] = p.id != 0;
        // Cover: the first song with art.
        for (const Track &t : playlistTracks(QStringLiteral("pl:") + ref))
            if (!t.art.isEmpty()) { m[QStringLiteral("art")] = QUrl::fromLocalFile(t.art).toString(); break; }
    }
    return m;
}

void App::refreshQuickplay()
{
    m_qpPinned.clear(); m_qpHistory.clear(); m_qpNew.clear(); m_qpLast.clear(); m_qpMost.clear();
    if (profileReady()) {
        // last played and most played songs, from this profile's own counts (nothing leaves the computer)
        {
            QList<std::pair<QString, TrackStats>> all;
            for (auto it = m_stats.constBegin(); it != m_stats.constEnd(); ++it)
                if ((it.value().lastPlayed > 0 || it.value().playCount > 0) && m_libraryIndex.contains(it.key())) all.append({it.key(), it.value()});
            auto row = [&](const std::pair<QString, TrackStats> &e) {
                const Track &t = m_library[m_libraryIndex.value(e.first)];
                const qint64 days = e.second.lastPlayed > 0 ? QDateTime::fromSecsSinceEpoch(e.second.lastPlayed).date().daysTo(QDate::currentDate()) : -1;
                const QString when = days < 0 ? QString() : days <= 0 ? QStringLiteral("today") : days == 1 ? QStringLiteral("yesterday")
                                   : days < 30 ? QStringLiteral("%1 days ago").arg(days) : QDateTime::fromSecsSinceEpoch(e.second.lastPlayed).date().toString(Qt::ISODate);
                return QVariant(QVariantMap{{QStringLiteral("path"), t.path}, {QStringLiteral("title"), t.displayTitle()}, {QStringLiteral("artist"), t.displayArtist()},
                                            {QStringLiteral("plays"), e.second.playCount}, {QStringLiteral("when"), when},
                                            {QStringLiteral("art"), t.art.isEmpty() ? QString() : QUrl::fromLocalFile(t.art).toString()}});
            };
            auto byLast = all;
            std::stable_sort(byLast.begin(), byLast.end(), [](const auto &x, const auto &y) { return x.second.lastPlayed > y.second.lastPlayed; });
            for (int i = 0; i < byLast.size() && i < 10; ++i) if (byLast[i].second.lastPlayed > 0) m_qpLast.append(row(byLast[i]));
            auto byPlays = all;
            std::stable_sort(byPlays.begin(), byPlays.end(), [](const auto &x, const auto &y) { return x.second.playCount > y.second.playCount; });
            for (int i = 0; i < byPlays.size() && i < 10; ++i) if (byPlays[i].second.playCount > 0) m_qpMost.append(row(byPlays[i]));
        }
        for (const Pin &p : m_db.pins()) {
            QVariantMap t = tile(p.kind, p.ref, p.label);
            if (t.value(QStringLiteral("available")).toBool()) m_qpPinned.append(t);
        }
        // history: recently played albums, newest first, each once
        QStringList seen;
        for (const HistoryEntry &h : m_db.history(400)) {
            const int i = m_libraryIndex.value(h.path, -1);
            if (i < 0) continue;
            const Track &t = m_library[i];
            const QString ref = (t.albumArtist.isEmpty() ? t.displayArtist() : t.albumArtist) + kRefSep + t.album;
            if (seen.contains(ref)) continue;
            seen << ref;
            m_qpHistory.append(tile(QStringLiteral("album"), ref, t.album));
            if (m_qpHistory.size() >= 12) break;
        }
        // new: albums by when their newest file appeared
        QList<std::pair<qint64, const Album *>> byAdded;
        for (const Album &a : m_fullCollection.albums()) {
            qint64 newest = 0;
            for (int row : a.trackRows) newest = qMax(newest, m_library[row].added);
            byAdded.append({newest, &a});
        }
        std::stable_sort(byAdded.begin(), byAdded.end(), [](auto &x, auto &y) { return x.first > y.first; });
        for (int i = 0; i < byAdded.size() && i < 12; ++i)
            m_qpNew.append(tile(QStringLiteral("album"), byAdded[i].second->artist + kRefSep + byAdded[i].second->title, byAdded[i].second->title));
    }
    emit quickplayChanged();
}

// ---- quickplay's other tabs: videos, audiobooks, books, podcasts, kick -------------------------------------
namespace {
QString whenText(qint64 secs)
{
    if (secs <= 0) return {};
    const qint64 days = QDateTime::fromSecsSinceEpoch(secs).date().daysTo(QDate::currentDate());
    return days <= 0 ? QStringLiteral("today") : days == 1 ? QStringLiteral("yesterday") : days < 30 ? QStringLiteral("%1 days ago").arg(days)
                      : QDateTime::fromSecsSinceEpoch(secs).date().toString(Qt::ISODate);
}
QString contentKindOf(const QString &category)
{
    return category == QLatin1String("videos") ? QStringLiteral("video") : category == QLatin1String("audiobooks") ? QStringLiteral("audiobook")
         : category == QLatin1String("ebooks") ? QStringLiteral("ebook") : category == QLatin1String("podcasts") ? QStringLiteral("podcast")
         : category == QLatin1String("kick") || category == QLatin1String("deviantart") || category == QLatin1String("archive") ? category : QString();
}
}

QVariantMap App::quickplayContent(const QString &category) const
{
    QVariantList pinned, history;
    const QString kind = contentKindOf(category);
    if (kind.isEmpty() || !profileReady()) return {{QStringLiteral("pinned"), pinned}, {QStringLiteral("history"), history}};
    auto base = [&](const QString &ref, const QString &title, const QString &sub, const QString &art, qint64 at) {
        return QVariantMap{{QStringLiteral("kind"), kind}, {QStringLiteral("ref"), ref}, {QStringLiteral("title"), title}, {QStringLiteral("subtitle"), sub},
                           {QStringLiteral("art"), art}, {QStringLiteral("pinned"), m_db.isPinned(kind, ref)}, {QStringLiteral("available"), true},
                           {QStringLiteral("progress"), 0.0}, {QStringLiteral("finished"), false}, {QStringLiteral("when"), whenText(at)}};
    };
    if (kind == QLatin1String("deviantart") || kind == QLatin1String("archive")) {
        const bool da = kind == QLatin1String("deviantart");
        for (const QVariant &v : da ? m_da.recentWorks() : m_archive.recentItems()) {
            const QVariantMap r = v.toMap();
            const qint64 at = r.value(QStringLiteral("at")).toLongLong();
            QVariantMap t = da ? base(r.value(QStringLiteral("artist")).toString(), r.value(QStringLiteral("title")).toString(), QStringLiteral("by ") + r.value(QStringLiteral("artist")).toString(), {}, at)
                               : base(r.value(QStringLiteral("id")).toString(), r.value(QStringLiteral("title")).toString(), r.value(QStringLiteral("creator")).toString(), {}, at);
            if (da) t.insert(QStringLiteral("label"), r.value(QStringLiteral("artist")).toString());   // a pin is the artist, not one work
            history.append(t);
            if (history.size() >= 24) break;
        }
        for (const Pin &p : m_db.pins())
            if (p.kind == kind) pinned.append(base(p.ref, p.label.isEmpty() ? p.ref : p.label, da ? QStringLiteral("artist") : QStringLiteral("item"), {}, 0));
        return {{QStringLiteral("pinned"), pinned}, {QStringLiteral("history"), history}};
    }
    if (kind == QLatin1String("kick")) {
        for (const QVariant &v : m_kick.recentChannels()) {
            const QVariantMap r = v.toMap();
            // a stream: what it was called, then whose it was and what was being played
            const QString name = r.value(QStringLiteral("name")).toString(), title = r.value(QStringLiteral("title")).toString(), cat = r.value(QStringLiteral("category")).toString();
            QVariantMap t = base(r.value(QStringLiteral("slug")).toString(), title.isEmpty() ? name : title, cat.isEmpty() ? name : name + QStringLiteral(" \u00B7 ") + cat, {}, r.value(QStringLiteral("at")).toLongLong());
            t.insert(QStringLiteral("label"), name);   // what a pin is called: the channel, not this one stream
            history.append(t);
            if (history.size() >= 24) break;
        }
        for (const Pin &p : m_db.pins())
            if (p.kind == kind) pinned.append(base(p.ref, p.label.isEmpty() ? p.ref : p.label, QStringLiteral("channel"), {}, 0));
        return {{QStringLiteral("pinned"), pinned}, {QStringLiteral("history"), history}};
    }
    // every file this category can hold, by path (videos of every category together: movies, shows and the rest)
    QHash<QString, QVariantMap> files;
    if (kind == QLatin1String("video")) {
        for (const Video &v : m_videoIndex.videosUnder(reachable(allVideoFolders()))) {
            const QString custom = m_videoMeta.value(v.path).value(QStringLiteral("title")).toString();
            const auto ov = m_videoThumbOverrides.constFind(v.path);
            const QString thumb = ov != m_videoThumbOverrides.constEnd() && QFile::exists(ov.value()) ? ov.value() : v.thumb;
            files.insert(v.path, base(v.path, custom.isEmpty() ? v.displayTitle() : custom, categoryOfVideo(v.path), thumb.isEmpty() ? QString() : QUrl::fromLocalFile(thumb).toString(), 0));
        }
    } else {
        const int si = sectionIndexOf(category);
        if (si >= 0)
            for (const SectionItem &it : m_sec[si]->model.items()) files.insert(it.path, base(it.path, it.title, it.group, {}, 0));
    }
    auto fill = [&](QVariantMap t, qint64 at) {
        const VideoProgress p = m_db.videoProgress(t.value(QStringLiteral("ref")).toString());
        const bool done = m_played.contains(t.value(QStringLiteral("ref")).toString());
        t[QStringLiteral("when")] = whenText(at);
        t[QStringLiteral("finished")] = done;
        t[QStringLiteral("progress")] = done ? 1.0 : (p.durationMs > 0 ? qBound(0.0, double(p.positionMs) / double(p.durationMs), 1.0) : 0.0);
        return t;
    };
    for (const HistoryEntry &h : m_db.recentlyOpened(600)) {
        const auto it = files.constFind(h.path);
        if (it == files.constEnd() || !QFileInfo::exists(h.path)) continue;
        history.append(fill(it.value(), h.playedAt));
        if (history.size() >= 24) break;
    }
    for (const Pin &p : m_db.pins()) {
        if (p.kind != kind) continue;
        const auto it = files.constFind(p.ref);
        if (it != files.constEnd() && QFileInfo::exists(p.ref)) pinned.append(fill(it.value(), 0));
    }
    return {{QStringLiteral("pinned"), pinned}, {QStringLiteral("history"), history}};
}

void App::playContentTile(const QString &kind, const QString &ref)
{
    if (!profileReady() || ref.isEmpty()) return;
    auto goTab = [&](const QString &tab) { emit voiceCommand({{"ok", true}, {"action", QStringLiteral("goto")}, {"args", QVariantMap{{"view", QStringLiteral("collection")}, {"tab", tab}}}}); };
    if (kind == QLatin1String("video")) {
        if (QFileInfo::exists(ref)) openVideoFile(ref);
    } else if (kind == QLatin1String("kick") || kind == QLatin1String("deviantart") || kind == QLatin1String("archive")) {
        if (!m_appsEnabled || !netAppsBuilt()) return;
        m_pendingApp.insert(kind, ref);
        emit appOpenRequested(kind);
    } else {
        const QString section = kind == QLatin1String("audiobook") ? QStringLiteral("audiobooks") : kind == QLatin1String("ebook") ? QStringLiteral("ebooks") : QStringLiteral("podcasts");
        const int si = sectionIndexOf(section);
        if (si < 0) return;
        const QList<SectionItem> &items = m_sec[si]->model.items();
        for (int r = 0; r < items.size(); ++r) {
            if (items[r].path != ref) continue;
            if (kind == QLatin1String("ebook")) { openBook(r); goTab(section); }
            else playSectionItem(section, r);
            return;
        }
    }
}

QString App::takePendingAppTarget(const QString &app) { return m_pendingApp.take(app); }

QVariantMap App::quickplayShow() const
{
    QVariantMap m;
    for (const char *k : {"pinned", "history", "new", "last", "activity"}) m.insert(QLatin1String(k), m_qpShow.value(QLatin1String(k), true));
    return m;
}

void App::setQuickplayShow(const QString &part, bool on)
{
    if (!profileReady() || m_guest) return;
    if (!quickplayShow().contains(part)) return;
    if (m_qpShow.value(part, true) == on) return;
    if (on) m_qpShow.remove(part); else m_qpShow.insert(part, false);
    saveProfileSettings();
    emit quickplayShowChanged();
}

void App::playQuickplaySongs(const QString &which, int index)
{
    const QVariantList &src = which == QLatin1String("most") ? m_qpMost : m_qpLast;
    QList<Track> q;
    for (const QVariant &v : src) {
        const int i = m_libraryIndex.value(v.toMap().value(QStringLiteral("path")).toString(), -1);
        if (i >= 0) q.append(m_library[i]);
    }
    if (index < 0 || index >= q.size()) return;
    m_djSeed.clear(); emit djChanged();
    m_player.setQueue(q, index);
}

static void saveMediaNote(App *app, ProfileDb &db, QHash<QString, QJsonObject> &all, const QString &ref);   // (below, with the offline reviews)

// ---- genres typed in per song, and the info boxes of artists and albums ----
namespace {
QStringList splitGenres(const QString &text)
{
    QStringList out;
    for (const QString &g : text.split(QRegularExpression(QStringLiteral("[,;\\n]")), Qt::SkipEmptyParts)) {
        const QString t = g.simplified();
        if (!t.isEmpty() && !out.contains(t, Qt::CaseInsensitive)) out << t;
    }
    return out;
}
const QHash<QString, QStringList> &musicInfoFields()
{
    static const QHash<QString, QStringList> f = {{QStringLiteral("artist"), {QStringLiteral("bio"), QStringLiteral("year"), QStringLiteral("members"), QStringLiteral("genres")}},
                                                  {QStringLiteral("album"), {QStringLiteral("release"), QStringLiteral("label"), QStringLiteral("overview"), QStringLiteral("genres")}},
                                                  {QStringLiteral("song"), {QStringLiteral("genre")}}};
    return f;
}
}

void App::applySongGenres()
{
    for (Track &t : m_library)
        t.genre = m_mediaNotes.value(QStringLiteral("song:") + t.path).value(QStringLiteral("info")).toObject().value(QStringLiteral("genre")).toString();
    rebuildGenres();
}

void App::rebuildGenres()
{
    m_genreRows.clear();
    QHash<QString, QString> shown;
    for (int i = 0; i < m_library.size(); ++i)
        for (const QString &g : splitGenres(m_library[i].genre)) {
            const QString key = g.toCaseFolded();
            if (!shown.contains(key)) shown.insert(key, g);
            m_genreRows[key].append(i);
        }
    QList<QString> keys = shown.keys();
    std::sort(keys.begin(), keys.end(), [&](const QString &a, const QString &b) { return shown[a].localeAwareCompare(shown[b]) < 0; });
    m_genreList.clear();
    for (const QString &k : keys) m_genreList.append(QVariantMap{{QStringLiteral("name"), shown[k]}, {QStringLiteral("count"), int(m_genreRows[k].size())}});
    if (!m_selGenre.isEmpty() && !m_genreRows.contains(m_selGenre.toCaseFolded())) m_selGenre.clear();
    QList<Track> inGenre;
    if (!m_selGenre.isEmpty()) for (int i : m_genreRows.value(m_selGenre.toCaseFolded())) inGenre.append(m_library[i]);
    m_genreSongs.setTracks(inGenre);
    emit genresChanged();
}

void App::selectGenre(const QString &name)
{
    m_selGenre = m_genreRows.contains(name.toCaseFolded()) ? name : QString();
    QList<Track> inGenre;
    if (!m_selGenre.isEmpty()) for (int i : m_genreRows.value(m_selGenre.toCaseFolded())) inGenre.append(m_library[i]);
    m_genreSongs.setTracks(inGenre);
    emit genresChanged();
}

void App::playGenre(int row)
{
    if (m_genreSongs.count() == 0) return;
    m_djSeed.clear(); emit djChanged();
    m_player.setQueue(m_genreSongs.tracks(), qBound(0, row, m_genreSongs.count() - 1));
}

QVariantMap App::musicInfo(const QString &kind, const QString &key) const
{
    QVariantMap out;
    const QStringList fields = musicInfoFields().value(kind);
    for (const QString &f : fields) out.insert(f, QString());
    if (fields.isEmpty() || key.isEmpty()) return out;
    const QJsonObject info = m_mediaNotes.value(kind + QLatin1Char(':') + key).value(QStringLiteral("info")).toObject();
    for (const QString &f : fields) out[f] = info.value(f).toString();
    return out;
}

void App::setMusicInfo(const QString &kind, const QString &key, const QString &field, const QString &value)
{
    if (!profileReady() || m_guest || key.isEmpty() || key.size() > 4000 || !musicInfoFields().value(kind).contains(field)) return;
    const bool multiline = field == QLatin1String("bio") || field == QLatin1String("overview");
    QString v = multiline ? value.left(50'000) : value.simplified().left(300);
    if (multiline) v = v.trimmed();
    const QString ref = kind + QLatin1Char(':') + key;
    QJsonObject o = m_mediaNotes.value(ref);
    QJsonObject info = o.value(QStringLiteral("info")).toObject();
    if (info.value(field).toString() == v) return;
    if (v.isEmpty()) info.remove(field); else info.insert(field, v);
    if (info.isEmpty()) o.remove(QStringLiteral("info")); else o.insert(QStringLiteral("info"), info);
    m_mediaNotes.insert(ref, o);
    saveMediaNote(this, m_db, m_mediaNotes, ref);
    emit mediaNotesChanged();
    emit musicInfoChanged();
    if (kind == QLatin1String("song")) {                    // the typed genre is the song's genre: search, smart playlists and the genres list all see it
        const int i = m_libraryIndex.value(key, -1);
        if (i >= 0) {
            m_library[i].genre = v;
            for (TrackListModel *m : {&m_songs, &m_albumSongs, &m_playlistSongs}) m->patchGenre(key, v);   // (no list reset: the person may be typing down a column)
            rebuildGenres();
        }
    }
}

void App::pinTile(const QString &kind, const QString &ref, const QString &label)
{
    if (m_db.pin({kind, ref, label})) { refreshQuickplay(); emit playlistSelectionChanged(); }
}

void App::unpinTile(const QString &kind, const QString &ref)
{
    if (m_db.unpin(kind, ref)) { refreshQuickplay(); emit playlistSelectionChanged(); }
}

bool App::isPinned(const QString &kind, const QString &ref) const { return m_db.isPinned(kind, ref); }

void App::playTile(const QString &kind, const QString &ref)
{
    QList<Track> q;
    if (kind == QLatin1String("album")) q = tracksForAlbumRef(ref);
    else if (kind == QLatin1String("playlist")) q = playlistTracks(QStringLiteral("pl:") + ref);
    else if (kind == QLatin1String("artist"))
        for (const Track &t : m_library)
            if ((t.albumArtist.isEmpty() ? t.displayArtist() : t.albumArtist) == ref || t.artist == ref) q.append(t);
    if (!q.isEmpty()) { m_djSeed.clear(); emit djChanged(); m_player.setQueue(q, 0); }
}

bool App::showAlbum(const QString &ref)
{
    if (!m_search.isEmpty()) setSearchText({});
    applySelection(ref.section(kRefSep, 0, 0), ref.section(kRefSep, 1));
    return selectedAlbumRef() == ref;
}

// ---- opening files -------------------------------------------------------------------

void App::openUri(const QString &uri)
{
    m_openBatch << uri;
    m_openTimer.start();
}

void App::openFiles(const QStringList &pathsOrUris)
{
    if (pathsOrUris.isEmpty()) return;
    if (!profileReady()) { m_pendingOpen += pathsOrUris; return; }
    QList<Track> q;
    QString firstVideo;   // the video player shows one video, not a queue (spec §5b)
    auto add = [this, &q, &firstVideo](const QFileInfo &fi) {
        if (!fi.isFile()) return;
        if (TagReader::isAudioFile(fi)) {
            const QString path = fi.canonicalFilePath();
            const int i = m_libraryIndex.value(path, -1);
            if (i >= 0) { q.append(m_library[i]); return; }
            Track t = TagReader::read(QFileInfo(path));
            t.path = path;
            q.append(t);
        } else if (firstVideo.isEmpty() && VideoProbe::isVideoFile(fi)) {
            firstVideo = fi.canonicalFilePath();
        }
    };
    for (const QString &item : pathsOrUris) {
        const QString path = item.startsWith(QLatin1String("file:"), Qt::CaseInsensitive) ? QUrl(item).toLocalFile() : item;
        const QFileInfo fi(path);
        if (fi.isDir()) {
            QStringList files;
            QDirIterator it(fi.absoluteFilePath(), QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
            while (it.hasNext()) files << it.next();
            files.sort(Qt::CaseInsensitive);
            for (const QString &f : files) add(QFileInfo(f));
        } else {
            add(fi);
        }
    }
    if (!firstVideo.isEmpty()) openVideoFile(firstVideo);
    if (q.isEmpty()) return;
    m_djSeed.clear();
    emit djChanged();
    m_player.setQueue(q, 0);
}

// ---- smart DJ --------------------------------------------------------------------------

QStringList App::djArtists() const
{
    QStringList out;
    for (const Artist &a : m_fullCollection.artists()) out << a.name;
    return out;
}

void App::startDj(const QString &artist)
{
    if (m_library.isEmpty()) return;
    m_djSeed = artist;
    m_djRound = QRandomGenerator::global()->generate();
    emit djChanged();
    m_player.setQueue(smartMix(artist, m_library, m_stats, 25, m_djRound), 0);
}

// Endless: when the mix is nearly used up, add another batch (skipping recent repeats).
void App::djTopUp()
{
    if (m_djSeed.isEmpty() || !m_player.hasTrack()) return;
    if (m_player.currentIndex() < m_player.queueLength() - 3) return;
    const QList<Track> q = m_player.queue();
    QSet<QString> recent;
    for (int i = qMax(0, int(q.size()) - 60); i < q.size(); ++i) recent.insert(q[i].path);
    QList<Track> more;
    for (const Track &t : smartMix(m_djSeed, m_library, m_stats, 60, ++m_djRound))
        if (!recent.contains(t.path) && more.size() < 25) more.append(t);
    if (more.isEmpty()) more = smartMix(m_djSeed, m_library, m_stats, 25, ++m_djRound);
    m_player.enqueue(more);
}

QString App::offlineMoveTo(const QUrl &folder)
{
#ifdef HOPTUNES_NET_APPS
    return m_offline.moveToLocation(Paths::folderPath(folder));
#else
    Q_UNUSED(folder);
    return QStringLiteral("this build has no networked apps");
#endif
}

// ---- the game shelf ------------------------------------------------------------------------------------

QVariantMap App::gamesStatus() const
{
    return {{QStringLiteral("scanning"), m_gameScanner.isRunning()}, {QStringLiteral("done"), m_gameScanDone}, {QStringLiteral("total"), m_gameScanTotal}};
}

void App::addGamesFolder(const QUrl &folder) { addGamesFolderAs(folder, QStringLiteral("auto")); }

void App::addGamesFolderAs(const QUrl &folder, const QString &kindIn)
{
    QString path = QFileInfo(Paths::folderPath(folder)).canonicalFilePath();
    if (path.isEmpty()) return;
    path = steamLibraryRedirect(path);                       // steamapps/common is a mistake for the steamapps folder next to it
    if (m_gameFolders.contains(path)) return;
    const QString kind = (kindIn == QLatin1String("steam") || kindIn == QLatin1String("roms")) ? kindIn : QStringLiteral("auto");
    m_gameFolders << path;
    if (kind != QLatin1String("auto")) m_gameFolderKinds.insert(path, kind);
    m_gameScanner.setKinds(m_gameFolderKinds);
    saveFolders();
    emit gamesFoldersChanged();
    rescan();
}

QVariantMap App::previewGamesFolder(const QUrl &folder, const QString &kindIn)
{
    const QString path = steamLibraryRedirect(QFileInfo(Paths::folderPath(folder)).canonicalFilePath());
    const QString kind = (kindIn == QLatin1String("steam") || kindIn == QLatin1String("roms")) ? kindIn : QStringLiteral("auto");
    const GameScanner::Preview p = GameScanner::preview(path, kind);
    QVariantList systems;
    for (auto it = p.systems.cbegin(); it != p.systems.cend(); ++it) systems << QVariantMap{{QStringLiteral("name"), gameSystemName(it.key())}, {QStringLiteral("count"), it.value()}};
    QStringList parts;
    const int steam = p.steam, gog = p.gog;
    if (steam) parts << QStringLiteral("%1 Steam game%2").arg(steam).arg(steam == 1 ? QString() : QStringLiteral("s"));
    if (gog) parts << QStringLiteral("%1 GOG game%2").arg(gog).arg(gog == 1 ? QString() : QStringLiteral("s"));
    if (p.roms) {
        QStringList names;
        for (auto it = p.systems.cbegin(); it != p.systems.cend(); ++it) names << QStringLiteral("%1 %2").arg(it.value()).arg(gameSystemName(it.key()));
        parts << QStringLiteral("%1 ROM%2 (%3)").arg(p.roms).arg(p.roms == 1 ? QString() : QStringLiteral("s"), names.join(QStringLiteral(", ")));
    }
    QString sentence = !p.exists ? QStringLiteral("that folder is not there") : parts.isEmpty() ? QStringLiteral("nothing Hop-tunes knows was found in there") : (p.more ? QStringLiteral("found at least ") : QStringLiteral("found ")) + parts.join(QStringLiteral(" and "));
    return {{QStringLiteral("ok"), p.exists}, {QStringLiteral("path"), path}, {QStringLiteral("kind"), kind}, {QStringLiteral("steam"), p.steam}, {QStringLiteral("gog"), p.gog},
            {QStringLiteral("roms"), p.roms}, {QStringLiteral("systems"), systems}, {QStringLiteral("sentence"), sentence}};
}

void App::removeGamesFolder(const QString &path)
{
    if (!m_gameFolders.removeAll(path)) return;
    m_gameFolderKinds.remove(path);
    m_gameScanner.setKinds(m_gameFolderKinds);
    saveFolders();
    emit gamesFoldersChanged();
    reloadGames();
}

// The shelf's rows: what the scan found, with the person's own titles and covers laid over it.
void App::reloadGames()
{
    QList<GameListModel::Entry> rows;
    for (const Game &g : m_gameIndex.gamesUnder(reachable(m_gameFolders))) {
        if (m_gameMeta.value(g.path).value(QStringLiteral("removed")).toBool()) continue;   // taken off the shelf by the person: stays off
        GameListModel::Entry e;
        e.game = g;
        const QString mine = m_gameMeta.value(g.path).value(QStringLiteral("title")).toString().trimmed();
        e.renamed = !mine.isEmpty();
        e.title = e.renamed ? mine : g.title;
        const QString sys = m_gameMeta.value(g.path).value(QStringLiteral("system")).toString();      // the person said which system it is
        if (!sys.isEmpty() && gameSystemByKey(sys)) e.game.system = sys;
        const QString custom = m_gameCovers.value(g.path);
        if (!custom.isEmpty() && QFile::exists(custom)) { e.coverUrl = QUrl::fromLocalFile(custom).toString(); e.customCover = true; }
        else if (!g.cover.isEmpty() && QFile::exists(g.cover)) e.coverUrl = QUrl::fromLocalFile(g.cover).toString();
        rows.append(e);
    }
    // games another profile handed over: their record lives in this profile's game details (path, system, title as scanned), whether or not this profile has the folder
    {
        QSet<QString> shown;
        for (const GameListModel::Entry &r : rows) shown.insert(r.game.path);
        for (auto it = m_gameMeta.cbegin(); it != m_gameMeta.cend(); ++it) {
            const QJsonObject &o = it.value();
            if (!o.value(QStringLiteral("moved")).toBool() || o.value(QStringLiteral("removed")).toBool() || shown.contains(it.key())) continue;
            GameListModel::Entry e;
            e.game.path = it.key();
            e.game.source = o.value(QStringLiteral("mvSource")).toString(QStringLiteral("rom"));
            e.game.system = o.value(QStringLiteral("mvSystem")).toString();
            e.game.appId = o.value(QStringLiteral("mvAppId")).toString();
            e.game.title = o.value(QStringLiteral("mvTitle")).toString();
            e.game.cover = o.value(QStringLiteral("mvCover")).toString();
            if (!gameSystemByKey(e.game.system)) e.game.system = QString::fromLatin1(kManualSystem);
            const QString mine = o.value(QStringLiteral("title")).toString().trimmed();
            e.renamed = !mine.isEmpty();
            e.title = e.renamed ? mine : e.game.title;
            const QString sys = o.value(QStringLiteral("system")).toString();
            if (!sys.isEmpty() && gameSystemByKey(sys)) e.game.system = sys;
            const QString custom = m_gameCovers.value(it.key());
            if (!custom.isEmpty() && QFile::exists(custom)) { e.coverUrl = QUrl::fromLocalFile(custom).toString(); e.customCover = true; }
            else if (!e.game.cover.isEmpty() && QFile::exists(e.game.cover)) e.coverUrl = QUrl::fromLocalFile(e.game.cover).toString();
            rows.append(e);
        }
    }
    // games added by hand live in the profile (no folder, no scan): a "manual:<id>" path, its title and system in the profile's game details
    for (auto it = m_gameMeta.cbegin(); it != m_gameMeta.cend(); ++it) {
        if (!it.key().startsWith(QLatin1String("manual:"))) continue;
        GameListModel::Entry e;
        e.game.path = it.key();
        e.game.source = QStringLiteral("manual");
        e.game.title = it.value().value(QStringLiteral("title")).toString();
        const QString sys = it.value().value(QStringLiteral("system")).toString();
        e.game.system = gameSystemByKey(sys) ? sys : QString::fromLatin1(kManualSystem);
        e.title = e.game.title;
        const QString custom = m_gameCovers.value(e.game.path);
        if (!custom.isEmpty() && QFile::exists(custom)) { e.coverUrl = QUrl::fromLocalFile(custom).toString(); e.customCover = true; }
        rows.append(e);
    }
    // games installed on this phone (Google Play and others), when the person has switched that on
    if (m_androidGamesOn) {
        for (const AndroidGame &a : m_androidGames) {
            if (m_gameMeta.value(QStringLiteral("android:") + a.package).value(QStringLiteral("removed")).toBool()) continue;
            GameListModel::Entry e;
            e.game.path = QStringLiteral("android:") + a.package;
            e.game.source = QStringLiteral("android");
            e.game.system = androidGameSystem(a.installer);
            e.game.appId = a.package;
            e.game.title = a.label;
            const QJsonObject mine = m_gameMeta.value(e.game.path);
            const QString title = mine.value(QStringLiteral("title")).toString().trimmed();
            e.renamed = !title.isEmpty();
            e.title = e.renamed ? title : a.label;
            const QString sys = mine.value(QStringLiteral("system")).toString();
            if (!sys.isEmpty() && gameSystemByKey(sys)) e.game.system = sys;
            if (!a.icon.isEmpty() && QFile::exists(a.icon)) e.iconUrl = QUrl::fromLocalFile(a.icon).toString();
            const QString custom = m_gameCovers.value(e.game.path);
            if (!custom.isEmpty() && QFile::exists(custom)) { e.coverUrl = QUrl::fromLocalFile(custom).toString(); e.customCover = true; }
            rows.append(e);
        }
    }
    // the menu view's frames and own pictures (stored under "tile:<path>" next to the covers)
    for (GameListModel::Entry &r : rows) {
        const QJsonObject mine = m_gameMeta.value(r.game.path);
        r.tileZoom = qBound(1.0, mine.value(QStringLiteral("tileZoom")).toDouble(1.0), 4.0);
        r.tilePanX = qBound(-1.0, mine.value(QStringLiteral("tilePanX")).toDouble(0.0), 1.0);
        r.tilePanY = qBound(-1.0, mine.value(QStringLiteral("tilePanY")).toDouble(0.0), 1.0);
        const QString own = m_gameCovers.value(QStringLiteral("tile:") + r.game.path);
        if (!own.isEmpty() && QFile::exists(own)) r.tileUrl = QUrl::fromLocalFile(own).toString();
        for (const QJsonValue &t : mine.value(QStringLiteral("tags")).toArray()) if (!t.toString().isEmpty()) r.tags << t.toString();
    }
    m_games.setEntries(rows);
}

QVariantMap App::gameDetail(const QString &path) const
{
    const GameListModel::Entry *e = m_games.entryForPath(path);
    if (!e) return {};
    const QJsonObject mine = m_gameMeta.value(path);
    return {{QStringLiteral("path"), path},
            {QStringLiteral("title"), e->title},
            {QStringLiteral("scannedTitle"), e->game.title},
            {QStringLiteral("renamed"), e->renamed},
            {QStringLiteral("system"), e->game.system},
            {QStringLiteral("systemName"), gameSystemName(e->game.system)},
            {QStringLiteral("systemColor"), gameSystemColor(e->game.system)},
            {QStringLiteral("systemChosen"), !mine.value(QStringLiteral("system")).toString().isEmpty()},
            {QStringLiteral("manual"), e->game.source == QLatin1String("manual")},
            {QStringLiteral("source"), e->game.source},
            {QStringLiteral("appId"), e->game.appId},
            {QStringLiteral("notes"), mine.value(QStringLiteral("notes")).toString()},
            {QStringLiteral("tags"), QVariant(e->tags)},
            {QStringLiteral("year"), mine.value(QStringLiteral("year")).toString()},
            {QStringLiteral("developer"), mine.value(QStringLiteral("developer")).toString()},
            {QStringLiteral("publisher"), mine.value(QStringLiteral("publisher")).toString()},
            {QStringLiteral("genre"), mine.value(QStringLiteral("genre")).toString()},
            {QStringLiteral("tagline"), mine.value(QStringLiteral("tagline")).toString()},
            {QStringLiteral("overview"), mine.value(QStringLiteral("overview")).toString()},
            {QStringLiteral("reviewScore"), mine.value(QStringLiteral("review")).toObject().value(QStringLiteral("score")).toInt()},
            {QStringLiteral("reviewStars"), mine.value(QStringLiteral("review")).toObject().value(QStringLiteral("stars")).toInt()},
            {QStringLiteral("reviewRecommend"), mine.value(QStringLiteral("review")).toObject().value(QStringLiteral("recommend")).toString()},
            {QStringLiteral("reviewText"), mine.value(QStringLiteral("review")).toObject().value(QStringLiteral("text")).toString()},
            {QStringLiteral("replies"), mine.value(QStringLiteral("replies")).toArray().toVariantList()},
            {QStringLiteral("cover"), e->coverUrl},
            {QStringLiteral("icon"), e->iconUrl},
            {QStringLiteral("customCover"), e->customCover},
            {QStringLiteral("tile"), e->tileUrl},
            {QStringLiteral("tileZoom"), e->tileZoom},
            {QStringLiteral("tilePanX"), e->tilePanX},
            {QStringLiteral("tilePanY"), e->tilePanY},
            {QStringLiteral("tileEdited"), !e->tileUrl.isEmpty() || e->tileZoom != 1.0 || e->tilePanX != 0.0 || e->tilePanY != 0.0},
            {QStringLiteral("editable"), profileReady() && !m_guest}};
}

void App::ejectCurrentProfile()
{
    if (!profileReady() || m_guest) return;          // a guest has nothing to eject
    m_pendingEject = profile();
    emit pendingEjectChanged();
    leaveProfile();                                  // the picker then starts the eject flow (and asks for the PIN of a secured profile)
}

void App::clearPendingEject()
{
    if (m_pendingEject.isEmpty()) return;
    m_pendingEject.clear();
    emit pendingEjectChanged();
}

void App::setBlurHiddenProfiles(bool on)
{
    if (on == m_blurHidden || !profileReady() || m_guest) return;
    m_blurHidden = on;
    saveProfileSettings();
    emit blurHiddenProfilesChanged();
}

void App::setAndroidGames(bool on)
{
    if (on == m_androidGamesOn) return;
    m_androidGamesOn = on;
    if (!on) m_androidGames.clear();
    saveProfileSettings();
    emit androidGamesChanged();
    reloadGames();
    if (on) refreshAndroidGames();
}

void App::applyAndroidGames(const QByteArray &json)
{
    if (!m_androidGamesOn) return;
    m_androidGames = parseAndroidGames(json);
    reloadGames();
    emit gameDetailChanged();
}

// Asks the phone which games are installed (off the main thread: drawing each icon takes a moment); the answer comes back to applyAndroidGames.
void App::refreshAndroidGames()
{
#ifdef Q_OS_ANDROID
    if (!m_androidGamesOn || m_androidListing) return;
    m_androidListing = true;
    const QString iconDir = Paths::cacheDir() + QStringLiteral("/game-icons");
    QPointer<App> self(this);
    (void)QtConcurrent::run([self, iconDir] {
        QByteArray json;
        const QJniObject r = QJniObject::callStaticObjectMethod("io/github/thestylewithin/hoptunes/HopActivity", "installedGames",
                                                                 "(Ljava/lang/String;)Ljava/lang/String;", QJniObject::fromString(iconDir).object<jstring>());
        if (r.isValid()) json = r.toString().toUtf8();
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, json] {
            if (!self) return;
            self->m_androidListing = false;
            self->applyAndroidGames(json);
        }, Qt::QueuedConnection);
    });
#endif
}

QString App::addManualGame(const QString &title, const QString &system) { return addManualGameImpl(title, system, nullptr); }

QString App::addManualGameImpl(const QString &title, const QString &system, QString *pathOut)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    const QString t = title.simplified().left(200);
    if (t.isEmpty()) return QStringLiteral("give the game a name");
    if (!system.isEmpty() && !gameSystemByKey(system)) return QStringLiteral("unknown system");
    int manual = 0;
    for (auto it = m_gameMeta.cbegin(); it != m_gameMeta.cend(); ++it) if (it.key().startsWith(QLatin1String("manual:"))) ++manual;
    if (manual >= 2000) return QStringLiteral("that is a lot of games added by hand: remove some first");
    const QString path = QStringLiteral("manual:") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_gameMeta[path] = QJsonObject{{QStringLiteral("title"), t}, {QStringLiteral("system"), system.isEmpty() ? QString::fromLatin1(kManualSystem) : system}};
    saveGameMeta(path);
    reloadGames();
    if (pathOut) *pathOut = path;
    return {};
}

void App::removeManualGame(const QString &path)
{
    if (!profileReady() || m_guest || !path.startsWith(QLatin1String("manual:")) || !m_gameMeta.contains(path)) return;
    if (m_gameLaunch.remove(path)) saveGameLaunch();
    if (m_gameActivity.remove(path)) saveGameActivity();
    m_gameMeta.remove(path);
    if (m_db.isOpen()) m_db.setGameMeta(path, QString());
    if (m_gameCovers.contains(path)) {
        m_db.setGameCoverOverride(path, QString());
        QFile::remove(m_gameCovers.take(path));
    }
    if (m_gameCovers.contains(QStringLiteral("tile:") + path)) {
        m_db.setGameCoverOverride(QStringLiteral("tile:") + path, QString());
        QFile::remove(m_gameCovers.take(QStringLiteral("tile:") + path));
    }
    reloadGames();
    emit gameDetailChanged();
}

// "Remove from the shelf": a flag in the profile's game details, so a rescan, a new folder or a restored profile never brings the game back by itself.
// Only the shelf entry goes: the game's files, its Steam install and the phone's app are not touched.
void App::removeGameFromShelf(const QString &path)
{
    if (!profileReady() || m_guest) return;
    if (path.startsWith(QLatin1String("manual:"))) { removeManualGame(path); return; }
    const GameListModel::Entry *e = m_games.entryForPath(path);
    if (!e) return;
    m_gameMeta[path].insert(QStringLiteral("removed"), true);
    m_gameMeta[path].insert(QStringLiteral("removedName"), e->title);
    saveGameMeta(path);
    reloadGames();
    emit removedGamesChanged();
    emit gameDetailChanged();
}

void App::putGameBack(const QString &path)
{
    if (!profileReady() || m_guest || !m_gameMeta.value(path).value(QStringLiteral("removed")).toBool()) return;
    m_gameMeta[path].remove(QStringLiteral("removed"));
    m_gameMeta[path].remove(QStringLiteral("removedName"));
    m_gameMeta[path].remove(QStringLiteral("movedTo"));
    saveGameMeta(path);
    reloadGames();
    emit removedGamesChanged();
}

QVariantList App::gameMoveTargets() const
{
    QVariantList out;
    for (const Profile &p : m_store.profiles()) {
        if (p.id == m_profileId || p.hasPin) continue;                   // a profile with a PIN is locked: nothing is put into it
        out.append(QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name}, {QStringLiteral("hidden"), p.hidden}});
    }
    return out;
}

// ---- media to another profile: hard links (copy) and renames (move) into the other profile's "received" folder ----
QStringList App::mediaPaths(const QString &what, const QString &key, const QString &key2) const
{
    QStringList out;
    if (what == QLatin1String("song") || what == QLatin1String("file")) { if (!key.isEmpty()) out << key; }
    else if (what == QLatin1String("video")) { if (!key.isEmpty()) { out << key; out << MediaShare::sidecarsOfVideo(key); } }
    else if (what == QLatin1String("album")) {
        for (const Album &a : m_collection.albums())
            if (a.title == key2 && a.artist == key) for (const Track &t : albumTracks(a)) out << t.path;
    } else if (what == QLatin1String("artist")) {
        for (const Artist &ar : m_collection.artists()) if (ar.name.compare(key, Qt::CaseInsensitive) == 0)
            for (int ai : ar.albumIndices) if (ai >= 0 && ai < m_collection.albums().size()) for (const Track &t : albumTracks(m_collection.albums().at(ai))) out << t.path;
    } else if (what == QLatin1String("slot")) {
        const int i = sectionIndexOf(key);
        if (i >= 0) for (const SectionItem &it : m_sec[i]->model.items()) if (QFileInfo(it.path).absolutePath() == key2) out << it.path;
    }
    out.removeDuplicates();
    return out;
}

QVariantMap App::shareMedia(const QString &kind, const QStringList &paths, const QString &profileId, bool copy, bool allowRealCopy)
{
    auto no = [](const QString &why) { return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("message"), why}, {QStringLiteral("done"), 0}, {QStringLiteral("needsConfirm"), false}}; };
    static const QStringList kinds{QStringLiteral("music"), QStringLiteral("video"), QStringLiteral("pictures"), QStringLiteral("ebooks"), QStringLiteral("audiobooks"), QStringLiteral("podcasts")};
    if (!profileReady() || m_guest) return no(QStringLiteral("no profile open"));
#ifdef Q_OS_ANDROID
    return no(QStringLiteral("handing media to another profile is not available on the phone"));
#endif
    if (!kinds.contains(kind) || paths.isEmpty()) return no(QStringLiteral("nothing selected"));
    if (paths.size() > 20000) return no(QStringLiteral("too many files at once"));
    const Profile *target = m_store.find(profileId);
    if (!target || profileId == m_profileId) return no(QStringLiteral("that profile is not available"));
    if (target->hasPin) return no(QStringLiteral("that profile has a PIN: media can only be %1 a profile without one").arg(copy ? QStringLiteral("copied to") : QStringLiteral("moved to")));

    const QString root = m_store.dirFor(profileId) + QStringLiteral("/received/") + kind;
    QStringList srcs, dests;
    auto subdir = [](const QString &file) { const QString n = QFileInfo(file).dir().dirName().simplified(); return n.isEmpty() ? QStringLiteral("misc") : n; };
    for (const QString &p : paths) {
        QString dest = root;
        if (kind == QLatin1String("video")) dest += QLatin1Char('/') + categoryOfVideo(p);
        else if (kind != QLatin1String("ebooks")) dest += QLatin1Char('/') + subdir(p);
        srcs << p; dests << dest;
    }
    const MediaShare::Result r = MediaShare::place(srcs, dests, copy, allowRealCopy);

    // the other profile's library looks in the received folder (added once; nothing else of its settings changes)
    if (r.done + r.already > 0) {
        QJsonObject s = m_store.settings(profileId);
        auto addDir = [&](const QString &key, const QString &dir) {
            QJsonArray a = s.value(key).toArray();
            for (const QJsonValue &v : a) if (v.toString() == dir) return;
            a.append(dir);
            s.insert(key, a);
        };
        auto seed = [&](const QString &key, const QString &from) {     // a list the profile never had of its own starts from what it already scans
            if (s.contains(key)) return;
            QJsonArray a = s.value(from).toArray();
            if (a.isEmpty() && from == QLatin1String("folders") && !suggestedFolder().isEmpty()) a.append(suggestedFolder());
            s.insert(key, a);
        };
        const QString canon = QFileInfo(root).canonicalFilePath().isEmpty() ? root : QFileInfo(root).canonicalFilePath();
        if (kind == QLatin1String("music")) { seed(QStringLiteral("folders"), QStringLiteral("folders")); addDir(QStringLiteral("folders"), canon); }
        else if (kind == QLatin1String("video")) {
            QSet<QString> cats;
            for (const QString &d : std::as_const(dests)) cats.insert(QFileInfo(d).fileName());
            for (const QString &c : std::as_const(cats)) {
                const QString dir = QFileInfo(root + QLatin1Char('/') + c).canonicalFilePath();
                if (dir.isEmpty()) continue;
                if (c == QLatin1String("movies")) { seed(QStringLiteral("videoFolders"), QStringLiteral("folders")); addDir(QStringLiteral("videoFolders"), dir); }
                else {
                    QJsonObject cf = s.value(QStringLiteral("videoCategoryFolders")).toObject();
                    QJsonArray a = cf.value(c).toArray();
                    bool has = false;
                    for (const QJsonValue &v : a) has = has || v.toString() == dir;
                    if (!has) a.append(dir);
                    cf.insert(c, a);
                    s.insert(QStringLiteral("videoCategoryFolders"), cf);
                }
            }
        } else addDir(kind + QStringLiteral("Folders"), canon);
        m_store.saveSettings(profileId, s);

        // offline reviews and replies go along with the item (a move takes them with it)
        const QString nkind = kind == QLatin1String("video") ? QStringLiteral("video") : kind == QLatin1String("pictures") ? QStringLiteral("picture")
                            : kind == QLatin1String("ebooks") ? QStringLiteral("ebook") : kind == QLatin1String("audiobooks") ? QStringLiteral("audiobook")
                            : kind == QLatin1String("podcasts") ? QStringLiteral("podcast") : QString();
        if (!nkind.isEmpty()) {
            ProfileDb db;
            const bool open = db.open(m_store.dirFor(profileId) + QStringLiteral("/profile.sqlite"));
            const QHash<QString, QString> theirs = open ? db.mediaNotes() : QHash<QString, QString>();
            for (const auto &pr : r.placed) {
                const QString from = nkind + QLatin1Char(':') + pr.first, to = nkind + QLatin1Char(':') + pr.second;
                if (!m_mediaNotes.contains(from)) continue;
                if (open && !theirs.contains(to)) db.setMediaNote(to, QString::fromUtf8(QJsonDocument(m_mediaNotes.value(from)).toJson(QJsonDocument::Compact)));
                if (!copy && open) { m_mediaNotes.remove(from); if (m_db.isOpen()) m_db.setMediaNote(from, QString()); }
            }
            if (open) db.close();
            if (!copy) emit mediaNotesChanged();
        }
        if (!copy && r.done > 0) rescan();                                          // this library lets go of what moved
    }
    QVariantMap out{{QStringLiteral("ok"), r.failed == 0 && r.pendingReal == 0}, {QStringLiteral("done"), r.done}, {QStringLiteral("already"), r.already},
                    {QStringLiteral("failed"), r.failed}, {QStringLiteral("pending"), r.pendingReal}, {QStringLiteral("needsConfirm"), r.pendingReal > 0}};
    QString msg;
    if (r.pendingReal > 0) msg = QStringLiteral("%1 file(s) are on a different drive than %2's folder, so they would have to be copied for real (using disk space)%3.")
                                     .arg(r.pendingReal).arg(target->name).arg(copy ? QString() : QStringLiteral(" and the originals removed afterwards"));
    else if (r.failed > 0) msg = r.message;
    else if (r.done == 0 && r.already > 0) msg = QStringLiteral("%1 already has this").arg(target->name);
    out[QStringLiteral("message")] = msg;
    return out;
}

QString App::moveGameToProfile(const QString &path, const QString &profileId) { return transferGame(path, profileId, false); }
QString App::copyGameToProfile(const QString &path, const QString &profileId) { return transferGame(path, profileId, true); }

QString App::transferGame(const QString &path, const QString &profileId, bool copy)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    const GameListModel::Entry *e = m_games.entryForPath(path);
    if (!e) return QStringLiteral("no game selected");
    if (e->game.source == QLatin1String("android")) return QStringLiteral("games installed on this phone belong to the phone, not to a profile");
    const Profile *target = m_store.find(profileId);
    if (!target || profileId == m_profileId) return QStringLiteral("that profile is not available");
    if (target->hasPin) return QStringLiteral("that profile has a PIN: games can only be %1 a profile without one").arg(copy ? QStringLiteral("copied to") : QStringLiteral("moved to"));

    const bool manual = path.startsWith(QLatin1String("manual:"));
    const QString newPath = manual ? QStringLiteral("manual:") + QUuid::createUuid().toString(QUuid::WithoutBraces) : path;
    QJsonObject rec = m_gameMeta.value(path);
    rec.remove(QStringLiteral("removed")); rec.remove(QStringLiteral("removedName")); rec.remove(QStringLiteral("movedTo"));
    if (!manual) {
        rec.insert(QStringLiteral("moved"), true);
        rec.insert(QStringLiteral("mvSource"), e->game.source);
        rec.insert(QStringLiteral("mvSystem"), e->game.system);
        rec.insert(QStringLiteral("mvAppId"), e->game.appId);
        rec.insert(QStringLiteral("mvTitle"), e->game.title);
        if (!e->game.cover.isEmpty()) rec.insert(QStringLiteral("mvCover"), e->game.cover);
    }
    if (manual && !rec.contains(QStringLiteral("title"))) rec.insert(QStringLiteral("title"), e->title);

    ProfileDb db;                                                                 // the other profile is not open: its database is free to write
    if (!db.open(m_store.dirFor(profileId) + QStringLiteral("/profile.sqlite")))
        return QStringLiteral("could not open that profile's data: %1").arg(db.lastError());
    // never overwrite what the other profile already says about this path (their own title, notes, a removal): their shelf is theirs
    const QHash<QString, QString> theirs = db.gameMetas();
    if (!manual && theirs.contains(path)) {
        const QJsonObject o = QJsonDocument::fromJson(theirs.value(path).toUtf8()).object();
        if (!o.value(QStringLiteral("removed")).toBool()) return QStringLiteral("%1 already has this game").arg(target->name);
    }
    if (!db.setGameMeta(newPath, QString::fromUtf8(QJsonDocument(rec).toJson(QJsonDocument::Compact))))
        return QStringLiteral("could not save it in that profile: %1").arg(db.lastError());
    const QString cover = m_gameCovers.value(path);
    if (!cover.isEmpty() && QFile::exists(cover)) {
        const QString dir = m_store.dirFor(profileId) + QStringLiteral("/game-covers");
        QDir().mkpath(dir);
        const QString out = dir + QLatin1Char('/') + QString::fromLatin1(QCryptographicHash::hash(newPath.toUtf8(), QCryptographicHash::Sha1).toHex()) + QStringLiteral(".jpg");
        QFile::remove(out);
        if (QFile::copy(cover, out)) {
            QFile::setPermissions(out, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            db.setGameCoverOverride(newPath, out);
        }
    }
    const QString tilePic = m_gameCovers.value(QStringLiteral("tile:") + path);
    if (!tilePic.isEmpty() && QFile::exists(tilePic)) {
        const QString key = QStringLiteral("tile:") + newPath;
        const QString dir = m_store.dirFor(profileId) + QStringLiteral("/game-covers");
        QDir().mkpath(dir);
        const QString out = dir + QLatin1Char('/') + QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()) + QStringLiteral(".jpg");
        QFile::remove(out);
        if (QFile::copy(tilePic, out)) {
            QFile::setPermissions(out, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            db.setGameCoverOverride(key, out);
        }
    }
    db.close();

    // a game added by hand also needs to know what to start; it is the same program on this computer (a path, never a second copy of it).
    // That lives in the device-local launch file of the other profile, like it does here: never in anything that is exported.
    if (manual && m_gameLaunch.contains(path)) {
        const QString file = m_store.dirFor(profileId) + QStringLiteral("/gamelaunch.json");
        QJsonObject all;
        { QFile in(file); if (in.open(QIODevice::ReadOnly)) all = QJsonDocument::fromJson(in.readAll()).object(); }
        const GameLaunch &l = m_gameLaunch.value(path);
        all.insert(newPath, QJsonObject{{QStringLiteral("program"), l.program}, {QStringLiteral("ask"), l.ask}, {QStringLiteral("template"), l.tmpl},
                                        {QStringLiteral("args"), QJsonArray::fromStringList(l.args)}, {QStringLiteral("label"), l.label}});
        QSaveFile out(file);
        if (out.open(QIODevice::WriteOnly)) { out.write(QJsonDocument(all).toJson(QJsonDocument::Compact)); out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner); out.commit(); }
    }

    if (copy) { emit gameDetailChanged(); return {}; }                              // a copy leaves this shelf exactly as it is

    // and off this shelf (the files are not touched): a scanned game is flagged like "remove from the shelf", one added by hand is deleted
    if (manual) removeManualGame(path);
    else {
        m_gameMeta[path].insert(QStringLiteral("removed"), true);
        m_gameMeta[path].insert(QStringLiteral("removedName"), e->title);
        m_gameMeta[path].insert(QStringLiteral("movedTo"), target->name);
        saveGameMeta(path);
        reloadGames();
    }
    emit removedGamesChanged();
    emit gameDetailChanged();
    return {};
}

QVariantList App::removedGames() const
{
    QVariantList out;
    for (auto it = m_gameMeta.cbegin(); it != m_gameMeta.cend(); ++it) {
        if (!it.value().value(QStringLiteral("removed")).toBool()) continue;
        QString name = it.value().value(QStringLiteral("removedName")).toString();
        if (name.isEmpty()) name = QFileInfo(it.key()).completeBaseName();
        const QString movedTo = it.value().value(QStringLiteral("movedTo")).toString();
        if (!movedTo.isEmpty()) name += QStringLiteral(" (moved to %1)").arg(movedTo);
        out.append(QVariantMap{{QStringLiteral("path"), it.key()}, {QStringLiteral("title"), name}});
    }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("title")).toString().localeAwareCompare(b.toMap().value(QStringLiteral("title")).toString()) < 0; });
    return out;
}

QVariantList App::gameSystemChoices() const
{
    QVariantList out;
    int n = 0;
    const GameSystem *s = gameSystems(&n);
    for (int i = 0; i < n; ++i) out.append(QVariantMap{{QStringLiteral("key"), QString::fromLatin1(s[i].key)}, {QStringLiteral("name"), QString::fromLatin1(s[i].name)}});
    return out;
}

void App::saveGameMeta(const QString &path)
{
    QJsonObject &o = m_gameMeta[path];
    for (const QString &k : {QStringLiteral("title"), QStringLiteral("notes"), QStringLiteral("system")}) if (o.value(k).toString().trimmed().isEmpty()) o.remove(k);
    if (o.isEmpty()) {
        m_gameMeta.remove(path);
        if (m_db.isOpen()) m_db.setGameMeta(path, QString());
    } else if (m_db.isOpen()) {
        m_db.setGameMeta(path, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
    }
}

void App::setGameField(const QString &path, const QString &key, const QString &value)
{
    if (!profileReady() || m_guest || !m_games.entryForPath(path)) return;
    static const QStringList infoKeys = {QStringLiteral("year"), QStringLiteral("developer"), QStringLiteral("publisher"), QStringLiteral("genre"),
                                         QStringLiteral("tagline"), QStringLiteral("overview")};
    if (key != QLatin1String("title") && key != QLatin1String("notes") && key != QLatin1String("system") && !infoKeys.contains(key)) return;
    if (key == QLatin1String("system") && !value.isEmpty() && !gameSystemByKey(value)) return;     // "" goes back to what the scan found
    if (path.startsWith(QLatin1String("manual:")) && key == QLatin1String("title") && value.simplified().isEmpty()) return;   // a game added by hand keeps its name
    const QString v = (key == QLatin1String("title") ? value.simplified().left(200)
                       : key == QLatin1String("year") ? value.simplified().left(12)
                       : (infoKeys.contains(key) && key != QLatin1String("overview")) ? value.simplified().left(200)
                       : value.trimmed().left(20000));
    if (m_gameMeta.value(path).value(key).toString() == v) return;   // nothing changed: no write
    m_gameMeta[path].insert(key, v);
    saveGameMeta(path);
    if (key == QLatin1String("title") || key == QLatin1String("system")) reloadGames();   // the shelf shows the title typed here, and a game moves to the system chosen
    emit gameDetailChanged();
}

// Tags: short words of the person's own ("co-op", "finished", "with friends"); no duplicates by case, at most 40 a game.
void App::addGameTag(const QString &path, const QString &tag)
{
    if (!profileReady() || m_guest || !m_games.entryForPath(path)) return;
    const QString t = tag.simplified().left(30);
    if (t.isEmpty()) return;
    QJsonArray have = m_gameMeta.value(path).value(QStringLiteral("tags")).toArray();
    if (have.size() >= 40) return;
    for (const QJsonValue &v : have) if (v.toString().compare(t, Qt::CaseInsensitive) == 0) return;
    have.append(t);
    m_gameMeta[path].insert(QStringLiteral("tags"), have);
    saveGameMeta(path);
    reloadGames();
    emit gameDetailChanged();
}

void App::removeGameTag(const QString &path, const QString &tag)
{
    if (!profileReady() || m_guest || !m_games.entryForPath(path)) return;
    QJsonArray have = m_gameMeta.value(path).value(QStringLiteral("tags")).toArray(), keep;
    for (const QJsonValue &v : have) if (v.toString().compare(tag.simplified(), Qt::CaseInsensitive) != 0) keep.append(v);
    if (keep.size() == have.size()) return;
    if (keep.isEmpty()) m_gameMeta[path].remove(QStringLiteral("tags")); else m_gameMeta[path].insert(QStringLiteral("tags"), keep);
    saveGameMeta(path);
    reloadGames();
    emit gameDetailChanged();
}

void App::addGameReply(const QString &path, const QString &text)
{
    if (!profileReady() || m_guest || !m_games.entryForPath(path)) return;
    const QString body = text.trimmed().left(100'000);
    if (body.isEmpty()) return;
    if (!appendGameReply(path, body, profile().value(QStringLiteral("name")).toString(), false)) return;
#ifdef HOPTUNES_NET_APPS
    // Notesy answers too, when the person chose that (settings > AI > pretend chat): one line, marked AI, from what this page says. Never from the web.
    if (notesyInChat() && m_notesyReplyId == 0 && !m_guest) {
        const auto *e = m_games.entryForPath(path);
        QStringList bits{QStringLiteral("the video game \"%1\" (%2)").arg(e->title, gameSystemName(e->game.system))};
        if (!e->tags.isEmpty()) bits << QStringLiteral("tags: ") + e->tags.join(QStringLiteral(", "));
        const int id = m_notesy.quick(QStringLiteral("a reply thread about ") + bits.join(QStringLiteral("; ")) + QStringLiteral(". Answer as a friend who also likes games."), body);
        if (id > 0) { m_notesyReplyId = id; m_notesyReplyPath = path; }
    }
#endif
}

bool App::appendGameReply(const QString &path, const QString &body, const QString &by, bool ai)
{
    QJsonArray have = m_gameMeta.value(path).value(QStringLiteral("replies")).toArray();
    if (have.size() >= 500) return false;
    QJsonObject r{{QStringLiteral("id"), QUuid::createUuid().toString(QUuid::Id128)}, {QStringLiteral("text"), body},
                  {QStringLiteral("at"), QDateTime::currentSecsSinceEpoch()}, {QStringLiteral("by"), by}};
    if (ai) r.insert(QStringLiteral("ai"), true);
    have.append(r);
    m_gameMeta[path].insert(QStringLiteral("replies"), have);
    saveGameMeta(path);
    emit gameDetailChanged();
    return true;
}

void App::removeGameReply(const QString &path, const QString &id)
{
    if (!profileReady() || m_guest || !m_games.entryForPath(path)) return;
    const QJsonArray have = m_gameMeta.value(path).value(QStringLiteral("replies")).toArray();
    QJsonArray keep;
    for (const QJsonValue &v : have) if (v.toObject().value(QStringLiteral("id")).toString() != id) keep.append(v);
    if (keep.size() == have.size()) return;
    if (keep.isEmpty()) m_gameMeta[path].remove(QStringLiteral("replies")); else m_gameMeta[path].insert(QStringLiteral("replies"), keep);
    saveGameMeta(path);
    emit gameDetailChanged();
}

// ---- offline reviews and replies for videos, ebooks, audiobooks, pictures and podcasts (one store, keyed "<kind>:<key>") ----
namespace {
bool mediaKindOk(const QString &k) { return k == QLatin1String("video") || k == QLatin1String("ebook") || k == QLatin1String("audiobook") || k == QLatin1String("picture") || k == QLatin1String("podcast") || k == QLatin1String("recomp")
                                           || k == QLatin1String("artist") || k == QLatin1String("album") || k == QLatin1String("song"); }
}

QVariantMap App::mediaNote(const QString &kind, const QString &key) const
{
    QVariantMap out{{QStringLiteral("reviewScore"), 0}, {QStringLiteral("reviewStars"), 0}, {QStringLiteral("reviewRecommend"), QString()}, {QStringLiteral("reviewText"), QString()}, {QStringLiteral("replies"), QVariantList()}};
    if (!mediaKindOk(kind) || key.isEmpty()) return out;
    const QJsonObject o = m_mediaNotes.value(kind + QLatin1Char(':') + key);
    const QJsonObject r = o.value(QStringLiteral("review")).toObject();
    out[QStringLiteral("reviewScore")] = r.value(QStringLiteral("score")).toInt();
    out[QStringLiteral("reviewStars")] = r.value(QStringLiteral("stars")).toInt();
    out[QStringLiteral("reviewRecommend")] = r.value(QStringLiteral("recommend")).toString();
    out[QStringLiteral("reviewText")] = r.value(QStringLiteral("text")).toString();
    out[QStringLiteral("replies")] = o.value(QStringLiteral("replies")).toArray().toVariantList();
    return out;
}

static void saveMediaNote(App *app, ProfileDb &db, QHash<QString, QJsonObject> &all, const QString &ref)
{
    Q_UNUSED(app)
    const QJsonObject o = all.value(ref);
    if (o.isEmpty()) { all.remove(ref); if (db.isOpen()) db.setMediaNote(ref, QString()); }
    else if (db.isOpen()) db.setMediaNote(ref, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

void App::setMediaReview(const QString &kind, const QString &key, int score, int stars, const QString &recommend, const QString &text)
{
    if (!profileReady() || m_guest || !mediaKindHasReview(kind) || key.isEmpty() || key.size() > 4000) return;
    QJsonObject r;
    if (score >= 1 && score <= 10) r.insert(QStringLiteral("score"), score);
    if (stars >= 1 && stars <= 5) r.insert(QStringLiteral("stars"), stars);
    if (recommend == QLatin1String("yes") || recommend == QLatin1String("no")) r.insert(QStringLiteral("recommend"), recommend);
    const QString body = text.left(1'000'000);
    if (!body.trimmed().isEmpty()) r.insert(QStringLiteral("text"), body);
    const QString ref = kind + QLatin1Char(':') + key;
    QJsonObject o = m_mediaNotes.value(ref);
    if (o.value(QStringLiteral("review")).toObject() == r) return;
    if (r.isEmpty()) o.remove(QStringLiteral("review")); else o.insert(QStringLiteral("review"), r);
    m_mediaNotes.insert(ref, o);
    saveMediaNote(this, m_db, m_mediaNotes, ref);
    emit mediaNotesChanged();
}

void App::addMediaReply(const QString &kind, const QString &key, const QString &text)
{
    if (!profileReady() || m_guest || !mediaKindHasReplies(kind) || key.isEmpty() || key.size() > 4000) return;
    const QString body = text.trimmed().left(100'000);
    if (body.isEmpty()) return;
    const QString ref = kind + QLatin1Char(':') + key;
    QJsonObject o = m_mediaNotes.value(ref);
    QJsonArray have = o.value(QStringLiteral("replies")).toArray();
    if (have.size() >= 500) return;
    have.append(QJsonObject{{QStringLiteral("id"), QUuid::createUuid().toString(QUuid::Id128)}, {QStringLiteral("text"), body},
                            {QStringLiteral("at"), QDateTime::currentSecsSinceEpoch()}, {QStringLiteral("by"), profile().value(QStringLiteral("name")).toString()}});
    o.insert(QStringLiteral("replies"), have);
    m_mediaNotes.insert(ref, o);
    saveMediaNote(this, m_db, m_mediaNotes, ref);
    emit mediaNotesChanged();
}

void App::removeMediaReply(const QString &kind, const QString &key, const QString &id)
{
    if (!profileReady() || m_guest || !mediaKindHasReplies(kind)) return;
    const QString ref = kind + QLatin1Char(':') + key;
    QJsonObject o = m_mediaNotes.value(ref);
    const QJsonArray have = o.value(QStringLiteral("replies")).toArray();
    QJsonArray keep;
    for (const QJsonValue &v : have) if (v.toObject().value(QStringLiteral("id")).toString() != id) keep.append(v);
    if (keep.size() == have.size()) return;
    if (keep.isEmpty()) o.remove(QStringLiteral("replies")); else o.insert(QStringLiteral("replies"), keep);
    m_mediaNotes.insert(ref, o);
    saveMediaNote(this, m_db, m_mediaNotes, ref);
    emit mediaNotesChanged();
}

void App::setGameReview(const QString &path, int score, int stars, const QString &recommend, const QString &text)
{
    if (!profileReady() || m_guest || !m_games.entryForPath(path)) return;
    QJsonObject r;
    if (score >= 1 && score <= 10) r.insert(QStringLiteral("score"), score);
    if (stars >= 1 && stars <= 5) r.insert(QStringLiteral("stars"), stars);
    if (recommend == QLatin1String("yes") || recommend == QLatin1String("no")) r.insert(QStringLiteral("recommend"), recommend);
    const QString body = text.left(1'000'000);          // "unlimited" in practice; a megabyte is a very long essay
    if (!body.trimmed().isEmpty()) r.insert(QStringLiteral("text"), body);
    const QJsonObject before = m_gameMeta.value(path).value(QStringLiteral("review")).toObject();
    if (r == before) return;
    if (r.isEmpty()) m_gameMeta[path].remove(QStringLiteral("review")); else m_gameMeta[path].insert(QStringLiteral("review"), r);
    saveGameMeta(path);
    emit gameDetailChanged();
}

QString App::setGameCover(const QString &path, const QUrl &image)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    if (!m_games.entryForPath(path)) return QStringLiteral("no game selected");
    const QString file = image.isLocalFile() ? image.toLocalFile() : image.toString();
    const QFileInfo fi(file);
    if (!fi.isFile()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (fi.size() > 40 * 1024 * 1024) return QStringLiteral("that picture is too large (over 40 MB)");
    QImageReader reader(file);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (sz.isValid() && qint64(sz.width()) * sz.height() > 120'000'000) return QStringLiteral("that picture is too large");
    return saveGameCoverImage(path, reader.read());
}

// A cover that came as bytes (SteamGridDB's): the same limits as a file the person picked.
QString App::setGameCoverFromData(const QString &path, const QByteArray &bytes)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    if (!m_games.entryForPath(path)) return QStringLiteral("no game selected");
    if (bytes.isEmpty() || bytes.size() > 40 * 1024 * 1024) return QStringLiteral("that picture is too large or empty");
    QBuffer buf;
    buf.setData(bytes);
    buf.open(QIODevice::ReadOnly);
    QImageReader reader(&buf);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (sz.isValid() && qint64(sz.width()) * sz.height() > 120'000'000) return QStringLiteral("that picture is too large");
    return saveGameCoverImage(path, reader.read());
}

QString App::saveGameCoverImage(const QString &path, QImage img)
{
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (img.width() > 600 || img.height() > 900)
        img = img.scaled(600, 900, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QString dir = m_store.dirFor(m_profileId) + QStringLiteral("/game-covers");
    QDir().mkpath(dir);
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString out = dir + QLatin1Char('/') + hash + QStringLiteral(".jpg");
    if (!img.convertToFormat(QImage::Format_RGB32).save(out, "JPG", 88)) return QStringLiteral("could not save the picture");
    QFile::setPermissions(out, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!m_db.setGameCoverOverride(path, out)) return QStringLiteral("could not save the change");
    m_gameCovers[path] = out;
    reloadGames();
    emit gameDetailChanged();
    return {};
}

// ---- SteamGridDB: the person's own key, and the covers they pick ----

QString App::gridDbKeyFile() const { return m_store.dirFor(m_profileId) + QStringLiteral("/steamgriddb.key"); }

QString App::setGridDbKey(const QString &key)
{
    const QString k = key.trimmed();
    if (!plausibleGridDbKey(k)) return QStringLiteral("that does not look like a SteamGridDB key (letters, digits, - and _)");
    if (!profileReady()) return QStringLiteral("no profile open");
    if (!m_guest) {
        QSaveFile f(gridDbKeyFile());
        if (!f.open(QIODevice::WriteOnly)) return QStringLiteral("could not save the key");
        f.write(k.toUtf8());
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        if (!f.commit()) return QStringLiteral("could not save the key");
    }
#ifdef HOPTUNES_NET_APPS
    m_gridDb.setKey(k);
#endif
    m_gridDbHasKey = true;
    emit gridDbKeyChanged();
    return {};
}

void App::clearGridDbKey()
{
    if (!profileReady()) return;
#ifdef HOPTUNES_NET_APPS
    m_gridDb.close();
    m_gridDb.setKey(QString());
#endif
    if (!m_guest) QFile::remove(gridDbKeyFile());
    m_gridDbHasKey = false;
    emit gridDbKeyChanged();
}

void App::gridDbPick(const QString &gamePath, const QString &url)
{
#ifdef HOPTUNES_NET_APPS
    if (!profileReady() || m_guest) { emit gridDbPicked(QStringLiteral("no profile open")); return; }
    QPointer<App> self(this);
    m_gridDb.download(url, [self, gamePath](QByteArray bytes, QString error) {
        if (!self) return;
        if (!error.isEmpty()) { emit self->gridDbPicked(error); return; }
        emit self->gridDbPicked(self->setGameCoverFromData(gamePath, bytes));
    });
#else
    Q_UNUSED(gamePath) Q_UNUSED(url)
    emit gridDbPicked(QStringLiteral("this build has no networked apps"));
#endif
}

void App::setGameTileFrame(const QString &path, double zoom, double panX, double panY)
{
    if (!profileReady() || m_guest || !m_games.entryForPath(path)) return;
    QJsonObject &o = m_gameMeta[path];
    auto put = [&o](const char *key, double v, double neutral) {
        if (qAbs(v - neutral) < 0.0005) o.remove(QLatin1String(key)); else o.insert(QLatin1String(key), v);
    };
    put("tileZoom", qBound(1.0, zoom, 4.0), 1.0);
    put("tilePanX", qBound(-1.0, panX, 1.0), 0.0);
    put("tilePanY", qBound(-1.0, panY, 1.0), 0.0);
    saveGameMeta(path);
    reloadGames();
    emit gameDetailChanged();
}

QString App::setGameTilePicture(const QString &path, const QUrl &image)
{
    if (!profileReady() || m_guest) return QStringLiteral("no profile open");
    if (!m_games.entryForPath(path)) return QStringLiteral("no game selected");
    const QString file = image.isLocalFile() ? image.toLocalFile() : image.toString();
    const QFileInfo fi(file);
    if (!fi.isFile()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (fi.size() > 40 * 1024 * 1024) return QStringLiteral("that picture is too large (over 40 MB)");
    QImageReader reader(file);
    reader.setAutoTransform(true);
    const QSize sz = reader.size();
    if (sz.isValid() && qint64(sz.width()) * sz.height() > 120'000'000) return QStringLiteral("that picture is too large");
    QImage img = reader.read();
    if (img.isNull()) return QStringLiteral("that file is not a picture hop-tunes can read");
    if (img.width() > 900 || img.height() > 900) img = img.scaled(900, 900, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QString key = QStringLiteral("tile:") + path;
    const QString dir = m_store.dirFor(m_profileId) + QStringLiteral("/game-covers");
    QDir().mkpath(dir);
    const QString out = dir + QLatin1Char('/') + QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()) + QStringLiteral(".jpg");
    if (!img.convertToFormat(QImage::Format_RGB32).save(out, "JPG", 90)) return QStringLiteral("could not save the picture");
    QFile::setPermissions(out, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!m_db.setGameCoverOverride(key, out)) return QStringLiteral("could not save the change");
    m_gameCovers[key] = out;
    // a new picture starts centred and unzoomed
    m_gameMeta[path].remove(QStringLiteral("tileZoom")); m_gameMeta[path].remove(QStringLiteral("tilePanX")); m_gameMeta[path].remove(QStringLiteral("tilePanY"));
    saveGameMeta(path);
    reloadGames();
    emit gameDetailChanged();
    return {};
}

void App::clearGameTile(const QString &path)
{
    if (!profileReady() || m_guest || !m_games.entryForPath(path)) return;
    const QString key = QStringLiteral("tile:") + path;
    if (m_gameCovers.contains(key)) {
        m_db.setGameCoverOverride(key, QString());
        QFile::remove(m_gameCovers.take(key));
    }
    m_gameMeta[path].remove(QStringLiteral("tileZoom")); m_gameMeta[path].remove(QStringLiteral("tilePanX")); m_gameMeta[path].remove(QStringLiteral("tilePanY"));
    saveGameMeta(path);
    reloadGames();
    emit gameDetailChanged();
}

void App::clearGameCover(const QString &path)
{
    if (!profileReady() || m_guest || !m_gameCovers.contains(path)) return;
    if (!m_db.setGameCoverOverride(path, QString())) return;
    QFile::remove(m_gameCovers.take(path));
    reloadGames();
    emit gameDetailChanged();
}

} // namespace hop
