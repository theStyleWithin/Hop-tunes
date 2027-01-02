// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include "core/AppsLayout.h"
#include "core/Launcher.h"
#include "core/Speech.h"
#include "core/ProfileStore.h"
#include "library/CollectionModels.h"
#include "library/EpubBook.h"
#include "library/LibraryWatcher.h"
#include "library/ProfileDb.h"
#include "library/SectionIndex.h"
#include "library/SectionListModel.h"
#include "library/SectionScanner.h"
#include "library/Scanner.h"
#include "library/TrackIndex.h"
#include "library/TrackListModel.h"
#include "library/GameIndex.h"
#include "library/GameListModel.h"
#include "library/GameScanner.h"
#include "library/VideoIndex.h"
#include "library/VideoListModel.h"
#include "library/VideoScanner.h"
#include "playback/GstVideoPlayer.h"
#include "core/Paths.h"
#include "game/AlbumFall.h"
#include "game/AnalysisGuard.h"
#include "game/MusyNoteGame.h"
#include "game/NekoCafeGame.h"
#include "game/PinballGame.h"
#include "voice/MicCapture.h"
#include "voice/SpeechEngine.h"
#include "voice/VoiceCommands.h"
#ifdef HOPTUNES_NET_APPS
#include "apps/KickClient.h"
#include "apps/AppHealth.h"
#include "apps/DeviantArtClient.h"
#include "apps/ArchiveClient.h"
#include "apps/LundukeClient.h"
#include "apps/RecompClient.h"
#include "apps/GridDbClient.h"
#include "apps/Notesy.h"
#include "apps/CoreClient.h"
#include "apps/UpdateClient.h"
#include "apps/OfflineDownloads.h"
#include "apps/OfflineStore.h"
#include "apps/StreamDock.h"
#include "net/AppNet.h"
#endif
#include "game/AudioAnalyzer.h"
#include "game/Gamepad.h"
#include "ui/KeyboardPolicy.h"
#include "ui/PadNav.h"
#include "emu/EmuSession.h"
#include "playback/Player.h"

#include <QJsonObject>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QObject>
#include <memory>
#include <QSet>
#include <QStringList>
#include <QHash>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class QQmlEngine;

