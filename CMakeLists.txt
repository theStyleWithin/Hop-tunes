cmake_minimum_required(VERSION 3.22)
project(hop-tunes VERSION 1.19.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Windows resources (icon, version details) for hop-tunes.exe and the portable launcher.
if(WIN32)
    enable_language(RC)
    set(HOPTUNES_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/hop-tunes.ico")
    set(HOPTUNES_RC_DESCRIPTION "Hop-tunes, a local-first music and video player")
    set(HOPTUNES_RC_FILENAME "hop-tunes.exe")
    configure_file(packaging/windows/hop-tunes.rc.in ${CMAKE_BINARY_DIR}/hop-tunes.rc @ONLY)
    set(HOPTUNES_RC_DESCRIPTION "Hop-tunes (portable)")
    set(HOPTUNES_RC_FILENAME "Hop-tunes-portable.exe")
    configure_file(packaging/windows/hop-tunes.rc.in ${CMAKE_BINARY_DIR}/hop-tunes-portable.rc @ONLY)
endif()

option(HOPTUNES_BUILD_APP   "Build the desktop application" ON)
option(HOPTUNES_BUILD_TESTS "Build unit tests" ON)
# Apps that use the internet (the Kick viewer): the only code that touches the network lives in src/net and src/apps.
# OFF builds contain none of it. The apps tab itself, and every networked app, are off until the person switches them on.
option(HOPTUNES_NET_APPS "Build the apps that use the internet" ON)
# Android: Qt reaches secure sites through OpenSSL 3, which the app must carry itself. Point this at the folder holding
# libssl_3.so and libcrypto_3.so for arm64-v8a (e.g. KDAB/android_openssl, ssl_3/arm64-v8a). Without it the Android build has no networked apps.
set(HOPTUNES_ANDROID_OPENSSL_DIR "" CACHE PATH "folder with libssl_3.so and libcrypto_3.so (Android, for the networked apps)")
set(HOPTUNES_NET_APPS_ON OFF)
if(HOPTUNES_NET_APPS AND (NOT ANDROID OR EXISTS "${HOPTUNES_ANDROID_OPENSSL_DIR}/libssl_3.so"))
    set(HOPTUNES_NET_APPS_ON ON)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Concurrent Gui Network Quick)
find_package(ZLIB REQUIRED)   # EpubBook unzips the book itself
if(ANDROID)
    # No pkg-config on Android: TagLib and SQLite are cross-built into HOPTUNES_ANDROID_PREFIX
    # (static, see docs/android.md) and given the same target names the rest of this file uses.
    set(HOPTUNES_ANDROID_PREFIX "" CACHE PATH "prefix holding the cross-built TagLib and SQLite")
    add_library(PkgConfig::TAGLIB INTERFACE IMPORTED)
    set_target_properties(PkgConfig::TAGLIB PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${HOPTUNES_ANDROID_PREFIX}/include;${HOPTUNES_ANDROID_PREFIX}/include/taglib"
        INTERFACE_LINK_LIBRARIES "${HOPTUNES_ANDROID_PREFIX}/lib/libtag.a;ZLIB::ZLIB")
    add_library(PkgConfig::SQLITE3 INTERFACE IMPORTED)
    set_target_properties(PkgConfig::SQLITE3 PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${HOPTUNES_ANDROID_PREFIX}/include"
        INTERFACE_LINK_LIBRARIES "${HOPTUNES_ANDROID_PREFIX}/lib/libsqlite3.a")
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(TAGLIB  REQUIRED IMPORTED_TARGET taglib)
    pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
endif()

# ---- core library: no GUI, no GStreamer (unit-testable) ---------------------
add_library(hoptunes_core STATIC
    src/core/Paths.h          src/core/Paths.cpp
    src/core/DiagLog.h        src/core/DiagLog.cpp
    src/core/ProfileStore.h src/core/ProfileStore.cpp
    src/core/AppsLayout.h src/core/AppsLayout.cpp
    src/core/MediaShare.h src/core/MediaShare.cpp
    src/ui/PadNav.h src/ui/PadNav.cpp src/ui/KeyboardPolicy.h src/ui/KeyboardPolicy.cpp
    src/core/Launcher.h src/core/Launcher.cpp src/core/Speech.h src/core/Speech.cpp
    src/emu/LibretroCore.h src/emu/LibretroCore.cpp
    src/emu/CoreCatalog.h src/emu/CoreCatalog.cpp
    src/emu/CoreInstall.h src/emu/CoreInstall.cpp
    src/emu/EmuPaths.h src/emu/EmuPaths.cpp
    src/emu/EmuHost.h src/emu/EmuHost.cpp
    src/voice/VoiceCommands.h src/voice/VoiceCommands.cpp src/voice/MediaMatch.h src/voice/MediaMatch.cpp
    src/voice/SpeechEngine.h src/voice/VoskEngine.h src/voice/VoskEngine.cpp
    src/library/Track.h
    src/core/Sql.h
    src/library/TrackIndex.h  src/library/TrackIndex.cpp
    src/game/BeatTracker.h    src/game/BeatTracker.cpp
    src/game/FallBoard.h      src/game/FallBoard.cpp
    src/game/MusyNote.h       src/game/MusyNote.cpp
    src/game/AudioAnalyzer.h  src/game/AudioAnalyzer.cpp
    src/game/AnalysisGuard.h  src/game/AnalysisGuard.cpp
    src/game/SpectrumAnalyzer.h src/game/SpectrumAnalyzer.cpp
    src/game/AlbumFall.h      src/game/AlbumFall.cpp
    src/game/MusyNoteGame.h   src/game/MusyNoteGame.cpp
    src/game/NekoCafe.h       src/game/NekoCafe.cpp
    src/game/NekoCafeGame.h   src/game/NekoCafeGame.cpp
    src/game/PinTable.h       src/game/PinTable.cpp
    src/game/PinballGame.h    src/game/PinballGame.cpp
    src/game/Gamepad.h        src/game/Gamepad.cpp
    src/library/ProfileDb.h   src/library/ProfileDb.cpp
    src/library/ProfileArchive.h src/library/ProfileArchive.cpp
    src/library/Smart.h       src/library/Smart.cpp
    src/library/TagReader.h   src/library/TagReader.cpp
    src/library/CoverArt.h    src/library/CoverArt.cpp
    src/library/CollectionModels.h src/library/CollectionModels.cpp
    src/library/TrackListModel.h src/library/TrackListModel.cpp
    src/library/Scanner.h     src/library/Scanner.cpp
    src/library/Video.h
    src/library/VideoIndex.h  src/library/VideoIndex.cpp
    src/library/VideoListModel.h src/library/VideoListModel.cpp
    src/library/LibraryWatcher.h src/library/LibraryWatcher.cpp
    src/library/Section.h     src/library/Section.cpp
    src/library/SectionIndex.h src/library/SectionIndex.cpp
    src/library/SectionListModel.h src/library/SectionListModel.cpp
    src/library/EpubBook.h    src/library/EpubBook.cpp
    src/library/Game.h        src/library/Game.cpp
    src/library/GameIndex.h   src/library/GameIndex.cpp
    src/library/GameListModel.h src/library/GameListModel.cpp
    src/core/NotesyModels.h src/core/NotesyModels.cpp src/core/NotesyPersona.h src/core/NotesyPersona.cpp
    src/core/AppUpdate.h src/core/AppUpdate.cpp
    src/core/SteamShortcuts.h src/core/SteamShortcuts.cpp
    src/library/GameScanner.h src/library/GameScanner.cpp
)
target_include_directories(hoptunes_core PUBLIC src)
target_include_directories(hoptunes_core PRIVATE third_party/libretro)
target_link_libraries(hoptunes_core PUBLIC Qt6::Core Qt6::Gui Qt6::Quick Qt6::Concurrent PkgConfig::TAGLIB PkgConfig::SQLITE3 ZLIB::ZLIB)
if(HOPTUNES_NET_APPS_ON)
    target_sources(hoptunes_core PRIVATE src/net/AppNet.h src/net/AppNet.cpp src/apps/KickClient.h src/apps/KickClient.cpp src/apps/AppHealth.h src/apps/AppHealth.cpp
                                         src/apps/WebpDecode.h src/apps/WebpDecode.cpp
                                         src/apps/OfflineStore.h src/apps/OfflineStore.cpp
                                         src/apps/StreamDock.h src/apps/StreamDock.cpp
                                         src/apps/DeviantArtClient.h src/apps/DeviantArtClient.cpp
                                         src/apps/ArchiveClient.h src/apps/ArchiveClient.cpp
                                         src/apps/LundukeClient.h src/apps/LundukeClient.cpp
                                         src/apps/RecompCatalog.h src/apps/RecompCatalog.cpp src/apps/RecompClient.h src/apps/RecompClient.cpp
                                         src/apps/RecompInstall.h src/apps/RecompInstall.cpp
                                         src/apps/RecompSaves.h src/apps/RecompSaves.cpp
                                         src/apps/RecompAdopt.h src/apps/RecompAdopt.cpp
                                         src/apps/GridDbClient.h src/apps/GridDbClient.cpp
                                         src/apps/LoopbackHttp.h src/apps/LoopbackHttp.cpp src/apps/LlamaBackend.h src/apps/LlamaBackend.cpp
                                         src/apps/Notesy.h src/apps/Notesy.cpp
                                         src/apps/CoreClient.h src/apps/CoreClient.cpp
                                         src/apps/UpdateClient.h src/apps/UpdateClient.cpp
                                         src/apps/Hls.h src/apps/Hls.cpp src/apps/OfflineDownloads.h src/apps/OfflineDownloads.cpp)
    # libwebp reads Kick's WebP pictures without depending on Qt's optional WebP plugin (missing on Android and some Linux installs)
    if(ANDROID)
        if(EXISTS "${HOPTUNES_ANDROID_PREFIX}/lib/libwebp.a")
            target_include_directories(hoptunes_core PUBLIC "${HOPTUNES_ANDROID_PREFIX}/include")
            target_link_libraries(hoptunes_core PUBLIC "${HOPTUNES_ANDROID_PREFIX}/lib/libwebp.a" "${HOPTUNES_ANDROID_PREFIX}/lib/libsharpyuv.a")
            if(EXISTS "${HOPTUNES_ANDROID_PREFIX}/lib/libcpufeatures-webp.a")
                target_link_libraries(hoptunes_core PUBLIC "${HOPTUNES_ANDROID_PREFIX}/lib/libcpufeatures-webp.a")
            endif()
            target_compile_definitions(hoptunes_core PUBLIC HOPTUNES_HAVE_WEBP=1)
        endif()
    else()
        pkg_check_modules(WEBP IMPORTED_TARGET libwebp)
        if(WEBP_FOUND)
            target_link_libraries(hoptunes_core PUBLIC PkgConfig::WEBP)
            target_compile_definitions(hoptunes_core PUBLIC HOPTUNES_HAVE_WEBP=1)
        else()
            message(STATUS "libwebp not found: Kick pictures need Qt's WebP plugin")
        endif()
    endif()
    target_link_libraries(hoptunes_core PUBLIC Qt6::Network)
    target_compile_definitions(hoptunes_core PUBLIC HOPTUNES_NET_APPS=1)
endif()
target_compile_options(hoptunes_core PRIVATE -Wall -Wextra)

# ---- playback library: GStreamer, still no GUI (unit-testable) -----------------
# On Android there is no GStreamer yet: HOPTUNES_HAVE_GST stays off, the GStreamer-only code
# compiles to small stubs, and Player gets a stand-in "gst/gst.h" (src/platform/android) so
# it reports "playback engine missing" instead of playing. A real Android engine comes later.
if(NOT ANDROID)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
# Video (spec §5b): GstDiscoverer + a frame-grab pipeline for the library side (probing,
# thumbnails), all parts of gst-plugins-base already required for audio. libmpv is the
# actual video *playback* engine — a new dependency, music keeps GStreamer.
pkg_check_modules(GST_PBUTILS REQUIRED IMPORTED_TARGET gstreamer-pbutils-1.0)
pkg_check_modules(GST_APP     REQUIRED IMPORTED_TARGET gstreamer-app-1.0)
pkg_check_modules(GST_VIDEO   REQUIRED IMPORTED_TARGET gstreamer-video-1.0)
# libmpv is the primary video *playback* engine (spec §5b) — not REQUIRED, unlike
# everything else above: it's not yet packaged for the Flatpak build (see that manifest's
# comment), and a build with no libmpv.pc should still produce a fully working Hop-tunes
# rather than fail to configure. MpvCore.cpp/MpvVideoItem.cpp each carry a stub
# implementation (#else branch, no mpv/* headers) for exactly this case — when
# HOPTUNES_HAVE_MPV is off, App::videoEngine() falls back to GstVideoPlayer (GStreamer's
# own qml6glsink/glsinkbin, needing no new dependency beyond gstreamer-plugins-base
# above) if that's available, else "none". Library scanning/probing (VideoScanner etc.)
# needs only gstreamer-plugins-base regardless, so Videos always scans and lists.
if(WIN32)
    # MSYS2's mpv.pc reports POSIX-style paths ("/ucrt64/include") that Windows CMake rejects, so
    # find libmpv directly and give it the same target name the rest of this file uses.
    find_path(MPV_INCLUDE_DIR mpv/client.h)
    find_library(MPV_LIBRARY NAMES mpv libmpv mpv-2 libmpv-2)
    if(MPV_INCLUDE_DIR AND MPV_LIBRARY)
        set(MPV_FOUND TRUE)
        add_library(PkgConfig::MPV INTERFACE IMPORTED)
        set_target_properties(PkgConfig::MPV PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${MPV_INCLUDE_DIR}"
            INTERFACE_LINK_LIBRARIES "${MPV_LIBRARY}")
    endif()
else()
    pkg_check_modules(MPV IMPORTED_TARGET mpv)
endif()
endif()
add_library(hoptunes_playback STATIC
    src/playback/Player.h     src/playback/Player.cpp
    src/playback/MpvCore.h    src/playback/MpvCore.cpp
    src/playback/GstVideoPlayer.h src/playback/GstVideoPlayer.cpp
    src/voice/MicCapture.h src/voice/MicCapture.cpp
    src/emu/EmuSession.h src/emu/EmuSession.cpp
    src/library/VideoProbe.h     src/library/VideoProbe.cpp
    src/library/VideoThumbnail.h src/library/VideoThumbnail.cpp
    src/library/VideoScanner.h   src/library/VideoScanner.cpp
    src/library/SectionScanner.h src/library/SectionScanner.cpp
)
target_link_libraries(hoptunes_playback PUBLIC hoptunes_core Qt6::Gui)
if(ANDROID)
    # Music on Android goes through Qt Multimedia, behind the small "gst/gst.h" stand-in.
    find_package(Qt6 6.4 REQUIRED COMPONENTS Multimedia)
    target_sources(hoptunes_playback PRIVATE src/platform/android/GstShim.cpp)
    target_include_directories(hoptunes_playback PUBLIC src/platform/android)
    target_link_libraries(hoptunes_playback PUBLIC Qt6::Multimedia)
else()
    target_link_libraries(hoptunes_playback PUBLIC PkgConfig::GST PkgConfig::GIO
        PkgConfig::GST_PBUTILS PkgConfig::GST_APP PkgConfig::GST_VIDEO)
    target_compile_definitions(hoptunes_playback PUBLIC HOPTUNES_HAVE_GST)
endif()
if(MPV_FOUND)
    target_link_libraries(hoptunes_playback PUBLIC PkgConfig::MPV)
    target_compile_definitions(hoptunes_playback PUBLIC HOPTUNES_HAVE_MPV)
else()
    message(STATUS "libmpv not found: video playback disabled (library scanning still works)")
endif()
if(NOT ANDROID)
    target_sources(hoptunes_playback PRIVATE src/platform/Mpris.h src/platform/Mpris.cpp)
endif()
target_compile_options(hoptunes_playback PRIVATE -Wall -Wextra)

# ---- desktop app --------------------------------------------------------------
if(HOPTUNES_BUILD_APP)
    # OpenGL: QQuickFramebufferObject (MpvVideoItem's base, spec §5b) needs Qt6::OpenGL
    # since Qt 6 split QOpenGLFramebufferObject etc. out of Gui.
    find_package(Qt6 6.4 REQUIRED COMPONENTS Gui Quick QuickControls2 OpenGL)

    # WIN32: a GUI program on Windows (no console window); the keyword does nothing elsewhere.
    set(HOPTUNES_APP_FILES
        src/main.cpp
        src/App.h                    src/App.cpp
        src/ui/MpvVideoItem.h        src/ui/MpvVideoItem.cpp
        src/ui/EmuScreen.h           src/ui/EmuScreen.cpp
        src/ui/qml.qrc
        assets/assets.qrc
    )
    if(ANDROID)
        qt_add_executable(hop-tunes ${HOPTUNES_APP_FILES})   # a shared library the Android app loads
        target_link_libraries(hop-tunes PRIVATE Qt6::CorePrivate)   # the system folder chooser (App::pickAndroidFolder)
        # The package folder is copied into the build folder so the internet permission is added only to builds that
        # contain the networked apps (a build without them never asks Android for network access).
        set(HOPTUNES_ANDROID_PKG "${CMAKE_BINARY_DIR}/android-package")
        file(REMOVE_RECURSE "${HOPTUNES_ANDROID_PKG}")
        file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/android/" DESTINATION "${HOPTUNES_ANDROID_PKG}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/android/AndroidManifest.xml")
        if(HOPTUNES_NET_APPS_ON)
            file(READ "${HOPTUNES_ANDROID_PKG}/AndroidManifest.xml" HOPTUNES_MANIFEST)
            string(REPLACE "<uses-permission android:name=\"android.permission.READ_MEDIA_AUDIO\"/>"
                "<uses-permission android:name=\"android.permission.INTERNET\"/>\n    <uses-permission android:name=\"android.permission.READ_MEDIA_AUDIO\"/>"
                HOPTUNES_MANIFEST "${HOPTUNES_MANIFEST}")
            file(WRITE "${HOPTUNES_ANDROID_PKG}/AndroidManifest.xml" "${HOPTUNES_MANIFEST}")
        endif()
        set_target_properties(hop-tunes PROPERTIES
            QT_ANDROID_PACKAGE_SOURCE_DIR "${HOPTUNES_ANDROID_PKG}"
            QT_ANDROID_ABIS "arm64-v8a"
            QT_ANDROID_MIN_SDK_VERSION 24
            QT_ANDROID_TARGET_SDK_VERSION 34)
        if(HOPTUNES_NET_APPS_ON)
            set_target_properties(hop-tunes PROPERTIES QT_ANDROID_EXTRA_LIBS
                "${HOPTUNES_ANDROID_OPENSSL_DIR}/libssl_3.so;${HOPTUNES_ANDROID_OPENSSL_DIR}/libcrypto_3.so")
        endif()
    else()
        add_executable(hop-tunes WIN32 ${HOPTUNES_APP_FILES})
    endif()
    if(WIN32)
        target_sources(hop-tunes PRIVATE src/platform/WinRuntime.h src/platform/WinRuntime.cpp ${CMAKE_BINARY_DIR}/hop-tunes.rc)
    endif()
    target_compile_definitions(hop-tunes PRIVATE HOPTUNES_VERSION="${PROJECT_VERSION}")
    target_link_libraries(hop-tunes PRIVATE hoptunes_playback Qt6::Gui Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL)
    target_compile_options(hop-tunes PRIVATE -Wall -Wextra)

    # The single-file portable exe: a small launcher the packaging step appends the app to
    # (packaging/windows/build-portable.sh). Static, so it needs nothing next to it.
    if(WIN32)
        add_executable(hop-tunes-portable WIN32 packaging/windows/portable-launcher.cpp ${CMAKE_BINARY_DIR}/hop-tunes-portable.rc)
        target_compile_features(hop-tunes-portable PRIVATE cxx_std_17)
        target_compile_definitions(hop-tunes-portable PRIVATE UNICODE _UNICODE)
        target_link_options(hop-tunes-portable PRIVATE -municode -static -static-libgcc -static-libstdc++)
        target_link_libraries(hop-tunes-portable PRIVATE z)
    endif()

    include(cmake/NotesyEngine.cmake)
    hoptunes_bundle_llama()
    include(cmake/SpeechEngine.cmake)
    hoptunes_bundle_speech()

    if(NOT ANDROID)
        include(GNUInstallDirs)
        install(TARGETS hop-tunes RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
        set(HOPTUNES_APP_ID io.github.thestylewithin.Hop-tunes)
        install(FILES packaging/${HOPTUNES_APP_ID}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES packaging/${HOPTUNES_APP_ID}.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
        install(FILES packaging/${HOPTUNES_APP_ID}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
        install(FILES docs/hop-tunes.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
        install(FILES THIRD_PARTY_NOTICES.md README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
    endif()
endif()

# ---- tests --------------------------------------------------------------------
if(HOPTUNES_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
    add_executable(test_library tests/test_library.cpp)
    target_link_libraries(test_library PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME library COMMAND test_library)

    add_library(fake_core MODULE tests/fake_core.cpp)
    set_target_properties(fake_core PROPERTIES PREFIX "" OUTPUT_NAME "fake_libretro")
    target_include_directories(fake_core PRIVATE third_party/libretro)
    add_executable(emu_host_main tests/emu_host_main.cpp)
    target_link_libraries(emu_host_main PRIVATE hoptunes_core)
    add_executable(test_emulator tests/test_emulator.cpp)
    target_link_libraries(test_emulator PRIVATE hoptunes_playback Qt6::Test)
    target_compile_definitions(test_emulator PRIVATE FAKE_CORE="$<TARGET_FILE:fake_core>" HELPER="$<TARGET_FILE:emu_host_main>")
    add_dependencies(test_emulator fake_core emu_host_main)
    add_test(NAME emulator COMMAND test_emulator)
    add_executable(test_libretro tests/test_libretro.cpp)
    target_link_libraries(test_libretro PRIVATE hoptunes_core Qt6::Test)
    target_compile_definitions(test_libretro PRIVATE FAKE_CORE="$<TARGET_FILE:fake_core>")
    add_dependencies(test_libretro fake_core)
    add_test(NAME libretro COMMAND test_libretro)

    add_executable(test_cores tests/test_cores.cpp)
    target_link_libraries(test_cores PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME cores COMMAND test_cores)

    add_executable(test_game tests/test_game.cpp)
    target_link_libraries(test_game PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME game COMMAND test_game)

    add_executable(test_neko tests/test_neko.cpp)
    target_link_libraries(test_neko PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME neko COMMAND test_neko)

    if(HOPTUNES_NET_APPS_ON)
        add_executable(test_net tests/test_net.cpp)
        target_link_libraries(test_net PRIVATE hoptunes_core Qt6::Test)
        target_compile_definitions(test_net PRIVATE HOPTUNES_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME net COMMAND test_net)
    endif()

    add_executable(test_profiles tests/test_profiles.cpp)
    target_link_libraries(test_profiles PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME profiles COMMAND test_profiles)
    add_executable(test_appslayout tests/test_appslayout.cpp)
    target_link_libraries(test_appslayout PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME appslayout COMMAND test_appslayout)
    add_executable(test_mediashare tests/test_mediashare.cpp)
    target_link_libraries(test_mediashare PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME mediashare COMMAND test_mediashare)
    if(HOPTUNES_NET_APPS_ON)
        add_executable(test_notesy tests/test_notesy.cpp)
        target_link_libraries(test_notesy PRIVATE hoptunes_core Qt6::Test)
        add_test(NAME notesy COMMAND test_notesy)
        add_executable(test_updateclient tests/test_updateclient.cpp)
        target_link_libraries(test_updateclient PRIVATE hoptunes_core Qt6::Test)
        add_test(NAME updateclient COMMAND test_updateclient)
        add_executable(test_voice tests/test_voice.cpp)
        target_link_libraries(test_voice PRIVATE hoptunes_core Qt6::Test)
        target_compile_definitions(test_voice PRIVATE HOPTUNES_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME voice COMMAND test_voice)
    endif()
    add_executable(test_appupdate tests/test_appupdate.cpp)
    target_link_libraries(test_appupdate PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME appupdate COMMAND test_appupdate)
    add_executable(test_steamshortcuts tests/test_steamshortcuts.cpp)
    target_link_libraries(test_steamshortcuts PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME steamshortcuts COMMAND test_steamshortcuts)

    add_executable(test_launcher tests/test_launcher.cpp)
    target_link_libraries(test_launcher PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME launcher COMMAND test_launcher)

    add_executable(test_m4 tests/test_m4.cpp)
    target_link_libraries(test_m4 PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME playlists-search-dj COMMAND test_m4)

    add_executable(test_player tests/test_player.cpp)
    target_link_libraries(test_player PRIVATE hoptunes_playback Qt6::Test)
    # Run the playback tests against both GStreamer engines.
    add_test(NAME player COMMAND test_player)
    set_tests_properties(player PROPERTIES ENVIRONMENT "HOPTUNES_AUDIO_SINK=fakesink sync=true")
    add_test(NAME player-playbin COMMAND test_player)
    set_tests_properties(player-playbin PROPERTIES ENVIRONMENT "HOPTUNES_AUDIO_SINK=fakesink sync=true;HOPTUNES_PLAYBIN=playbin")
    add_test(NAME player-playbin3 COMMAND test_player)
    set_tests_properties(player-playbin3 PROPERTIES ENVIRONMENT "HOPTUNES_AUDIO_SINK=fakesink sync=true;HOPTUNES_PLAYBIN=playbin3")

    # MPRIS needs a D-Bus session bus; the test starts its own private one (skips if unavailable).
    if(NOT WIN32)
        add_executable(test_mpris tests/test_mpris.cpp)
        target_link_libraries(test_mpris PRIVATE hoptunes_playback Qt6::Test)
        add_test(NAME mpris COMMAND test_mpris)
        set_tests_properties(mpris PROPERTIES ENVIRONMENT "HOPTUNES_AUDIO_SINK=fakesink sync=true")
    endif()

    add_executable(test_games tests/test_games.cpp)
    target_link_libraries(test_games PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME games COMMAND test_games)

    add_executable(test_paths tests/test_paths.cpp)
    target_link_libraries(test_paths PRIVATE hoptunes_core Qt6::Test)
    add_test(NAME paths COMMAND test_paths)

    add_executable(test_epub tests/test_epub.cpp)
    target_link_libraries(test_epub PRIVATE hoptunes_core Qt6::Gui Qt6::Test)
    add_test(NAME epub COMMAND test_epub)

    add_executable(test_sections tests/test_sections.cpp)
    target_link_libraries(test_sections PRIVATE hoptunes_playback Qt6::Test)
    add_test(NAME sections COMMAND test_sections)

    # Video (spec §5b): probing, thumbnailing and the headless (vo=null/ao=null) mpv core —
    # no Qt Quick needed, same shape as test_player/test_mpris.
    add_executable(test_video tests/test_video.cpp)
    target_link_libraries(test_video PRIVATE hoptunes_playback Qt6::Test)
    add_test(NAME video COMMAND test_video)
    set_tests_properties(video PROPERTIES TIMEOUT 120)

    # Closing a video while the window lives on must not abort mpv (needs a display with OpenGL: Xvfb with Qt 6.4, or a Qt whose xcb plugin has
    # its libraries). Only registered where xvfb-run exists.
    find_program(XVFB_RUN xvfb-run)
    find_library(XCB_CURSOR_LIB xcb-cursor)
    if(HOPTUNES_BUILD_APP AND XVFB_RUN AND (Qt6_VERSION VERSION_LESS 6.5 OR XCB_CURSOR_LIB))
        add_executable(test_video_teardown tests/test_video_teardown.cpp src/ui/MpvVideoItem.cpp)
        target_link_libraries(test_video_teardown PRIVATE hoptunes_playback Qt6::Gui Qt6::Quick Qt6::OpenGL Qt6::Test)
        add_test(NAME videoteardown COMMAND ${XVFB_RUN} -a -s "-screen 0 1280x800x24" $<TARGET_FILE:test_video_teardown>)
        set_tests_properties(videoteardown PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=xcb")
    endif()

    # Profile flows driven through the real QML UI, offscreen.
    if(HOPTUNES_BUILD_APP)
        add_executable(test_ui tests/test_ui.cpp src/App.cpp src/ui/MpvVideoItem.cpp src/ui/EmuScreen.cpp src/ui/qml.qrc assets/assets.qrc)
        target_link_libraries(test_ui PRIVATE hoptunes_playback Qt6::Gui Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL Qt6::Test)
        target_compile_definitions(test_ui PRIVATE HOPTUNES_VERSION="${PROJECT_VERSION}")
        target_compile_definitions(test_ui PRIVATE FAKE_CORE="$<TARGET_FILE:fake_core>" HELPER="$<TARGET_FILE:emu_host_main>")
        add_dependencies(test_ui fake_core emu_host_main)
        target_compile_definitions(test_ui PRIVATE HOPTUNES_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")

        # Damaged files, odd names, broken databases and playlists must never crash or block startup.
        add_executable(test_robust tests/test_robust.cpp src/App.cpp)
        target_link_libraries(test_robust PRIVATE hoptunes_playback Qt6::Gui Qt6::Quick Qt6::Test)
        add_test(NAME robustness COMMAND test_robust)
        set_tests_properties(robustness PROPERTIES TIMEOUT 180)
        add_test(NAME ui COMMAND test_ui)
        set_tests_properties(ui PROPERTIES TIMEOUT 600)
    endif()
endif()