namespace hop {

struct ProfileArchive;

// The object QML talks to: profiles, library, scanning, playback. Nothing loads until a
// profile (or guest mode) is open; each profile has its own watched folders and settings
// over the one shared track index (spec §3).
class App : public QObject {
    Q_OBJECT
    Q_PROPERTY(hop::TrackListModel *songs READ songs CONSTANT)
    Q_PROPERTY(hop::Player *player READ player CONSTANT)
    // Now playing: the visualizer and the games listen to the music through `audio`; `albumFall` is the game and
    // `gamepad` a connected controller. `gameSettings` holds this profile's choices (visualizer, backdrop, chat).
    Q_PROPERTY(hop::AudioAnalyzer *audio READ audio CONSTANT)
    Q_PROPERTY(hop::AlbumFall *albumFall READ albumFall CONSTANT)
    Q_PROPERTY(hop::MusyNoteGame *musyNote READ musyNote CONSTANT)
    Q_PROPERTY(hop::NekoCafeGame *neko READ neko CONSTANT)
    Q_PROPERTY(hop::PinballGame *pinball READ pinball CONSTANT)
    Q_PROPERTY(hop::Gamepad *gamepad READ gamepad CONSTANT)
    Q_PROPERTY(hop::PadNav *padNav READ padNav CONSTANT)                                // moving around with a controller
    Q_PROPERTY(hop::KeyboardPolicy *keyboard READ keyboard CONSTANT)                    // whose on-screen keyboard (Hop-tunes', the system's)
    Q_PROPERTY(bool bigPicture READ bigPicture WRITE setBigPicture NOTIFY bigPictureChanged)   // the couch / controller mode: fullscreen, a home screen of big tiles
    Q_PROPERTY(bool bigPictureStart READ bigPictureStart WRITE setBigPictureStart NOTIFY bigPictureStartChanged)   // open Hop-tunes in it (settings > games)
    Q_PROPERTY(QVariantMap gameSettings READ gameSettings NOTIFY gameSettingsChanged)
    // The visualizer and games listen to the music through an optional tap. True when the last run ended while it was on (a
    // crash), so it was switched off until the person turns it back on in settings. Music never depends on it.
    Q_PROPERTY(bool analysisSafeMode READ analysisSafeMode NOTIFY gameSettingsChanged)
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
    // Folders the videos tab scans: its own list once the profile has set one, else the shared media folders.
    Q_PROPERTY(QStringList videoFolders READ videoFolders NOTIFY foldersChanged)
    Q_PROPERTY(QStringList videoCategories READ videoCategories CONSTANT)   // movies, shows, cartoons, anime, other
    Q_PROPERTY(QString videoCategory READ videoCategory WRITE setVideoCategory NOTIFY videoCategoryChanged)   // the videos tab shows this one
    Q_PROPERTY(QVariantMap videoCategoryFolders READ videoCategoryFolders NOTIFY foldersChanged)   // category -> [paths]
    // Pictures, audiobooks, ebooks and podcasts: each has its own models and folder list.
    // The extra sections that are switched on, in tab order (single source of truth for the UI).
    Q_PROPERTY(QStringList sectionKinds READ sectionKinds CONSTANT)
    Q_PROPERTY(hop::SectionListModel *pictures READ pictures CONSTANT)
    Q_PROPERTY(QVariantList pictureAlbums READ pictureAlbums NOTIFY pictureAlbumsChanged)   // one per folder: dir, name, count, cover
    Q_PROPERTY(QString pictureAlbum READ pictureAlbum NOTIFY pictureAlbumChanged)   // the open album's folder, "" = the album list
    Q_PROPERTY(hop::SectionListModel *pictureAlbumItems READ pictureAlbumItems CONSTANT)   // the pictures of the open album
    // Folder slots (like picture albums) for audiobooks and podcasts: kind -> [{dir, name, renamed, count, cover}],
    // kind -> the open slot's folder ("" = the slot list), and the items of that open slot.
    Q_PROPERTY(QVariantMap sectionSlots READ sectionSlots NOTIFY sectionSlotsChanged)
    Q_PROPERTY(QVariantMap sectionOpenSlot READ sectionOpenSlot NOTIFY sectionSlotsChanged)
    // Videos: the current category's folders as slots, and the open one ("" = the slot list).
    Q_PROPERTY(QVariantList videoSlots READ videoSlots NOTIFY videoSlotsChanged)
    Q_PROPERTY(QString videoSlot READ videoSlot NOTIFY videoSlotsChanged)
    Q_PROPERTY(hop::SectionListModel *audiobooks READ audiobooks CONSTANT)
    Q_PROPERTY(hop::SectionListModel *ebooks READ ebooks CONSTANT)
    Q_PROPERTY(hop::SectionListModel *podcasts READ podcasts CONSTANT)
    // The open ebook (EPUB reader).
    Q_PROPERTY(bool bookOpen READ bookOpen NOTIFY bookChanged)
    Q_PROPERTY(QString bookTitle READ bookTitle NOTIFY bookChanged)
    Q_PROPERTY(QString bookAuthor READ bookAuthor NOTIFY bookChanged)
    Q_PROPERTY(int bookChapterIndex READ bookChapterIndex NOTIFY bookChanged)
    Q_PROPERTY(int bookChapterCount READ bookChapterCount NOTIFY bookChanged)
    Q_PROPERTY(QString bookChapterHtml READ bookChapterHtml NOTIFY bookChanged)
    Q_PROPERTY(QStringList bookChapterTitles READ bookChapterTitles NOTIFY bookChanged)
    Q_PROPERTY(double bookResumeFraction READ bookResumeFraction NOTIFY bookChanged)   // scroll position within the chapter
    Q_PROPERTY(QVariantMap sectionFolders READ sectionFolders NOTIFY sectionFoldersChanged)   // key -> [paths]
    Q_PROPERTY(QVariantMap sectionStatus READ sectionStatus NOTIFY sectionStatusChanged)      // key -> {scanning, done, total}
    // The game shelf (collection -> games): Steam games and ROMs found in the folders the person added; browse only.
    Q_PROPERTY(hop::GameListModel *games READ games CONSTANT)
    Q_PROPERTY(QVariantList programs READ programs NOTIFY programsChanged)               // programs the person dragged onto the apps page: [{id, name, blurb (the path), icon, program, net, letter}]
    Q_PROPERTY(bool programsAvailable READ programsAvailable NOTIFY programsChanged)      // false in a guest session and in a sandbox (Flatpak, a phone): nothing can be added or started
    Q_PROPERTY(QString programsProblem READ programsProblem NOTIFY programsChanged)       // why not, as a plain sentence ("" when available)
    Q_PROPERTY(QStringList gamesFolders READ gamesFolders NOTIFY gamesFoldersChanged)
    Q_PROPERTY(QVariantList removedGames READ removedGames NOTIFY removedGamesChanged)   // games taken off the shelf: [{path, title}]
    Q_PROPERTY(QVariantMap gamesStatus READ gamesStatus NOTIFY gamesStatusChanged)            // {scanning, done, total}
    Q_PROPERTY(bool androidGamesAvailable READ androidGamesAvailable CONSTANT)                // true on a phone: it can list the games installed on it
    Q_PROPERTY(bool androidGames READ androidGames WRITE setAndroidGames NOTIFY androidGamesChanged)   // show them on the shelf (off until the person switches it on)
    Q_PROPERTY(QString gamesShelfMode READ gamesShelfMode WRITE setGamesShelfMode NOTIFY gamesShelfModeChanged)   // "covers" (a wall of covers) | "bookshelf" (spines on shelves, some leaning out) | "menu" (pages of glass tiles, like the apps tab) | "recomps" (the recomps list and your own)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(int scanDone READ scanDone NOTIFY scanProgressChanged)
    Q_PROPERTY(int scanTotal READ scanTotal NOTIFY scanProgressChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    // collection › music › artists (three panes) and albums
    Q_PROPERTY(hop::ArtistListModel *artists READ artists CONSTANT)
    Q_PROPERTY(hop::AlbumListModel *artistAlbums READ artistAlbums CONSTANT)
    Q_PROPERTY(hop::AlbumListModel *allAlbums READ allAlbums CONSTANT)
    Q_PROPERTY(hop::TrackListModel *albumSongs READ albumSongs CONSTANT)
    Q_PROPERTY(int selectedArtist READ selectedArtist NOTIFY selectionChanged)
    Q_PROPERTY(int selectedAlbum READ selectedAlbum NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedArtistName READ selectedArtistName NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedAlbumTitle READ selectedAlbumTitle NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedAlbumArt READ selectedAlbumArt NOTIFY selectionChanged)
    Q_PROPERTY(int selectedAlbumYear READ selectedAlbumYear NOTIFY selectionChanged)
    Q_PROPERTY(QStringList mosaicArt READ mosaicArt NOTIFY libraryChanged)   // cover URLs for now playing
    // profiles (spec §3)
    Q_PROPERTY(bool profileReady READ profileReady NOTIFY profileChanged)
    Q_PROPERTY(bool guest READ guest NOTIFY profileChanged)
    Q_PROPERTY(QVariantMap profile READ profile NOTIFY profileChanged)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)               // the ones the picker shows (not the hidden ones)
    Q_PROPERTY(QVariantList hiddenProfiles READ hiddenProfiles NOTIFY profilesChanged)   // hidden from the picker, listed in settings
    Q_PROPERTY(int profileCount READ profileCount NOTIFY profilesChanged)                // all of them, hidden or not
    Q_PROPERTY(QString accent READ accent NOTIFY profileChanged)
    Q_PROPERTY(QStringList accents READ accents CONSTANT)
    Q_PROPERTY(QString suggestedFolder READ suggestedFolder CONSTANT)
    Q_PROPERTY(QUrl suggestedFolderUrl READ suggestedFolderUrl CONSTANT)
    // search (spec §4.2)
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchChanged)
    Q_PROPERTY(int librarySize READ librarySize NOTIFY libraryChanged)
    // playlists (spec §7)
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY playlistsChanged)
    Q_PROPERTY(QString selectedPlaylist READ selectedPlaylist NOTIFY playlistSelectionChanged)
    Q_PROPERTY(QVariantMap selectedPlaylistInfo READ selectedPlaylistInfo NOTIFY playlistSelectionChanged)
    Q_PROPERTY(hop::TrackListModel *playlistSongs READ playlistSongs CONSTANT)
    // quickplay (spec §4.4)
    Q_PROPERTY(QVariantList quickplayPinned READ quickplayPinned NOTIFY quickplayChanged)
    Q_PROPERTY(QVariantList quickplayHistory READ quickplayHistory NOTIFY quickplayChanged)
    Q_PROPERTY(QVariantList quickplayNew READ quickplayNew NOTIFY quickplayChanged)
    Q_PROPERTY(QVariantList quickplayLast READ quickplayLast NOTIFY quickplayChanged)       // the songs played most recently (with when)
    Q_PROPERTY(QVariantList quickplayMost READ quickplayMost NOTIFY quickplayChanged)       // the songs played most often (with how many times): the play activity
    Q_PROPERTY(QVariantMap quickplayShow READ quickplayShow NOTIFY quickplayShowChanged)    // which parts of quickplay this person shows: pinned history new last activity
    Q_PROPERTY(QVariantList genres READ genres NOTIFY genresChanged)                         // the genres typed in per song: [{name, count}]
    Q_PROPERTY(hop::TrackListModel *genreSongs READ genreSongs CONSTANT)
    Q_PROPERTY(QString selectedGenre READ selectedGenre NOTIFY genresChanged)
    Q_PROPERTY(QStringList djArtists READ djArtists NOTIFY libraryChanged)
    Q_PROPERTY(QString djSeed READ djSeed NOTIFY djChanged)
    Q_PROPERTY(bool currentHearted READ currentHearted NOTIFY statsChanged)
    // appearance (spec §4.5), per profile
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY appearanceChanged)        // dark | light | system
    Q_PROPERTY(bool lightTheme READ lightTheme NOTIFY appearanceChanged)
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY appearanceChanged)
    Q_PROPERTY(bool blurHiddenProfiles READ blurHiddenProfiles WRITE setBlurHiddenProfiles NOTIFY blurHiddenProfilesChanged)   // hidden profiles show blurred names and pictures in the picker
    Q_PROPERTY(bool gamesPauseMusic READ gamesPauseMusic WRITE setGamesPauseMusic NOTIFY gamesPauseMusicChanged)   // starting a game pauses the music (on by default)
    Q_PROPERTY(bool systemThemeAvailable READ systemThemeAvailable CONSTANT)
    // videos (spec §5b)
    Q_PROPERTY(hop::VideoListModel *videos READ videos CONSTANT)
    Q_PROPERTY(bool videoScanning READ videoScanning NOTIFY videoScanProgressChanged)
    Q_PROPERTY(int videoScanDone READ videoScanDone NOTIFY videoScanProgressChanged)
    Q_PROPERTY(int videoScanTotal READ videoScanTotal NOTIFY videoScanProgressChanged)
    // The details page of one video (opened by clicking a tile; nothing plays until Play is pressed).
    Q_PROPERTY(int videoDetailRow READ videoDetailRow NOTIFY videoDetailChanged)       // -1 = not open
    Q_PROPERTY(QVariantMap videoDetail READ videoDetail NOTIFY videoDetailChanged)
    // How video is shown: "window" (video with the movie's details and an up-next list), "theater" (a wide video
    // with the details below) or "fullscreen". The profile's default; the player can switch for the moment.
    Q_PROPERTY(QString videoViewStyle READ videoViewStyle WRITE setVideoViewStyle NOTIFY videoViewStyleChanged)
    Q_PROPERTY(QObject *downloads READ downloadsObject CONSTANT)  // offline downloads of Kick streams and clips (null without the networked apps)
    Q_PROPERTY(QObject *offline READ offlineObject CONSTANT)    // the room set aside for offline Kick (null without the networked apps)
    Q_PROPERTY(QObject *dock READ dockObject CONSTANT)          // the live stream that keeps playing after the Kick app is left (null without the networked apps)
    Q_PROPERTY(QObject *emu READ emuObject CONSTANT)                    // the game running in the built-in libretro front end (see EmuSession)
    Q_PROPERTY(QVariantMap coreStatus READ coreStatus NOTIFY coresChanged)   // the core download going on: {state, id, error, downloaded}
    Q_PROPERTY(QObject *updates READ updatesObject CONSTANT)           // checking for a new Hop-tunes, installing it and going back (settings > about; null without the networked apps)
    Q_PROPERTY(QObject *notesy READ notesyObject CONSTANT)             // Notesy, the offline chat friend (null in builds without the networked apps)
    Q_PROPERTY(bool notesyInChat READ notesyInChat WRITE setNotesyInChat NOTIFY notesyInChatChanged)   // Notesy answers in the pretend live chats (off until chosen; needs the AI tab on)
    Q_PROPERTY(int notesyChatRate READ notesyChatRate WRITE setNotesyChatRate NOTIFY notesyInChatChanged)   // how often she speaks up on her own in a pretend chat: 0 only when spoken to, 1 rarely .. 4 very chatty
    Q_PROPERTY(bool voiceEnabled READ voiceEnabled WRITE setVoiceEnabled NOTIFY voiceChanged)   // voice commands: off until the person turns them on (settings > voice commands)
    Q_PROPERTY(QString voiceWake READ voiceWake WRITE setVoiceWake NOTIFY voiceChanged)         // the wake word, "computer" unless changed
    Q_PROPERTY(QString voiceStatus READ voiceStatus NOTIFY voiceStatusChanged)                    // off | listening | muted | or the plain reason it cannot listen
    Q_PROPERTY(bool voiceListening READ voiceListening NOTIFY voiceStatusChanged)                 // the microphone is open right now: an indicator is shown whenever this is true
    Q_PROPERTY(bool voiceAvailable READ voiceAvailable CONSTANT)                                   // this build can use a microphone at all (the mic button is shown only then)
    Q_PROPERTY(bool voiceDictating READ voiceDictating WRITE setVoiceDictation NOTIFY voiceStatusChanged)   // talking to Notesy: the microphone is open for any words until it is switched off again
    Q_PROPERTY(QString voiceDictationProblem READ voiceDictationProblem NOTIFY voiceStatusChanged)   // why talking to Notesy could not start ("" when it could)
    Q_PROPERTY(bool voiceMuted READ voiceMuted WRITE setVoiceMuted NOTIFY voiceStatusChanged)     // the mute switch: the microphone is closed until it is switched back
    Q_PROPERTY(double voiceLevel READ voiceLevel NOTIFY voiceLevelChanged)                        // how loud the microphone hears things (a meter in settings)
    Q_PROPERTY(bool voiceWakeKnown READ voiceWakeKnown NOTIFY voiceStatusChanged)                 // the speech model knows the wake word (a word it does not know can never be heard)
    Q_PROPERTY(QVariantList voiceAliases READ voiceAliases NOTIFY voiceChanged)                 // the person's own wording: {from, to, group, known} (known: the speech model can hear the words)
    Q_PROPERTY(QVariantList voiceCatalog READ voiceCatalog NOTIFY voiceChanged)                 // every command, grouped, for the settings page
    Q_PROPERTY(QStringList voiceExamples READ voiceExamples NOTIFY voiceChanged)                // a few things to say, with the wake word in front
    Q_PROPERTY(QString notRunnableName READ notRunnableName NOTIFY notRunnableChanged)           // the name of a file just refused only because it is not marked as a program ("" when none): the screen offers to mark it
    Q_PROPERTY(QString voiceHeard READ voiceHeard NOTIFY voiceHeardChanged)                       // the last words the speech engine heard, command or not (settings shows them: nothing is kept)
    Q_PROPERTY(bool voiceNoSound READ voiceNoSound NOTIFY voiceStatusChanged)                     // the microphone is open but no sound has arrived for a few seconds
    Q_PROPERTY(QString voiceDevice READ voiceDevice WRITE setVoiceDevice NOTIFY voiceChanged)     // the microphone chosen ("" = the system's choice)
    Q_PROPERTY(QVariantList voiceDevices READ voiceDevices NOTIFY voiceDevicesChanged)            // the microphones found: [{id, name}]
    Q_PROPERTY(QString voiceCaption READ voiceCaption NOTIFY voiceCaptionChanged)               // what was understood and what was done, for a caption on screen
    Q_PROPERTY(bool notesyEnabled READ notesyEnabled WRITE setNotesyEnabled NOTIFY notesyEnabledChanged)   // the AI tab: off until the person turns it on (settings > AI)
    Q_PROPERTY(QObject *gridDb READ gridDbObject CONSTANT)             // the SteamGridDB cover search for the game shelf (null in builds without the networked apps)
    Q_PROPERTY(bool gridDbHasKey READ gridDbHasKey NOTIFY gridDbKeyChanged)   // the person has given their own SteamGridDB key
    Q_PROPERTY(QObject *recomps READ recompsObject CONSTANT)          // the recomps part of the game shelf: the list of recomps and the person's own list (null in builds without the networked apps)
    Q_PROPERTY(QObject *archive READ archiveObject CONSTANT)           // the Internet Archive app's data (null in builds without the networked apps)
    Q_PROPERTY(QObject *lunduke READ lundukeObject CONSTANT)           // the Lunduke news app's data (null in builds without the networked apps)
    Q_PROPERTY(QObject *reader READ readerObject CONSTANT)             // read aloud through a speech program already installed on this computer (nothing is sent anywhere)
    Q_PROPERTY(QObject *deviantart READ deviantartObject CONSTANT)   // the DeviantArt app's data (null in builds without the networked apps)
    Q_PROPERTY(QObject *appHealth READ appHealthObject CONSTANT)   // the three health lights above the apps grid (null in builds without the networked apps)
    Q_PROPERTY(QObject *kick READ kickObject CONSTANT)          // the Kick app's data (null in builds without the networked apps)
    Q_PROPERTY(bool netAppsBuilt READ netAppsBuilt CONSTANT)
    Q_PROPERTY(QStringList netAllowedApps READ netAllowedApps NOTIFY appNetChanged)   // the apps the person has allowed to use the internet
    Q_PROPERTY(QObject *appNetGateway READ gatewayObject CONSTANT)
    Q_PROPERTY(QString appsBackground READ appsBackground NOTIFY appsBackgroundChanged)        // the picture behind the apps grid ("" = the theme's own look)
    Q_PROPERTY(QVariantList appsBackgrounds READ appsBackgrounds NOTIFY appsBackgroundChanged)  // the person's own pictures: {id, url, luma}
    Q_PROPERTY(QString gamesBackground READ gamesBackground NOTIFY appsBackgroundChanged)      // the picture behind the games menu (one of the same pictures; "" = the theme's own look)
    Q_PROPERTY(int gamesDim READ gamesDim WRITE setGamesDim NOTIFY appsBackgroundChanged)       // how much it is darkened there, 0 to 60 percent
    Q_PROPERTY(QVariantMap textColors READ textColors NOTIFY lookChanged)                       // text colour per area of the window: {area: "" | "#rrggbb" | "rainbow"}
    Q_PROPERTY(QString mainBackground READ mainBackground NOTIFY lookChanged)                   // behind the whole window: "" (the theme's own), "#rrggbb", "grad:#a,#b" or "photo:<id>"
    Q_PROPERTY(QString lookProblem READ lookProblem NOTIFY lookChanged)                         // why the last colour or background was refused, or what was put back ("" = nothing to say)
    Q_PROPERTY(double backdropLuma READ backdropLuma NOTIFY lookChanged)                        // how light what is behind the text is, 0 (black) to 1 (white): the rainbow follows it
    Q_PROPERTY(int mainDim READ mainDim WRITE setMainDim NOTIFY lookChanged)                    // how much a photo is darkened, 0 to 60 percent
    Q_PROPERTY(int appsTileSize READ appsTileSize WRITE setAppsTileSize NOTIFY tileSizeChanged)    // 1, 2 or 3: how big the tiles on the apps page are (bigger = fewer per page)
    Q_PROPERTY(int gamesTileSize READ gamesTileSize WRITE setGamesTileSize NOTIFY tileSizeChanged) // the same for the games menu
    Q_PROPERTY(int appsDim READ appsDim WRITE setAppsDim NOTIFY appsBackgroundChanged)           // how much a picture is darkened, 0 to 60 percent
    Q_PROPERTY(bool appHints READ appHints WRITE setAppHints NOTIFY appHintsChanged)   // the one-line descriptions that pop up on the apps tiles (on at first, the person can hide them)
    Q_PROPERTY(QString recompsShelfMode READ recompsShelfMode WRITE setRecompsShelfMode NOTIFY recompsShelfModeChanged)   // how the person's own recomps are shown: "covers" | "bookshelf" | "menu"
    Q_PROPERTY(QString recompsBackground READ recompsBackground NOTIFY appsBackgroundChanged)   // the picture behind the recomps menu ("" = the theme's own look)
    Q_PROPERTY(int recompsDim READ recompsDim WRITE setRecompsDim NOTIFY appsBackgroundChanged)
    Q_PROPERTY(int recompsTileSize READ recompsTileSize WRITE setRecompsTileSize NOTIFY tileSizeChanged)
    Q_PROPERTY(QObject *gamesLayout READ gamesLayoutObject CONSTANT)   // where the games and game folders are on the games menu (drag and drop, remembered per profile)
    Q_PROPERTY(QObject *appsLayout READ appsLayoutObject CONSTANT)   // where the apps and app folders are on the apps page (drag and drop, remembered per profile)
    Q_PROPERTY(bool appsEnabled READ appsEnabled WRITE setAppsEnabled NOTIFY appsEnabledChanged)   // the apps tab: off until the person turns it on (settings > apps)
    // A pretend live chat beside the video: every chatter is generated, nobody is real (off by default).
    Q_PROPERTY(QString videoOrientation READ videoOrientation WRITE setVideoOrientation NOTIFY videoOrientationChanged)   // phones: how videos open, "portrait" | "auto" | "landscape"
    Q_PROPERTY(QString navStyle READ navStyle WRITE setNavStyle NOTIFY navStyleChanged)   // phones and tablets: "bar" or "drawer"
    Q_PROPERTY(QString statusNote READ statusNote WRITE setStatusNote NOTIFY statusNoteChanged)   // the profile's private status box
    Q_PROPERTY(int videoVolume READ videoVolume WRITE setVideoVolume NOTIFY videoVolumeChanged)   // the movie volume, 0-150 %, separate from the music volume
    Q_PROPERTY(bool videoChat READ videoChat WRITE setVideoChat NOTIFY videoChatChanged)
    Q_PROPERTY(QString videoComments READ videoComments WRITE setVideoComments NOTIFY videoCommentsChanged)   // "off" | "mine" | "populated"
    Q_PROPERTY(QVariantList myVideoComments READ myVideoComments NOTIFY myVideoCommentsChanged)   // this profile's own, for the playing video
    Q_PROPERTY(QString videoChatLook READ videoChatLook WRITE setVideoChatLook NOTIFY videoChatChanged)   // "clean" | "lively"
    Q_PROPERTY(QVariantMap videoPlayerInfo READ videoPlayerInfo NOTIFY videoPlayerChanged)   // the playing video's page (as videoDetail)
    Q_PROPERTY(bool videoPlayerOpen READ videoPlayerOpen NOTIFY videoPlayerChanged)
    Q_PROPERTY(QString videoPlayerPath READ videoPlayerPath NOTIFY videoPlayerChanged)
    Q_PROPERTY(QString videoPlayerTitle READ videoPlayerTitle NOTIFY videoPlayerChanged)
    Q_PROPERTY(qint64 videoPlayerResumeMs READ videoPlayerResumeMs NOTIFY videoPlayerChanged)
    // "mpv" | "gstreamer" | "none" — which engine VideoPlayerView.qml should instantiate.
    Q_PROPERTY(QString videoEngine READ videoEngine CONSTANT)
    Q_PROPERTY(hop::GstVideoPlayer *gstVideo READ gstVideo CONSTANT)

public:
    explicit App(QObject *parent = nullptr);
    ~App() override;
    bool init();   // opens the index and the profile list; opens a profile if that needs no choice

    TrackListModel *songs() { return &m_songs; }
    Player *player() { return &m_player; }
    AudioAnalyzer *audio() { return &m_audio; }
    AlbumFall *albumFall() { return &m_albumFall; }
    MusyNoteGame *musyNote() { return &m_musyNote; }
    NekoCafeGame *neko() { return &m_neko; }
    PinballGame *pinball() { return &m_pinball; }
    // A game that wants the whole screen: on Android turned sideways with the system bars hidden (restored when it ends).
    Q_INVOKABLE void setGameScreen(bool on);
    // Android: a stream's picture can pop out into a small window over the home screen (picture in picture) and fill the screen
    Q_PROPERTY(bool inPictureInPicture READ inPictureInPicture NOTIFY inPictureInPictureChanged)
    bool inPictureInPicture() const { return m_inPip; }
    Q_INVOKABLE bool pictureInPictureSupported() const;
    Q_INVOKABLE void setPictureInPictureAllowed(bool on, int w = 16, int h = 9);   // a stream is playing and may pop out (the home gesture does it)
    Q_INVOKABLE bool enterPictureInPicture();                                      // pop it out now
    Q_INVOKABLE void setImmersive(bool on);                                        // hide the phone's status and navigation bars (a full-screen picture)
    void setInPictureInPicture(bool on);
    void pipToggle();                                  // the small window's play/pause button was pressed
    void pipClosed();                                  // Android: the small window was closed with its X (only the picture goes)
    void registerPictureInPicture();                                               // Android: connects the activity's "popped out" report to this object
    Gamepad *gamepad() { return &m_gamepad; }
    PadNav *padNav() { return &m_padNav; }
    KeyboardPolicy *keyboard() { return &m_keyboard; }
    bool bigPicture() const { return m_bigPicture; }
    void setBigPicture(bool on);
    bool bigPictureStart() const { return m_bigPictureStart; }
    void setBigPictureStart(bool on);
    Q_INVOKABLE QVariantList recentGames(int count) const;     // the games started from here, latest first: same shape as the shelf's items
    QVariantMap gameSettings() const;
    bool analysisSafeMode() const { return m_analysisSafeMode; }
    Q_INVOKABLE void setGameSetting(const QString &key, const QVariant &value);   // visualizer, backdrop, chat...
    Q_INVOKABLE QVariantList gameScores(const QString &game) const;               // best first: [{score, lines, at}]
    Q_INVOKABLE int submitScore(const QString &game, int score, int lines);       // the rank it earned (1 = best), 0 = none
    QStringList folders() const { return m_folders; }
    QStringList videoFolders() const { return m_videoFoldersOwn ? m_videoFolders : m_folders; }   // the "movies" folders
    QStringList allVideoFolders() const;   // movies + every other category's folders: what gets scanned
    static QStringList videoCategories();
    QString videoCategory() const { return m_videoCategory; }
    void setVideoCategory(const QString &c);
    QVariantMap videoCategoryFolders() const;
    QString categoryOfVideo(const QString &path) const;   // the category whose folder is the closest parent
    SectionListModel *pictures() { return &m_sec[0]->model; }
    QVariantList pictureAlbums() const { return m_pictureAlbums; }
    QString pictureAlbum() const { return m_pictureAlbum; }
    SectionListModel *pictureAlbumItems() { return &m_albumItems; }
    QVariantMap sectionSlots() const { return m_sectionSlots; }
    QVariantMap sectionOpenSlot() const { return m_sectionOpenSlot; }
    QVariantList videoSlots() const { return m_videoSlots; }
    QString videoSlot() const { return m_videoSlot; }
    SectionListModel *audiobooks() { return &m_sec[1]->model; }
    SectionListModel *ebooks() { return &m_sec[2]->model; }
    SectionListModel *podcasts() { return &m_sec[3]->model; }
    QStringList sectionKinds() const { return {QStringLiteral("pictures"), QStringLiteral("audiobooks"), QStringLiteral("ebooks"), QStringLiteral("podcasts")}; }
    bool bookOpen() const { return m_book.isOpen(); }
    QString bookTitle() const { return m_book.title(); }
    QString bookAuthor() const { return m_book.author(); }
    int bookChapterIndex() const { return m_bookChapter; }
    int bookChapterCount() const { return m_book.chapterCount(); }
    QString bookChapterHtml() { return m_book.chapterHtml(m_bookChapter); }
    QStringList bookChapterTitles();
    double bookResumeFraction() const { return m_bookResumeFraction; }
    QVariantMap sectionFolders() const;
    QVariantMap sectionStatus() const;
    bool scanning() const { return m_scanner.isRunning(); }
    int scanDone() const { return m_scanDone; }
    int scanTotal() const { return m_scanTotal; }
    QString version() const;
    ArtistListModel *artists() { return &m_artists; }
    AlbumListModel *artistAlbums() { return &m_artistAlbums; }
    AlbumListModel *allAlbums() { return &m_allAlbums; }
    TrackListModel *albumSongs() { return &m_albumSongs; }
    int selectedArtist() const { return m_selArtist; }
    int selectedAlbum() const { return m_selAlbum; }
    QString selectedArtistName() const;
    QString selectedAlbumTitle() const;
    QString selectedAlbumArt() const;
    int selectedAlbumYear() const;
    QStringList mosaicArt() const { return m_mosaicArt; }

    bool profileReady() const { return m_guest || !m_profileId.isEmpty(); }
    bool guest() const { return m_guest; }
    QVariantMap profile() const;
    QVariantList profiles() const;
    QVariantList hiddenProfiles() const;
    int profileCount() const { return m_store.count(); }
    QString accent() const;
    QStringList accents() const;
    QString suggestedFolder() const;
    QUrl suggestedFolderUrl() const { const QString f = suggestedFolder(); return f.isEmpty() ? QUrl() : QUrl::fromLocalFile(f); }
    ProfileStore *profileStore() { return &m_store; }
    ProfileDb *profileDb() { return &m_db; }

    QString searchText() const { return m_search; }
    void setSearchText(const QString &text);
    int librarySize() const { return int(m_library.size()); }
    QVariantList playlists() const;
    QString selectedPlaylist() const { return m_selPlaylist; }
    QVariantMap selectedPlaylistInfo() const;
    TrackListModel *playlistSongs() { return &m_playlistSongs; }
    QVariantList quickplayPinned() const { return m_qpPinned; }
    QVariantList quickplayHistory() const { return m_qpHistory; }
    QVariantList quickplayNew() const { return m_qpNew; }
    QVariantList quickplayLast() const { return m_qpLast; }
    QVariantList quickplayMost() const { return m_qpMost; }
    QVariantMap quickplayShow() const;
    Q_INVOKABLE void setQuickplayShow(const QString &part, bool on);                         // part: pinned history new last activity (activity off also stops counting new plays)
    Q_INVOKABLE void playQuickplaySongs(const QString &which, int index);                    // which: "last" or "most"
    // quickplay's other tabs: category is videos | audiobooks | ebooks | podcasts | kick | deviantart | archive. Each has its own pinned row and its own history: {pinned: [tiles], history: [tiles]}
    // (a tile is {kind, ref, title, subtitle, art, pinned, available, progress 0..1, finished, when}; kind is video | audiobook | ebook | podcast | kick | deviantart | archive, ref the file, the channel, the artist or the item)
    Q_INVOKABLE QVariantMap quickplayContent(const QString &category) const;
    Q_INVOKABLE void playContentTile(const QString &kind, const QString &ref);                // plays, reads or opens it
    Q_INVOKABLE QString takePendingAppTarget(const QString &app);                             // what quickplay asked that app (kick, deviantart, archive) to open: a channel, an artist, an item ("" if none)
    QVariantList genres() const { return m_genreList; }
    TrackListModel *genreSongs() { return &m_genreSongs; }
    QString selectedGenre() const { return m_selGenre; }
    Q_INVOKABLE void selectGenre(const QString &name);
    Q_INVOKABLE QString songGenre(const QString &path) const { return m_mediaNotes.value(QStringLiteral("song:") + path).value(QStringLiteral("info")).toObject().value(QStringLiteral("genre")).toString(); }
    Q_INVOKABLE void playGenre(int row);
    // The boxes a person fills in for music, all typed by hand and kept in this profile (one store with the offline reviews, "<kind>:<key>"):
    // artist (by its shown name): bio year members genres. album (by its ref): release label overview genres. song (by its path): genre.
    // A song's genre is the only genre there is: the scan's own genre tag is not used (new genres appear all the time, and bands branch out).
    // Ratings (stars 1-5 and a score 1-10) for artists, albums and songs go through setMediaReview with these kinds and no text.
    Q_INVOKABLE QVariantMap musicInfo(const QString &kind, const QString &key) const;
    Q_INVOKABLE void setMusicInfo(const QString &kind, const QString &key, const QString &field, const QString &value);
    QStringList djArtists() const;
    QString djSeed() const { return m_djSeed; }
    bool currentHearted() const;
    QString theme() const { return m_theme; }
    void setTheme(const QString &theme);
    bool lightTheme() const;
    bool reduceMotion() const { return m_reduceMotion; }
    bool gamesPauseMusic() const { return m_gamesPauseMusic; }
    void setGamesPauseMusic(bool on);
    void setReduceMotion(bool on);
    bool systemThemeAvailable() const;

    VideoListModel *videos() { return &m_videos; }
    bool videoScanning() const { return m_videoScanner.isRunning(); }
    GameListModel *games() { return &m_games; }
    QStringList gamesFolders() const { return m_gameFolders; }
    QString gamesShelfMode() const { return m_gamesShelfMode; }
    bool androidGamesAvailable() const {
#ifdef Q_OS_ANDROID
        return true;
#else
        return false;
#endif
    }
    bool androidGames() const { return m_androidGamesOn; }
    bool blurHiddenProfiles() const { return m_blurHidden; }
    void setBlurHiddenProfiles(bool on);
    void setAndroidGames(bool on);
    void applyAndroidGames(const QByteArray &json);   // the phone's list of installed games (HopActivity.installedGames); public so tests can hand one in
    void setGamesShelfMode(const QString &mode);
    QString recompsShelfMode() const { return m_recompsShelfMode; }
    void setRecompsShelfMode(const QString &mode);
    QString recompsBackground() const { return m_recompsBg; }
    int recompsDim() const { return m_recompsDim; }
    void setRecompsDim(int percent);
    int recompsTileSize() const { return m_recompsTileSize; }
    void setRecompsTileSize(int size);
    Q_INVOKABLE QObject *recompLayout(const QString &section);   // where the recomps and their folders are on the menu ("library" | "installed")
    Q_INVOKABLE void setRecompsBackground(const QString &id);
    Q_INVOKABLE QString addRecompsBackground(const QUrl &image);
    QVariantMap gamesStatus() const;
    // Everyday programs on the apps page. The tile's name and picture are Hop-tunes' own (the program and its files are never touched); where the
    // program is lives only on this computer (programs.json in the profile's folder), never in an exported profile.
    QVariantList programs() const;
    bool programsAvailable() const { return programsProblem().isEmpty(); }
    QString programsProblem() const;
    Q_INVOKABLE QString addPrograms(const QVariantList &urls);                 // "" when all were added, else what was left out and why
    Q_INVOKABLE QString renameProgram(const QString &id, const QString &name);
    Q_INVOKABLE QString setProgramIcon(const QString &id, const QUrl &image);  // "" on success, else why not
    Q_INVOKABLE void clearProgramIcon(const QString &id);
    Q_INVOKABLE void removeProgram(const QString &id);                         // off the page; the program itself stays where it is
    Q_INVOKABLE QString launchProgram(const QString &id);                      // "" on success, else why not

    // ---- playing games ----
    // Steam games start through Steam (steam://rungameid/<id>); a game the person attached a program to starts that program (the same rules as the apps
    // page: no shell, an existing runnable file, nothing made executable for them). Which program a game starts lives only on this computer (gamelaunch.json
    // in the profile's folder), never in an exported profile.
    // {how: "steam"|"program"|"", canPlay, problem (a plain sentence when it cannot), command (what would be started, shown to the person), ask}
    Q_INVOKABLE QVariantMap gameLaunch(const QString &path) const;
    // What Hop-tunes saw of a game being started from here: {launches, lastPlayed (ms since 1970, 0 = never), lastPlayedText, seconds}. Kept on this computer
    // only (never in a settings export or an ejected profile); a guest keeps nothing. Play time is only known for games Hop-tunes itself runs and watches.
    Q_INVOKABLE QVariantMap gameActivity(const QString &path) const;
    Q_INVOKABLE void clearGameActivity(const QString &path);
    Q_INVOKABLE bool setGameBeaten(const QString &path, bool beaten);   // the crown: marked by the person (nothing can tell a game was finished); this computer only
    Q_INVOKABLE bool gameBeaten(const QString &path) const { return m_gameActivity.value(path).beaten > 0; }
    void addGamePlaytime(const QString &path, qint64 seconds);
    void recordGameStart(const QString &path) { noteGameStarted(path); }   // a game was started some other way (tests)          // for games Hop-tunes runs itself
    Q_INVOKABLE QString openRecompFolder(const QString &id, const QString &which);   // "saves" | "data" | "install": "" when it opened
    Q_INVOKABLE QString launchRecomp(const QString &id);                      // starts an installed recomp: "" on success, else why not
    // "add to Steam" for ONE installed recomp: its own non-Steam game named after the recomp, which starts it directly (no Hop-tunes window), not the
    // "Hop-tunes" entry that settings > games > steam adds. recompSteamInfo: {available, why, name, program, options (what Steam starts it with), accounts,
    // steamRunning, inSteam}. addRecompToSteam: a sentence for the person, success or not.
    Q_INVOKABLE QVariantMap recompSteamInfo(const QString &id) const;
    Q_INVOKABLE QString addRecompToSteam(const QString &id);
    Q_INVOKABLE QString launchGame(const QString &path);                       // "" on success, else why not
    Q_INVOKABLE QString addGamesByUrls(const QVariantList &urls);              // programs dragged onto the shelf (or picked): "" when all were added, else what was left out and why
    // A program the person picked that is only missing the "run" mark (a browser download has none): the screen shows a button, and only that button calls this.
    QString notRunnableName() const { return QFileInfo(m_notRunnable).fileName(); }
    Q_INVOKABLE QString makeRunnable();                                         // marks the file just refused as runnable by its owner. "done: ..." or why not
    Q_INVOKABLE void dismissRunnable();
    // "add to Steam": Hop-tunes as a non-Steam game, by adding one entry to Steam's own shortcuts file for each Steam account on this computer.
    // steamAddInfo: {available (false in a sandbox or on a phone), why, program (what Steam will start), accounts (how many), steamRunning}.
    Q_INVOKABLE QVariantMap steamAddInfo() const;
    Q_INVOKABLE QString addToSteam();                                          // "" is never returned: the answer is a sentence for the person, success or not
    void setSteamRootsForTest(const QStringList &roots) { m_steamRoots = roots; m_steamRunningOverride = 0; }
    void setSteamRunningForTest(bool running) { m_steamRunningOverride = running ? 1 : -1; }
    Q_INVOKABLE QString setGameProgram(const QString &path, const QUrl &file); // "" on success: this game now starts that program
    Q_INVOKABLE void clearGameProgram(const QString &path);
    Q_INVOKABLE void setGameLaunchAsk(const QString &path, bool ask);          // ask before starting a program (on until the person says otherwise)
    // Roms start in the emulator the person chose for their system: the emulator's program and an argument template with {rom} (see Launcher::splitTemplate).
    // They live only on this computer (emulators.json in the profile's folder), never in an exported profile. A game can also have its own emulator.
    // {set, program, template, problem}
    Q_INVOKABLE QVariantMap emulatorFor(const QString &system) const;
    Q_INVOKABLE QVariantList emulatorPresets(const QString &system) const;     // [{name, template, note, program}] starting points: check them against your emulator
    // An emulator is {program: a file the person picked (an AppImage, a program, a .exe on Windows) or an absolute path, args: what goes before the game's
    // arguments (a Flatpak emulator is `flatpak run <id>`), label}. installedEmulators finds the ones already on this computer.
    Q_INVOKABLE QVariantList installedEmulators(const QString &system) const;
    Q_INVOKABLE QString setEmulator(const QString &system, const QVariantMap &emulator, const QString &argumentTemplate);   // "" on success, else why not
    Q_INVOKABLE void clearEmulator(const QString &system);
    // Built-in emulators: libretro cores (the emulators RetroArch uses) that Hop-tunes runs itself, in a helper process. Cores are downloaded
    // only when asked for, from libretro's build server (settings > games); an emulator program the person chose always comes first.
    Q_INVOKABLE QVariantList builtinSystems() const;                           // [{key, name, cores: [{id, name, licence, free, needsGpu, bios, note, installed, chosen}]}]
    Q_INVOKABLE QString installCore(const QString &id);                        // "" when started, else why not
    Q_INVOKABLE void cancelCoreInstall();
    Q_INVOKABLE QString removeCore(const QString &id);
    Q_INVOKABLE QString chooseBuiltinCore(const QString &system, const QString &id);   // the core this system uses (it must be installed)
    Q_INVOKABLE QString biosFolder() const;
    Q_INVOKABLE void emuClosed();                                              // the person closed the game (or the page saying why it ended)
    Q_INVOKABLE bool builtinAvailable() const;                                 // libretro has cores for this computer at all
    Q_INVOKABLE QString testEmulator(const QString &system);                   // starts the emulator on its own (no game): "" or why not
    Q_INVOKABLE QString setGameEmulator(const QString &path, const QVariantMap &emulator, const QString &argumentTemplate);   // this game only
    void setUrlOpener(std::function<bool(const QUrl &)> opener) { m_urlOpener = std::move(opener); }   // tests: no real Steam
    void setLauncherBackend(Launcher::Backend backend) { m_launchBackend = std::move(backend); }   // tests: nothing is really started
    Q_INVOKABLE void addGamesFolder(const QUrl &folder);                       // "auto": finds everything it knows
    // What the person says the folder is: "auto", "steam" (Steam and GOG games only) or "roms" (ROMs and disc images only). Remembered with the folder.
    Q_INVOKABLE void addGamesFolderAs(const QUrl &folder, const QString &kind);
    Q_INVOKABLE QString gamesFolderKind(const QString &path) const { return m_gameFolderKinds.value(path, QStringLiteral("auto")); }
    // A look before adding: {ok, path, kind, steam, gog, roms, systems:[{name, count}], sentence}. Reads file names only.
    Q_INVOKABLE QVariantMap previewGamesFolder(const QUrl &folder, const QString &kind);
    Q_INVOKABLE void removeGamesFolder(const QString &path);
    Q_INVOKABLE QVariantMap gameDetail(const QString &path) const;                       // what the detail page shows ({} when unknown)
    Q_INVOKABLE void setGameField(const QString &path, const QString &key, const QString &value);   // key: title | notes | system ("" = as scanned) | the info box: year developer publisher genre tagline overview
    Q_INVOKABLE void addGameTag(const QString &path, const QString &tag);        // the person's own tags: the shelf filters and searches by them
    Q_INVOKABLE void removeGameTag(const QString &path, const QString &tag);
    // The person's own offline review of a game: it is theirs alone and never leaves this profile (nothing is posted anywhere).
    // Everything is optional: score 0 = none (1-10), stars 0 = none (1-5), recommend "" = no answer | "yes" | "no", any length of text.
    // Offline replies under a game: short notes to yourself and the household, stored in this profile only (nothing is sent anywhere).
    Q_INVOKABLE void addGameReply(const QString &path, const QString &text);
    Q_INVOKABLE void removeGameReply(const QString &path, const QString &id);
    bool appendGameReply(const QString &path, const QString &body, const QString &by, bool ai);
    // Offline reviews and replies for the other media: yours alone, in this profile, never sent anywhere. kind: "video" | "ebook" | "audiobook" | "picture" | "podcast";
    // key: the item's file path (a podcast: its feed or show id). Reviews exist for video, ebook and audiobook; replies for ebook, audiobook, picture and podcast
    // (videos keep their own comments).
    Q_INVOKABLE QVariantMap mediaNote(const QString &kind, const QString &key) const;   // {reviewScore, reviewStars, reviewRecommend, reviewText, replies:[{id,text,at,by}]}
    Q_INVOKABLE void setMediaReview(const QString &kind, const QString &key, int score, int stars, const QString &recommend, const QString &text);
    Q_INVOKABLE void addMediaReply(const QString &kind, const QString &key, const QString &text);
    Q_INVOKABLE void removeMediaReply(const QString &kind, const QString &key, const QString &id);
    static bool mediaKindHasReview(const QString &kind) { return kind == QLatin1String("video") || kind == QLatin1String("ebook") || kind == QLatin1String("audiobook") || kind == QLatin1String("recomp")
                                                                  || kind == QLatin1String("artist") || kind == QLatin1String("album") || kind == QLatin1String("song"); }
    static bool mediaKindHasReplies(const QString &kind) { return kind == QLatin1String("ebook") || kind == QLatin1String("audiobook") || kind == QLatin1String("picture") || kind == QLatin1String("podcast") || kind == QLatin1String("recomp"); }
    Q_INVOKABLE void setGameReview(const QString &path, int score, int stars, const QString &recommend, const QString &text);
    Q_INVOKABLE QVariantList gameSystemChoices() const;                                  // every system the person can move a game to: [{key, name}]
    Q_INVOKABLE QString addManualGame(const QString &title, const QString &system);        // a game the folders cannot show (Fortnite, a launcher's game ...): "" on success, else why not
    Q_INVOKABLE void removeManualGame(const QString &path);
    Q_INVOKABLE void removeGameFromShelf(const QString &path);   // off the shelf for good (never shown again, even after a rescan); the files are untouched
    Q_INVOKABLE void putGameBack(const QString &path);
    // Hand a game to another profile on this device: only one without a PIN (hidden ones too). It leaves this shelf and appears on theirs, with its title, system, notes and cover.
    Q_INVOKABLE QVariantList gameMoveTargets() const;                       // [{id, name, hidden}] the profiles a game can be moved to
    // Copy: the same game on another profile's shelf too (it stays on this one). Nothing of the game itself is copied: both profiles point at the same
    // file or Steam install (no second copy of an executable or a rom), only the shelf entry, its details and its cover pictures are. "" on success.
    Q_INVOKABLE QString copyGameToProfile(const QString &path, const QString &profileId);
    QString transferGame(const QString &path, const QString &profileId, bool copy);
    // Songs, albums, artists, videos, pictures, ebooks, audiobooks and podcasts can be handed to another profile (one without a PIN) too. The files are not duplicated:
    // a copy is a hard link and a move is a rename, both into the other profile's own "received" folder, which is added to its library folders (see core/MediaShare.h).
    // Different drives need a real copy and ask first. Offline reviews and replies of the items travel with them. Nothing is sent anywhere.
    // what: "song" (key = file) | "album" (key = artist, key2 = album) | "artist" (key = name) | "video" (key = file) | "file" (key = file) | "slot" (key = kind, key2 = folder: a picture album, a book, a show).
    Q_INVOKABLE void requestShare(const QString &kind, const QStringList &paths, const QString &label) { if (!m_guest && !paths.isEmpty()) emit shareRequested(kind, paths, label); }
    Q_INVOKABLE QStringList mediaPaths(const QString &what, const QString &key, const QString &key2 = QString()) const;
    // kind: music | video | pictures | ebooks | audiobooks | podcasts. Returns {ok, done, already, failed, needsConfirm, pending, message}.
    Q_INVOKABLE QVariantMap shareMedia(const QString &kind, const QStringList &paths, const QString &profileId, bool copy, bool allowRealCopy = false);
    Q_INVOKABLE QString moveGameToProfile(const QString &path, const QString &profileId);   // "" on success, else why not           // the one way back: the person puts it back by hand
    QVariantList removedGames() const;
    Q_INVOKABLE QString setGameCover(const QString &path, const QUrl &image);             // "" on success, else why not
    Q_INVOKABLE void clearGameCover(const QString &path);
    // The menu view's tile for a game: the picture it shows is the game's cover (or the person's own tile picture), framed by a zoom (1 to 4) and a pan
    // (-1 to 1 each way). Only the menu view uses these; the covers and bookshelf views keep the cover as it is.
    Q_INVOKABLE void setGameTileFrame(const QString &path, double zoom, double panX, double panY);
    Q_INVOKABLE QString setGameTilePicture(const QString &path, const QUrl &image);       // "" on success, else why not
    Q_INVOKABLE void clearGameTile(const QString &path);                                  // back to the cover, centred, no zoom
    int videoScanDone() const { return m_videoScanDone; }
    int videoScanTotal() const { return m_videoScanTotal; }
    bool videoPlayerOpen() const { return m_videoPlayerOpen; }
    int videoDetailRow() const;
    QVariantMap videoDetail() const { return buildVideoDetail(m_detailPath); }
    QVariantMap videoPlayerInfo() const { return buildVideoDetail(m_videoPlayerPath); }
    QString videoViewStyle() const { return m_videoViewStyle; }
    void setVideoViewStyle(const QString &style);
    QObject *downloadsObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_downloads;
#else
        return nullptr;
#endif
    }
#ifdef HOPTUNES_NET_APPS
    OfflineDownloads *downloads() { return &m_downloads; }   // for tests
#endif
    QObject *offlineObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_offline;
#else
        return nullptr;
#endif
    }
#ifdef HOPTUNES_NET_APPS
    OfflineStore *offlineStore() { return &m_offline; }   // for tests
#endif
    QObject *dockObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_dock;
#else
        return nullptr;
#endif
    }
    QObject *emuObject() { return &m_emu; }
    QVariantMap coreStatus() const {
#ifdef HOPTUNES_NET_APPS
        return m_cores.status();
#else
        return {};
#endif
    }
    QObject *updatesObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_updates;
#else
        return nullptr;
#endif
    }
    UpdateClient *updateClient() { return &m_updates; }       // for tests
    QObject *notesyObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_notesy;
#else
        return nullptr;
#endif
    }
    bool notesyEnabled() const { return m_notesyOn; }
    void setNotesyEnabled(bool on);
    bool notesyInChat() const { return m_notesyOn && m_notesyChat; }
    void setNotesyInChat(bool on);
    int notesyChatRate() const { return m_notesyRate; }
    bool voiceEnabled() const { return m_voiceOn; }
    void setVoiceEnabled(bool on);
    QString voiceWake() const { return m_voiceWake; }
    void setVoiceWake(const QString &w);
    QString voiceCaption() const { return m_voiceCaption; }
    QString voiceStatus() const { return m_voiceStatus; }
    bool voiceListening() const { return m_mic.running(); }
    bool voiceMuted() const { return m_voiceMuted; }
    bool voiceAvailable() const { return MicCapture::available(); }
    bool voiceDictating() const { return m_dictating; }
    QString voiceDictationProblem() const { return m_dictateWhy; }
    void setVoiceDictation(bool on);
    QString voiceHeard() const { return m_voiceHeard; }
    bool voiceNoSound() const { return m_voiceNoSound; }
    QString voiceDevice() const { return m_voiceDevice; }
    void setVoiceDevice(const QString &id);
    QVariantList voiceDevices() const { return m_voiceDevices; }
    Q_INVOKABLE void refreshVoiceDevices();                // looks for microphones again (they can be plugged in later)
    void setVoiceMuted(bool on);
    double voiceLevel() const { return m_mic.level(); }
    bool voiceWakeKnown() const;
    // tests: a fake speech engine (it is listened to even when there is no microphone)
    void setSpeechEngine(SpeechEngine *e);
    QVariantList voiceAliases() const;
    QVariantList voiceCatalog() const { return VoiceCommands::catalog(m_voiceWake); }
    QStringList voiceExamples() const { return VoiceCommands::examples(m_voiceWake); }
    // The words a speech engine hears (or a person types in settings > voice commands) arrive here: nothing is recorded or kept, the words are looked at and forgotten.
    // Playback commands are done here; the rest go to the screen as voiceCommand. Returns {ok, reply, said, action}.
    Q_INVOKABLE QString addVoiceAlias(const QString &from, const QString &to, const QString &group = {});   // "" on success, else why not
    Q_INVOKABLE void removeVoiceAlias(int index);
    Q_INVOKABLE QString voiceWakeProblem(const QString &word) const { return VoiceCommands::checkWake(word); }   // "" when the word can be the wake word
    Q_INVOKABLE QStringList voiceExamplesFor(const QString &tab) const;   // "what can I say" on this screen
    Q_INVOKABLE void voiceNote(const QString &text) { if (!m_voiceOn) return; m_voiceCaption = text; emit voiceCaptionChanged(); }   // the screen says what it could not do
    Q_INVOKABLE QVariantMap voiceSay(const QString &heard, bool needWake = true);
    QVariantMap voiceItem(const QString &spoken, const QStringList &kinds = {}, bool dryRun = false);   // "open dune", "listen to <show>", "open the holiday album": a podcast, audiobook, book, picture album or game of their own, found by name ({ok, reply, kind, name, path}); a game is only opened, never started
    QVariantMap voiceResume(const QString &kind, bool dryRun = false);   // "continue listening" / "continue reading": the audiobook, episode or book left unfinished most recently
    QVariantMap voiceStep(const QString &unit, const QString &dir);      // next / previous chapter, episode or track
    QVariantMap voiceSkip(int seconds);                                  // skip forward or back in what is playing
    QVariantMap voicePlayMedia(const QString &spoken, bool dryRun = false);   // "play star wars episode 1", "play linkin park": finds it in the person's own files and starts it ({ok, reply, kind, name, path}; a dry run only says what it would start)
    void setNotesyChatRate(int r);
#ifdef HOPTUNES_NET_APPS
    Notesy *notesyClient() { return &m_notesy; }       // for tests
    EmuSession *emuSession() { return &m_emu; }        // for tests
#endif
    QObject *appHealthObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_appHealth;
#else
        return nullptr;
#endif
    }
    QObject *kickObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_kick;
#else
        return nullptr;
#endif
    }
    QObject *gridDbObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_gridDb;
#else
        return nullptr;
#endif
    }
    bool gridDbHasKey() const { return m_gridDbHasKey; }
    // the key is the person's own: kept in its own file in the profile (never in settings.json, never in an export), 0600; a guest's lasts the session
    Q_INVOKABLE QString setGridDbKey(const QString &key);     // "" on success, else why not
    Q_INVOKABLE void clearGridDbKey();
    // use one of the covers SteamGridDB showed for a game: downloaded once and kept as the game's cover (a copy in the profile); gridDbPicked says how it went
    Q_INVOKABLE void gridDbPick(const QString &gamePath, const QString &url);
    QObject *recompsObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_recomps;
#else
        return nullptr;
#endif
    }
    QObject *archiveObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_archive;
#else
        return nullptr;
#endif
    }
    QObject *lundukeObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_lunduke;
#else
        return nullptr;
#endif
    }
    QObject *readerObject() { return &m_reader; }
    QObject *deviantartObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_da;
#else
        return nullptr;
#endif
    }
    static constexpr bool netAppsBuilt() {
#ifdef HOPTUNES_NET_APPS
        return true;
#else
        return false;
#endif
    }
    QStringList netAllowedApps() const { return QStringList(m_netAllowed.begin(), m_netAllowed.end()); }
#ifdef HOPTUNES_NET_APPS
    KickClient *kickClient() { return &m_kick; }      // for tests
    DeviantArtClient *deviantArtClient() { return &m_da; }   // for tests
    ArchiveClient *archiveClient() { return &m_archive; }    // for tests
    LundukeClient *lundukeClient() { return &m_lunduke; }    // for tests
    RecompClient *recompClient() { return &m_recomps; }      // for tests
    GridDbClient *gridDbClient() { return &m_gridDb; }       // for tests
    StreamDock *streamDock() { return &m_dock; }      // for tests
    AppNet *gateway() { return &m_appNet; }
#endif
    QObject *gatewayObject() {
#ifdef HOPTUNES_NET_APPS
        return &m_appNet;
#else
        return nullptr;
#endif
    }
    // the person's permission for an app that uses the internet (settings > apps, or the first-open card); kept per profile
    // QML's pictures of the Kick app come through the gateway: called once for each engine, before the QML is loaded
    void installImageProviders(QQmlEngine *engine);
    Q_INVOKABLE bool appNetAllowed(const QString &app) const { return m_netAllowed.contains(app); }
    Q_INVOKABLE bool streamAllowed(const QString &app, const QString &url) const;   // may this app's video engine be given this address?
    Q_INVOKABLE void setAppNetAllowed(const QString &app, bool on);
    bool appsEnabled() const { return m_appsEnabled; }
    QString appsBackground() const { return m_appsBg; }
    QVariantList appsBackgrounds() const;
    int appsDim() const { return m_appsDim; }
    QString gamesBackground() const { return m_gamesBg; }
    int gamesDim() const { return m_gamesDim; }
    void setGamesDim(int percent);
    QVariantMap textColors() const { return m_textColors; }
    QString mainBackground() const { return m_mainBg; }
    int mainDim() const { return m_mainDim; }
    QString lookProblem() const { return m_lookProblem; }
    double backdropLuma() const;
    Q_INVOKABLE bool textColorAllowed(const QString &area, const QString &value) const;    // would this colour still show against what is behind it?
    Q_INVOKABLE bool backgroundAllowed(const QString &value) const;                       // would this background leave every text readable?
    static const QStringList &textColorAreas();
    Q_INVOKABLE bool setTextColor(const QString &area, const QString &value);    // value "" = the theme's own, "rainbow", or "#rrggbb"
    Q_INVOKABLE void resetTextColors();
    Q_INVOKABLE bool setMainBackground(const QString &value);                    // "", "#rrggbb", "grad:#a,#b" or "photo:<id>" (one of the shared pictures)
    Q_INVOKABLE QString addMainBackground(const QUrl &image);                    // adds a picture and uses it behind the whole window
    void setMainDim(int percent);
    int appsTileSize() const { return m_appsTileSize; }
    int gamesTileSize() const { return m_gamesTileSize; }
    void setAppsTileSize(int size);
    void setGamesTileSize(int size);
    void setAppsDim(int percent);
    QObject *appsLayoutObject() { return &m_appsLayout; }
    // "scheme save": the person's arrangement of the apps ("apps") or the games ("games"), folders and places, kept in their profile and used when it opens. "" on success, else why not.
    Q_INVOKABLE QString saveScheme(const QString &which);
    Q_INVOKABLE bool hasScheme(const QString &which) const { return !(which == QLatin1String("apps") ? m_appsScheme : m_gamesScheme).isEmpty(); }
    QObject *gamesLayoutObject() { return &m_gamesLayout; }
    AppsLayout *gamesLayout() { return &m_gamesLayout; }        // for tests
    AppsLayout *appsLayout() { return &m_appsLayout; }          // for tests
    // A folder's own picture: a square, resized copy kept in the profile (the original photo is never kept). "" or a plain sentence about what went wrong.
    Q_INVOKABLE QString setAppsFolderPicture(const QString &folderId, const QUrl &image);
    Q_INVOKABLE void removeAppsFolderPicture(const QString &folderId);
    Q_INVOKABLE QString appsFolderPictureUrl(const QString &file) const;   // the file:// address of a folder picture ("" when there is none)
    static constexpr int kMaxAppsBackgrounds = 12;
    Q_INVOKABLE QString addAppsBackground(const QUrl &image);   // a resized copy goes in the profile; returns "" or a plain sentence about what went wrong
    Q_INVOKABLE void removeAppsBackground(const QString &id);
    Q_INVOKABLE void setAppsBackground(const QString &id);
    Q_INVOKABLE void setGamesBackground(const QString &id);     // the games menu picks from the same pictures; "" = the theme's own look
    Q_INVOKABLE QString addGamesBackground(const QUrl &image);  // adds a picture to the shared set and shows it behind the games menu (the apps page keeps its own)      // "" = back to the theme's own look
    bool appHints() const { return m_appHints; }
    void setAppHints(bool on);
    void setAppsEnabled(bool on);
    QString videoOrientation() const { return m_videoOrientation; }
    void setVideoOrientation(const QString &mode);
    Q_INVOKABLE void requestOrientation(const QString &mode);
    // Android: the system folder chooser (the Qt dialog has no usable Android version). The answer comes back
    // as androidFolderPicked(token, folder); a cancelled choice answers with an empty address.
    Q_INVOKABLE bool pickAndroidFolder(const QString &token);
    Q_INVOKABLE QString offlineMoveTo(const QUrl &folder);   // settings > apps: keep offline kick on this drive or folder ("" = fine, else why not)
    // The diagnostic log (phones: settings > diagnostics), and copying text to the clipboard.
    Q_INVOKABLE void diagNote(const QString &text) const;           // a line for the diagnostics log (what the screens are doing)
    Q_INVOKABLE void setPictureInPicturePlaying(bool playing);      // the stream's picture plays / is paused: the small window's button follows
    Q_INVOKABLE void setStreamPlaying(bool playing);                // a stream makes sound: with a song, keeps the app alive in the background (Android)
    Q_INVOKABLE QString diagLog() const;
    Q_INVOKABLE QString diagPreviousLog() const;
    Q_INVOKABLE void copyText(const QString &text);   // Android: turns the screen; elsewhere nothing
    QString navStyle() const { return m_navStyle; }
    void setNavStyle(const QString &style);
    QString statusNote() const { return m_statusNote; }
    void setStatusNote(const QString &text);
    int videoVolume() const { return m_videoVolume; }
    void setVideoVolume(int percent);
    bool videoChat() const { return m_videoChat; }
    void setVideoChat(bool on);
    QString videoChatLook() const { return m_videoChatLook; }
    QString videoComments() const { return m_videoComments; }
    void setVideoComments(const QString &mode);
    QVariantList myVideoComments() const;
    void setVideoChatLook(const QString &look);
    QString videoPlayerPath() const { return m_videoPlayerPath; }
    QString videoPlayerTitle() const;
    qint64 videoPlayerResumeMs() const { return m_videoPlayerResumeMs; }
    QString videoEngine() const;
    GstVideoPlayer *gstVideo() { return &m_gstVideo; }

    // playlists: keys are "pl:<id>" for the profile's own and "auto:<name>" for built-ins.
    Q_INVOKABLE void selectPlaylist(const QString &key);
    Q_INVOKABLE void playPlaylist(int startRow = 0);
    Q_INVOKABLE QString createPlaylist(const QString &name, const QStringList &paths = {});   // returns key
    Q_INVOKABLE QString createSmartPlaylist(const QString &name, const QString &rulesJson);
    Q_INVOKABLE bool renamePlaylist(const QString &key, const QString &name);
    Q_INVOKABLE bool setSmartRules(const QString &key, const QString &rulesJson);
    Q_INVOKABLE bool deletePlaylist(const QString &key);
    Q_INVOKABLE bool addToPlaylist(const QString &key, const QStringList &paths);
    Q_INVOKABLE bool removeFromPlaylist(int row);                     // in the selected playlist
    Q_INVOKABLE bool movePlaylistItem(int from, int to);
    Q_INVOKABLE QString importPlaylist(const QUrl &file);             // "" or a message
    Q_INVOKABLE QString exportPlaylist(const QString &key, const QUrl &file);
    Q_INVOKABLE int smartPreviewCount(const QString &rulesJson) const;
    Q_INVOKABLE QStringList albumPaths(int allAlbumsRow) const;       // for "add album to playlist"
    Q_INVOKABLE QStringList selectedAlbumPaths() const;

    // Per-profile manual edits to an album's shown title/cover (never seen by another
    // profile) and a manual track order for the currently displayed album song list.
    Q_INVOKABLE QString setAlbumArt(const QString &ref, const QUrl &image);     // "" ok, else a message
    Q_INVOKABLE QString setAlbumTitle(const QString &ref, const QString &title); // "" ok, else a message
    Q_INVOKABLE bool moveAlbumSong(int from, int to);   // reorders the visible albumSongs list

    // A manual order for the whole-library "songs" tab, same per-profile privacy as above.
    Q_INVOKABLE bool moveSong(int from, int to);        // reorders the visible songs list

    // queue + hearts
    Q_INVOKABLE void playNextPaths(const QStringList &paths);
    Q_INVOKABLE void enqueuePaths(const QStringList &paths);
    Q_INVOKABLE void toggleHeart(const QString &path);
    Q_INVOKABLE void toggleHeartCurrent();

    // quickplay
    Q_INVOKABLE void pinTile(const QString &kind, const QString &ref, const QString &label);
    Q_INVOKABLE void unpinTile(const QString &kind, const QString &ref);
    Q_INVOKABLE bool isPinned(const QString &kind, const QString &ref) const;
    Q_INVOKABLE QString albumRef(int allAlbumsRow) const;

    // Fixing artist names the scan got wrong (this profile only; no file is ever changed). The artist
    // you merge INTO takes over: its name and cover are shown and matching albums combine. "" = ok.
    Q_INVOKABLE QString mergeArtist(const QString &from, const QString &into);
    Q_INVOKABLE QString renameArtist(const QString &from, const QString &name);   // an existing name is a merge
    Q_INVOKABLE QString moveAlbumToArtist(const QString &albumRef, const QString &artist);   // one album, by its ref
    Q_INVOKABLE QString moveSongToArtist(const QString &path, const QString &artist);   // one song (dragged from an album onto an artist): it keeps its album title under that artist
    Q_INVOKABLE QString undoSongMove(const QString &path);                               // puts it back where the scan had it
    Q_INVOKABLE QString songMovedTo(const QString &path) const { return m_songMoves.value(path); }
    Q_INVOKABLE QVariantList mergedInto(const QString &artist) const;   // [{from, album, ref}] for "split back"
    Q_INVOKABLE QString unmerge(const QString &from, const QString &albumRef = {});   // undo one of the above
    Q_INVOKABLE bool artistExists(const QString &name) const;
    Q_INVOKABLE QStringList artistNames() const;   // every artist in the collection, in list order
    Q_INVOKABLE QString selectedAlbumRef() const;
    Q_INVOKABLE void playTile(const QString &kind, const QString &ref);
    Q_INVOKABLE bool showAlbum(const QString &ref);                   // select it in collection › artists
    Q_INVOKABLE void startDj(const QString &artist);

    // Files or folders from the command line, a file manager or MPRIS OpenUri: they play
    // right away (they need not be in the library). Held until a profile is open.
    Q_INVOKABLE void openFiles(const QStringList &pathsOrUris);
    void openUri(const QString &uri);   // batches several OpenUri calls into one queue

    // Each returns "" on success or a short message for the UI.
    Q_INVOKABLE QString createProfile(const QString &name, const QString &accent, const QString &pin, const QUrl &folder);
    Q_INVOKABLE QString openProfile(const QString &id, const QString &pin = {});
    Q_INVOKABLE bool profileNeedsPin(const QString &id) const;
    Q_INVOKABLE void openGuest();
    Q_INVOKABLE void leaveProfile();                        // stop playback, back to the picker
    // the profile icon's menu: "eject" goes back to the picker and starts the eject flow for the profile that was open (the picker takes the request)
    Q_PROPERTY(QVariantMap pendingEject READ pendingEject NOTIFY pendingEjectChanged)
    QVariantMap pendingEject() const { return m_pendingEject; }
    Q_INVOKABLE void ejectCurrentProfile();
    Q_INVOKABLE void clearPendingEject();
    Q_INVOKABLE QString renameProfile(const QString &name);
    Q_INVOKABLE QString setProfileAccent(const QString &accent);
    Q_INVOKABLE QString setProfilePin(const QString &currentPin, const QString &newPin);   // newPin "" removes
    Q_INVOKABLE QString setProfileAvatar(const QUrl &image);    // empty url removes
    Q_INVOKABLE QString removeProfile();                    // the open profile; never touches music

    // Eject / export / import. The file holds the profile's name, colour, picture, settings and
    // everything it remembers (stats, history, playlists, pins, resume points, edits, comments),
    // never the PIN, music, videos or pictures. exportProfileTo() saves, reads the file back and
    // checks it; only after that does ejectProfile(true) remove the profile from this device.
    Q_INVOKABLE QVariantMap exportProfileTo(const QUrl &file);        // ok, error, name, bytes, where
    Q_INVOKABLE QString ejectProfile(bool haveTheFile);               // "" on success
    // From the picker (nothing is open): the same save-then-remove, for any profile. A secured profile needs its PIN (with the same lock-out as opening it).
    Q_INVOKABLE QVariantMap exportProfileById(const QString &id, const QString &pin, const QUrl &file);   // ok, error, name, bytes, where
    Q_INVOKABLE QString ejectProfileById(const QString &id, const QString &pin, bool haveTheFile);        // "" on success
    Q_INVOKABLE QString hideProfile(const QString &id);               // "" or a plain sentence (a profile with a PIN cannot be hidden)
    Q_INVOKABLE QString unhideProfile(const QString &id);
    Q_INVOKABLE QVariantMap inspectProfileFile(const QUrl &file);     // ok, error, name, accent, counts, folders, missing
    Q_INVOKABLE QString importProfile(const QUrl &file, const QString &name, const QString &pin);   // never overwrites
    Q_INVOKABLE QString suggestedExportName() const;                  // "hop-tunes-<name>-<date>.hoptunes.json"

    Q_INVOKABLE void selectArtist(int row);
    Q_INVOKABLE void selectAlbum(int row);          // row in artistAlbums
    Q_INVOKABLE void openAlbum(int allAlbumsRow);   // from the albums grid: select its artist + album
    Q_INVOKABLE void playAlbum(int startRow = 0);   // play the selected album

    Q_INVOKABLE void addFolder(const QUrl &folder);
    Q_INVOKABLE void removeFolder(const QString &path);
    Q_INVOKABLE void addVideoFolder(const QUrl &folder);
    Q_INVOKABLE void removeVideoFolder(const QString &path);
    Q_INVOKABLE void openPictureAlbum(const QString &dir);
    Q_INVOKABLE void closePictureAlbum();
    Q_INVOKABLE void openSlot(const QString &kind, const QString &dir);      // audiobooks, podcasts
    Q_INVOKABLE void closeSlot(const QString &kind);
    Q_INVOKABLE hop::SectionListModel *sectionSlotItems(const QString &kind);   // the open slot's items
    Q_INVOKABLE int sectionRow(const QString &kind, const QString &path) const;  // row in the whole section
    Q_INVOKABLE void renameSlot(const QString &dir, const QString &name);       // any folder slot; "" = the folder's name
    Q_INVOKABLE void openVideoSlot(const QString &dir);
    Q_INVOKABLE void closeVideoSlot();
    Q_INVOKABLE void renamePictureAlbum(const QString &dir, const QString &name);   // "" goes back to the folder's name
    Q_INVOKABLE void addSectionFolder(const QString &kind, const QUrl &folder);   // kind: pictures | audiobooks | ebooks | podcasts
    Q_INVOKABLE void removeSectionFolder(const QString &kind, const QString &path);
    // Audiobooks and podcasts: plays the item, resuming where this profile left off.
    Q_INVOKABLE void playSectionItem(const QString &kind, int row);
    Q_INVOKABLE void toggleItemPlayed(const QString &path);
    // Ebooks: EPUBs open in the built-in reader, PDFs in the default PDF viewer.
    Q_INVOKABLE void openBook(int row);
    Q_INVOKABLE void goToBookChapter(int index);
    Q_INVOKABLE void saveBookProgress(double fractionInChapter);
    Q_INVOKABLE void closeBook(double fractionInChapter);   // mark an audiobook / episode played or unplayed
    Q_INVOKABLE void rescan();
    // Media on a drive that is not plugged in is simply left out until the drive is back: every list shows only the folders that
    // can be reached right now, and a check every few seconds notices a drive coming or going (it then scans what came back).
    Q_PROPERTY(QStringList missingFolders READ missingFolders NOTIFY drivesChanged)
    QStringList missingFolders() const;
    Q_INVOKABLE bool folderMissing(const QString &path) const;
    Q_INVOKABLE void checkDrives();   // runs every few seconds on its own; callable for tests
    Q_INVOKABLE void playSongs(int row);    // play the song list starting at row
    Q_INVOKABLE void shuffleAll();
    Q_INVOKABLE QString formatTime(qint64 ms) const { return TrackListModel::formatDuration(ms); }

    // videos (spec §5b)
    Q_INVOKABLE void openVideoDetail(int row);
    Q_INVOKABLE void closeVideoDetail();
    Q_INVOKABLE void addVideoCategoryFolder(const QString &category, const QUrl &folder);
    Q_INVOKABLE void removeVideoCategoryFolder(const QString &category, const QString &path);
    // Fields are filled in by the user, never detected: title year rating score tagline overview genre director writers studio tags.
    Q_INVOKABLE void setVideoField(const QString &key, const QString &value);
    Q_INVOKABLE void addCastMember();
    Q_INVOKABLE void setCastMember(int index, const QString &name, const QString &role);
    Q_INVOKABLE void removeCastMember(int index);
    Q_INVOKABLE QString setCastPhoto(int index, const QUrl &image);   // "" ok, else a message
    Q_INVOKABLE void toggleVideoWatched();
    Q_INVOKABLE QString setVideoThumb(int row, const QUrl &image);   // "" ok, else a message
    Q_INVOKABLE void clearVideoThumb(int row);                       // back to the detected frame
    Q_INVOKABLE void playVideo(int row);                                  // opens the player, resumes if we have a position
    Q_INVOKABLE void closeVideoPlayer(qint64 positionMs, qint64 durationMs);
    Q_INVOKABLE void switchVideo(int row, qint64 positionMs, qint64 durationMs);   // from the up-next list: saves this one, opens that  // saves resume position, closes
    Q_INVOKABLE void addVideoComment(const QString &text);   // under the playing video
    Q_INVOKABLE void removeVideoComment(qint64 id);
    Q_INVOKABLE void saveVideoProgress(qint64 positionMs, qint64 durationMs); // periodic save while playing

signals:
    void coresChanged();
    void foldersChanged();
    void pictureAlbumsChanged();
    void drivesChanged();
    void gameSettingsChanged();
    void sectionSlotsChanged();
    void videoSlotsChanged();
    void pictureAlbumChanged();
    void videoCategoryChanged();
    void sectionFoldersChanged();
    void gamesFoldersChanged();
    void removedGamesChanged();
    void blurHiddenProfilesChanged();
    void programsChanged();
    void pendingEjectChanged();
    void gridDbKeyChanged();
    void gridDbPicked(const QString &error);
    void androidGamesChanged();
    void gamesShelfModeChanged();
    void recompsShelfModeChanged();
    void gamesStatusChanged();
    void notesyEnabledChanged();
    void notesyInChatChanged();
    void voiceChanged();
    void voiceCaptionChanged();
    void voiceStatusChanged();
    void voiceLevelChanged();
    void voiceDictated(const QString &text);              // a sentence said while dictating (to Notesy): words only, nothing is kept
    void notRunnableChanged();
    void voiceHeardChanged();
    void voiceDevicesChanged();
    void voiceCommand(const QVariantMap &command);        // {action, args, said, reply}: for the screen to carry out
    void gamesPauseMusicChanged();
    void bigPictureChanged();
    void bigPictureStartChanged();
    void gameDetailChanged();
    void shareRequested(const QString &kind, const QStringList &paths, const QString &label);   // asks the screen to show "copy or move to another profile"
    void mediaNotesChanged();                                 // a review or reply of a video, ebook, audiobook, picture or podcast changed
    void sectionStatusChanged();
    void bookChanged();
    void scanningChanged();
    void scanProgressChanged();
    void selectionChanged();
    void libraryChanged();
    void profileChanged();
    void profilesChanged();
    void searchChanged();
    void playlistsChanged();
    void playlistSelectionChanged();
    void quickplayChanged();
    void quickplayShowChanged();
    void appOpenRequested(const QString &app);   // quickplay wants this app opened on its pending target
    void genresChanged();
    void musicInfoChanged();
    void djChanged();
    void statsChanged();
    void appearanceChanged();
    void videoScanProgressChanged();
    void videoPlayerChanged();
    void videoDetailChanged();
    void videoViewStyleChanged();
    void appsEnabledChanged();
    void appHintsChanged();
    void appsBackgroundChanged();
    void tileSizeChanged();
    void lookChanged();
    void inPictureInPictureChanged();
    void pictureInPictureToggle();                 // the small window's play/pause button
    void pictureInPictureClosed();                 // the small window was closed with its X
    void appNetChanged();
    void videoChatChanged();
    void androidFolderPicked(const QString &token, const QUrl &folder);
    void videoOrientationChanged();
    void navStyleChanged();
    void statusNoteChanged();
    void videoVolumeChanged();
    void videoCommentsChanged();
    void myVideoCommentsChanged();

private:
    void reload();
    void reloadVideos();
    void reloadSections();
    void reloadSection(int i);
    int sectionIndexOf(const QString &kind) const;
    void openVideoFile(const QString &path);
    void saveFolders();
    void applySelection(const QString &artistName, const QString &albumTitle);
    QList<Track> albumTracks(const Album &a) const;
    void applyAlbumOverrides(QList<Album> &albums) const;
    ArtistMap artistMap() const;
    void artistsChanged();   // rebuild the collection after a merge/move/undo and remember it
    void activate(const QString &id, bool guest);
    static void setAside(const QString &file);
    void applySearch();
    void refreshPlaylist();
    void refreshQuickplay();
    QList<Track> tracksForPaths(const QStringList &paths) const;
    QList<Track> playlistTracks(const QString &key) const;
    QList<Track> tracksForAlbumRef(const QString &ref) const;
    QVariantMap tile(const QString &kind, const QString &ref, const QString &label) const;
    void onPosition();
    void saveResume(bool force);
    void flushResume();
    void onTrackChanged();
    void djTopUp();
    void saveProfileSettings();
    QVariantMap profileMap(const Profile &p) const;

    ProfileStore m_store;
    ProfileDb m_db;
    QHash<QString, TrackStats> m_stats;
    QList<Track> m_library;                 // everything under the profile's folders
    QHash<QString, int> m_libraryIndex;     // path -> row in m_library
    Collection m_fullCollection;            // unfiltered, for quickplay
    QVariantMap buildVideoDetail(const QString &path) const;
    QString m_videoViewStyle = QStringLiteral("window");
    bool m_appsEnabled = false;
    bool m_appHints = true;
    QString m_appsBg;                              // id of the chosen picture, or ""
    int m_appsDim = 25;
    QString m_gamesBg;
    int m_gamesDim = 25;
    bool validMainBackground(const QString &v) const;
    // The hard rule that protects the person's good experience: text and what is behind it must never be (nearly) the same colour.
    QList<QColor> backdropColors(const QString &bg, int dim) const;
    QString firstClash(const QVariantMap &colors, const QString &bg, int dim) const;    // the area whose text would not show, or ""
    void enforceLook();                                                                  // after the theme or a picture changed: undo what would no longer show
    QString m_lookProblem;
    QVariantMap m_textColors;
    QString m_mainBg;
    int m_mainDim = 25;
    int m_appsTileSize = 1;
    int m_gamesTileSize = 1;
    AppsLayout m_appsLayout;
    QJsonObject m_appsScheme, m_gamesScheme;   // the saved schemes (empty = none saved)
    AppsLayout m_recompLayouts[2];                               // the same for the person's recomps: [0] library, [1] installed (items are recomp ids)
    QJsonObject m_recompSchemes[2];
    QString m_recompsShelfMode = QStringLiteral("covers");
    QString m_recompsBg;
    int m_recompsDim = 25;
    int m_recompsTileSize = 1;
    AppsLayout m_gamesLayout;                                    // the same kind of layout for the games menu (items are game ids)
    QString appsFolderDir() const;
    struct AppsBg { QString id; double luma = 0.5; };
    QVector<AppsBg> m_appsBgs;
    QString appsBgDir() const;
    bool m_inPip = false;
    bool m_streamPlaying = false;                       // a stream makes sound (Android keeps the app alive in the background)
    bool m_serviceOn = false;
    void updatePlaybackService();
    QSet<QString> m_netAllowed;
#ifdef HOPTUNES_NET_APPS
    AppNet m_appNet;
    KickClient m_kick{&m_appNet};
    DeviantArtClient m_da{&m_appNet};
    AppHealth m_appHealth{&m_appNet};
    ArchiveClient m_archive{&m_appNet};
    LundukeClient m_lunduke{&m_appNet};
    RecompClient m_recomps{&m_appNet};
    GridDbClient m_gridDb{&m_appNet};
    Notesy m_notesy{&m_appNet};
    CoreClient m_cores{&m_appNet};
    UpdateClient m_updates{&m_appNet};
    StreamDock m_dock;
    OfflineStore m_offline;
    OfflineDownloads m_downloads{&m_appNet, &m_offline};
#endif
    QString m_videoComments = QStringLiteral("off");
    QString m_videoOrientation = QStringLiteral("auto");
    QString m_navStyle = QStringLiteral("bar");
    QString m_statusNote;
    int m_videoVolume = 100;
    bool m_videoChat = false;
    QString m_videoChatLook = QStringLiteral("clean");
    QString m_detailPath;                              // the video whose details page is open
    QHash<QString, QJsonObject> m_videoMeta;           // what this profile filled in per video, by path
    void saveVideoMeta(const QString &path);
    QHash<QString, QString> m_videoThumbOverrides;   // this profile's picked video thumbnails, by video path
    QHash<QString, AlbumOverride> m_albumOverrides;   // this profile's title/cover edits, by ref
    QStringList m_songOrder;                // this profile's manual order for the songs tab
    QString m_search;
    QString m_selPlaylist;
    TrackListModel m_playlistSongs;
    QVariantList m_qpPinned, m_qpHistory, m_qpNew;
    QString m_djSeed;
    QString m_theme = QStringLiteral("dark");
    bool m_reduceMotion = false;
    bool m_gamesPauseMusic = true;
    bool m_notesyOn = false, m_notesyChat = false;
    int m_notesyRate = 1;
    void updateVoiceListening();
    QHash<QString, QString> m_gameFolderKinds;      // games folder -> auto | steam | roms
    int m_notesyReplyId = 0;                       // the game reply Notesy is writing (0: none) and where it goes
    QString m_notesyReplyPath;
    bool m_voiceOn = false, m_voiceMuted = false, m_dictating = false;
    QList<VoiceCommands::Alias> m_voiceAliases;     // the person's own wording for what the speech engine mishears (per profile, saved with the settings)
    QString m_voicePendingGame, m_voicePendingTitle;   // "play <game>": asked first, started only by a spoken yes within a few seconds
    QElapsedTimer m_voicePendingAge;
    QString m_voiceSuggestText, m_voiceSuggestFrom, m_voiceSuggestTo;   // "did you mean anime?": the command to run on a spoken yes, and the two words (for "remember that")
    QElapsedTimer m_voiceSuggestAge;
    QString m_voiceLearnFrom, m_voiceLearnTo;                           // after a yes: what "remember that" would save for a minute
    QElapsedTimer m_voiceLearnAge;
    QString m_dictateWhy;
    QString m_voiceStatus = QStringLiteral("off"), m_voiceHeard, m_voiceDevice;
    bool m_voiceNoSound = false;
    QVariantList m_voiceDevices;
    std::unique_ptr<SpeechEngine> m_speech;
    SpeechService m_reader;                     // read aloud (the Lunduke news app): an installed speech program, nothing sent anywhere
    MicCapture m_mic;
    QString m_voiceWake = QStringLiteral("computer"), m_voiceCaption;
    bool m_loadingSettings = false;
    QStringList m_pendingOpen;
    QStringList m_openBatch;
    QTimer m_openTimer;
    quint32 m_djRound = 0;
    struct Listen { QString path; qint64 maxPos = 0; qint64 duration = 0; bool counted = false; } m_listen;
    QString m_profileId;          // empty when no profile is open
    QString checkPinLocked(const QString &id, const QString &pin);   // "" when the PIN is right (or none is set); else a plain sentence, with the 5-tries lock-out
    QVariantMap saveArchiveVerified(const ProfileArchive &a, const QUrl &file, const QString &profileId);
    QString m_exportVerifiedFor;  // profile id whose export was saved and read back; unlocks ejectProfile()
    bool m_guest = false;
    struct Program { QString id, name, path, icon; };       // icon: a file name inside programIconDir()
    QList<Program> m_programs;
    struct GameLaunch { QString program; bool ask = true; QString tmpl; QStringList args; QString label; };   // tmpl: set when the program is an emulator for this game (arguments with {rom})
    struct Emulator { QString program, tmpl; QStringList args; QString label; };
    EmuSession m_emu;
    QHash<QString, QString> m_builtinCore;              // the core a system uses, by system key (a name only: no program)
    QString builtinCoreFor(const QString &system, QString *name = nullptr, QString *path = nullptr) const;   // "" when none is installed and usable
    QHash<QString, Emulator> m_emulators;               // by system key: this computer only
    QString emulatorsFile() const;
    void loadEmulators();
    void saveEmulators();
    QHash<QString, GameLaunch> m_gameLaunch;            // by game path: the program a game starts (this computer only)
    std::function<bool(const QUrl &)> m_urlOpener;
    struct GameActivity { int launches = 0; qint64 last = 0; qint64 seconds = 0; qint64 first = 0; qint64 beaten = 0; qint64 beatenSeconds = 0; };
    QHash<QString, GameActivity> m_gameActivity;        // by game path: this computer only
    QString gameActivityFile() const;
    void loadGameActivity();
    void saveGameActivity();
    void noteGameStarted(const QString &path);
    QString gameLaunchFile() const;
    void loadGameLaunch();
    void saveGameLaunch();
    QString pickedProblem(const QString &program);
    QString checkedEmulator(const QVariantMap &emulator, QString *program, QStringList *args, QString *label);   // "" when it can be used, else why not
    QString addManualGameImpl(const QString &title, const QString &system, QString *pathOut);
    Launcher::Backend m_launchBackend;
    QString programsFile() const;
    QString programIconDir() const;
    void loadPrograms();
    void savePrograms();
    QStringList m_legacyFolders;  // pre-profile (M1/M2) setting, adopted by the first profile
    struct PinLock { int fails = 0; qint64 until = 0; };
    QHash<QString, PinLock> m_pinLocks;

    TrackIndex m_index;
    Scanner m_scanner{&m_index};
    TrackListModel m_songs;
    Player m_player;
    AudioAnalyzer m_audio;
    AlbumFall m_albumFall;
    MusyNoteGame m_musyNote;
    NekoCafeGame m_neko;
    PinballGame m_pinball;
    AnalysisGuard m_analysisGuard{Paths::dataDir()};
    bool m_analysisSafeMode = false;
    void updateAnalysisAvailable();
    Gamepad m_gamepad;
    PadNav m_padNav;
    KeyboardPolicy m_keyboard;
    bool m_bigPicture = false, m_bigPictureStart = false;
    QJsonObject m_nowPlaying;   // this profile's Now playing choices and high scores (settings.json "nowPlaying")
    QStringList m_folders;
    QStringList m_videoFolders;       // used only when m_videoFoldersOwn
    bool m_videoFoldersOwn = false;   // this profile has set its own video folders
    QHash<QString, QStringList> m_videoCatFolders;   // shows | cartoons | anime | other -> folders
    QString m_videoCategory = QStringLiteral("movies");
    QStringList watchedFolders() const;   // music, video and other folders, deduplicated
    void refreshWatcher();                // the folder watcher follows them (the game folders only near the top)
    int m_scanDone = 0;
    int m_scanTotal = 0;
    bool m_rescanPending = false;

    Collection m_collection;
    ArtistListModel m_artists;
    AlbumListModel m_artistAlbums;
    AlbumListModel m_allAlbums;
    TrackListModel m_albumSongs;
    int m_selArtist = -1;
    int m_selAlbum = -1;
    QStringList m_mosaicArt;

    QMap<QString, QString> m_artistMerges;   // artist as scanned -> the artist it was merged into
    QMap<QString, QString> m_albumMoves;     // album ref -> the artist it was moved to
    QVariantList m_qpLast, m_qpMost;
    QHash<QString, QString> m_pendingApp;        // app -> what quickplay wants it to open (a channel, an artist, an item)
    QMap<QString, bool> m_qpShow;                // quickplay parts the person turned off (missing = shown)
    TrackListModel m_genreSongs;
    QString m_selGenre;
    QVariantList m_genreList;
    QHash<QString, QList<int>> m_genreRows;      // case-folded genre -> rows in m_library
    void applySongGenres();                      // every song's genre is what was typed for it (or none)
    void rebuildGenres();
    QMap<QString, QString> m_songMoves;      // song path -> the artist it was moved to (this profile's fix; kept in its settings)
    QHash<QString, QString> m_albumNames;   // folder -> the name this profile gave its album
    QVariantList m_pictureAlbums;
    QString m_pictureAlbum;
    SectionListModel m_albumItems{SectionKind::Pictures};
    void rebuildPictureAlbums(const QList<SectionItem> &items);
    struct SectionState {
        SectionState(SectionKind k, SectionIndex *idx) : kind(k), model(k), scanner(k, idx) {}
        SectionKind kind;
        SectionListModel model;
        SectionScanner scanner;
        QStringList folders;
        SectionListModel slotItems{kind};   // the items of the open folder slot (audiobooks, podcasts)
        QString openSlot;
        int done = 0;
        int total = 0;
        bool rescanPending = false;
    };
    // The audiobook / podcast currently playing, whose position is saved as it plays.
    EpubBook m_book;
    QString m_bookPath;
    int m_bookChapter = 0;
    double m_bookResumeFraction = 0.0;
    QSet<QString> m_played;   // this profile's finished audiobooks and episodes
    QString m_resumePath;
    qint64 m_resumeSavedMs = 0;
    qint64 m_resumeLastMs = 0;
    qint64 m_resumeDurationMs = 0;
    SectionIndex m_sectionIndex;
    std::unique_ptr<SectionState> m_sec[4];

    GameIndex m_gameIndex;
    GameScanner m_gameScanner{&m_gameIndex};
    GameListModel m_games;
    QStringList m_gameFolders;
    QString m_gamesShelfMode = QStringLiteral("covers");
    bool m_gridDbHasKey = false;
    QVariantMap m_pendingEject;
    QString gridDbKeyFile() const;
    QString saveGameCoverImage(const QString &gamePath, QImage img);
    QString setGameCoverFromData(const QString &gamePath, const QByteArray &bytes);
    bool m_androidGamesOn = false;
    bool m_blurHidden = false;
    QString m_notRunnable;                                                     // a program file just refused only for the missing run mark
    QStringList m_steamRoots;                                                  // tests only: Steam folders to use instead of the usual places
    int m_steamRunningOverride = 0;                                            // tests only: 1 running, -1 not running, 0 look
    QList<AndroidGame> m_androidGames;
    bool m_androidListing = false;
    void refreshAndroidGames();
    QHash<QString, QJsonObject> m_mediaNotes;        // offline reviews and replies by "<kind>:<key>" (video, ebook, audiobook, picture, podcast)
    QHash<QString, QJsonObject> m_gameMeta;          // this profile's own title / notes per game, by path
    QHash<QString, QString> m_gameCovers;            // this profile's picked covers, by game path
    int m_gameScanDone = 0, m_gameScanTotal = 0;
    bool m_gameRescanPending = false;
    void reloadGames();
    void saveGameMeta(const QString &path);

    VideoIndex m_videoIndex;
    VideoScanner m_videoScanner{&m_videoIndex};
    VideoListModel m_videos;
    QList<Video> m_catVideos;        // every video of the current category, before a slot narrows it
    QVariantList m_videoSlots;
    QString m_videoSlot;
    QVariantMap m_sectionSlots, m_sectionOpenSlot;
    void resetSlots();
    QStringList reachable(const QStringList &folders) const;
    QStringList everyFolder() const;
    QTimer m_driveTimer;
    QSet<QString> m_reachableNow;
    bool m_driveStateKnown = false;
    void rebuildSectionSlots(SectionState &sec, const QList<SectionItem> &items, const QHash<QString, double> &progress);
    GstVideoPlayer m_gstVideo;
    LibraryWatcher m_watcher;
    int m_videoScanDone = 0;
    int m_videoScanTotal = 0;
    bool m_videoScanRescanPending = false;
    QElapsedTimer m_videoReloadClock;
    bool m_videoPlayerOpen = false;
    QString m_videoPlayerPath;
    qint64 m_videoPlayerResumeMs = 0;
};

} // namespace hop
