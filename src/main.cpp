// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "emu/EmuHost.h"
#include <QCoreApplication>
#include <cstring>
#include "App.h"
#include "core/DiagLog.h"
#include "core/Paths.h"
#include "core/ProfileStore.h"
#ifdef HOPTUNES_HAVE_GST
#include "platform/Mpris.h"
#endif
#ifdef Q_OS_WIN
#include "platform/WinRuntime.h"
#endif
#include "ui/MpvVideoItem.h"
#include "ui/EmuScreen.h"

#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#include <QCoreApplication>
#endif
#include <memory>
#ifdef HOPTUNES_NET_APPS
#include "apps/RecompClient.h"
#endif
#include <QCommandLineParser>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTimer>

#include <cstdio>

#ifdef HOPTUNES_HAVE_GST
#include <gst/gst.h>
#endif

int main(int argc, char *argv[])
{
    // A game in the built-in libretro front end runs in a helper process (the same program), so a core that crashes cannot take the window with it.
    if (argc >= 2 && std::strcmp(argv[1], "--emulator-host") == 0) {
        QCoreApplication app(argc, argv);
        return hop::runEmulatorHost(argc, argv);
    }
#ifdef HOPTUNES_NET_APPS
    // A Steam shortcut for one recomp starts `hop-tunes --play-recomp <install folder> <id>`: it starts that recomp the way the play button does, with no window,
    // and stays until the game ends (Steam counts the game as running meanwhile).
    if (argc >= 2 && std::strcmp(argv[1], "--play-recomp") == 0) {
        QCoreApplication app(argc, argv);
        if (argc != 4) { fprintf(stderr, "usage: hop-tunes --play-recomp <folder recomps are installed in> <recomp id>\n"); return 2; }
        QString why;
        const int code = hop::RecompClient::playAndWait(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]), &why);
        if (!why.isEmpty()) fprintf(stderr, "hop-tunes: %s\n", qPrintable(why));
        return code;
    }
#endif
    // QQuickFramebufferObject (MpvVideoItem, spec §5b) needs the OpenGL scenegraph backend;
    // must be set before QGuiApplication exists.
    // HOPTUNES_SOFTWARE_RENDER=1 draws without OpenGL (headless smoke tests, machines with no usable
    // GPU driver); video through libmpv needs the OpenGL path, everything else works.
#ifdef Q_OS_ANDROID
    // Returning from another screen (the system folder chooser) froze the app on one phone ("isn't responding").
    // The single-threaded render loop avoids a GUI/render thread hand-over that can stall there. A guess, logged.
    if (!qEnvironmentVariableIsSet("QSG_RENDER_LOOP")) qputenv("QSG_RENDER_LOOP", "basic");
#endif
    QQuickWindow::setGraphicsApi(qEnvironmentVariableIsSet("HOPTUNES_SOFTWARE_RENDER")
                                     ? QSGRendererInterface::Software : QSGRendererInterface::OpenGL);
#ifdef Q_OS_WIN
    hop::winruntime::setupBundledRuntime();
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if (a == "--version" || a == "-v" || a == "--help" || a == "-h" || a == "--forget-pin") {
            hop::winruntime::attachConsoleForTextOutput();
            break;
        }
    }
#endif
    // --help / --version answer without a display (packaging checks, servers).
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if (a == "--version" || a == "-v") { printf("hop-tunes %s\n", HOPTUNES_VERSION); return 0; }
        if (a == "--help" || a == "-h") {
            printf("Usage: hop-tunes [options] [files or folders...]\n"
                   "Hop-tunes: a local-first music player. Offline, no accounts.\n\n"
                   "Options:\n"
                   "  -h, --help                Show this help.\n"
                   "  -v, --version             Show the version.\n"
                   "  --forget-pin <profile>    Remove a forgotten PIN from a profile.\n"
                   "  --play-recomp <folder> <id>  Start an installed recomp with no window and wait for it (what its Steam shortcut runs).\n\n"
                   "Files and folders given here start playing. If Hop-tunes is already running,\n"
                   "they are sent to that window instead.\n");
            return 0;
        }
        if (a == "--forget-pin") {
            // A PIN is a privacy curtain (spec §3.2), so whoever can run Hop-tunes as this
            // user may lift it. Nothing else in the profile changes.
            if (i + 1 >= argc) { fprintf(stderr, "usage: hop-tunes --forget-pin <profile name>\n"); return 2; }
            const QString name = QString::fromLocal8Bit(argv[i + 1]);
            hop::ProfileStore store(hop::Paths::profilesDir());
            if (!store.load()) { fprintf(stderr, "cannot read profiles: %s\n", qPrintable(store.lastError())); return 1; }
            for (const hop::Profile &p : store.profiles()) {
                if (p.name.compare(name, Qt::CaseInsensitive) != 0) continue;
                if (!p.hasPin) { printf("profile \"%s\" has no PIN\n", qPrintable(p.name)); return 0; }
                if (!store.setPin(p.id, {})) { fprintf(stderr, "could not save: %s\n", qPrintable(store.lastError())); return 1; }
                printf("removed the PIN from \"%s\"\n", qPrintable(p.name));
                return 0;
            }
            fprintf(stderr, "no profile called \"%s\"\n", qPrintable(name));
            return 1;
        }
    }
#ifdef HOPTUNES_HAVE_GST
    gst_init(&argc, &argv);
    // The GStreamer video fallback's QML type (GstVideoSurfaceView.qml, used when
    // HOPTUNES_HAVE_MPV is off) only self-registers once its plugin .so is actually
    // loaded — and VideoPlayerView.qml always parses that file's imports at startup,
    // whichever engine ends up active. Force the load now, before QGuiApplication exists
    // (verified necessary in exactly that order, not after).
    if (GstElement *probe = gst_element_factory_make("qml6glsink", nullptr)) gst_object_unref(probe);
#endif

    QGuiApplication app(argc, argv);
    // Phones have no terminal: keep a small log (settings > diagnostics). Elsewhere only when asked for.
#ifdef Q_OS_ANDROID
    hop::DiagLog::install(hop::Paths::dataDir());
    hop::DiagLog::note(QStringLiteral("render loop: ") + qEnvironmentVariable("QSG_RENDER_LOOP"));
#else
    if (qEnvironmentVariableIsSet("HOPTUNES_DIAG")) hop::DiagLog::install(hop::Paths::dataDir());
#endif
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app, [](Qt::ApplicationState s) {
        hop::DiagLog::note(QStringLiteral("app state: %1").arg(int(s)));   // 0 suspended, 1 hidden, 2 inactive, 4 active
    });
#ifdef Q_OS_ANDROID
    {   // reading your own music, films and pictures needs the media permissions (asked once)
        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        const jint sdk = QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");
        const QStringList perms = sdk >= 33
            ? QStringList{QStringLiteral("android.permission.READ_MEDIA_AUDIO"), QStringLiteral("android.permission.READ_MEDIA_VIDEO"),
                          QStringLiteral("android.permission.READ_MEDIA_IMAGES"), QStringLiteral("android.permission.POST_NOTIFICATIONS")}
            : QStringList{QStringLiteral("android.permission.READ_EXTERNAL_STORAGE")};
        QJniEnvironment env;
        jobjectArray arr = env->NewObjectArray(perms.size(), env->FindClass("java/lang/String"), nullptr);
        for (int i = 0; i < perms.size(); ++i) {
            const QJniObject name = QJniObject::fromString(perms[i]);
            env->SetObjectArrayElement(arr, i, name.object<jstring>());
        }
        activity.callMethod<void>("requestPermissions", "([Ljava/lang/String;I)V", arr, jint(1));
    }
#endif
    QGuiApplication::setApplicationName(QStringLiteral("hop-tunes"));
    QGuiApplication::setOrganizationName(QStringLiteral("hop-tunes"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Hop-tunes"));
    QGuiApplication::setApplicationVersion(QStringLiteral(HOPTUNES_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.thestylewithin.Hop-tunes"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    // Command line: hop-tunes [--help] [--version] [files or folders...]
    // Unknown options are ignored (desktop launchers sometimes add their own).
    QCommandLineParser parser;
    parser.addPositionalArgument(QStringLiteral("files"), QStringLiteral("Music files or folders to play."), QStringLiteral("[files...]"));
    parser.parse(QCoreApplication::arguments());
    QStringList files;
    for (const QString &f : parser.positionalArguments())
        files << (f.startsWith(QLatin1String("file:")) ? f : QFileInfo(f).absoluteFilePath());

    // One window per session: a second launch hands its files to the running one.
    const bool devRun = qEnvironmentVariableIsSet("HOPTUNES_SCREENSHOT") || qEnvironmentVariableIsSet("HOPTUNES_NO_MPRIS");
#ifdef HOPTUNES_HAVE_GST
    if (!devRun) {
        QStringList uris;
        for (const QString &f : files) uris << (f.startsWith(QLatin1String("file:")) ? f : QUrl::fromLocalFile(f).toString());
        if (hop::Mpris::forwardToRunningInstance(uris)) return 0;
    }
#else
    Q_UNUSED(devRun)
#endif

    // The design uses Jost (SIL OFL), bundled so the app looks the same on every distro.
    // Its internal family name is "Jost*"; the QML asks for "Jost".
    QString jostFamily;
    for (const char *f : {":/fonts/Jost-300-Light.ttf", ":/fonts/Jost-400-Book.ttf", ":/fonts/Jost-500-Medium.ttf"}) {
        const int id = QFontDatabase::addApplicationFont(QString::fromLatin1(f));
        if (id >= 0 && jostFamily.isEmpty()) jostFamily = QFontDatabase::applicationFontFamilies(id).value(0);
    }
    QStringList fallbacks{QStringLiteral("Inter"), QStringLiteral("Noto Sans"),
                          QStringLiteral("Cantarell"), QStringLiteral("DejaVu Sans")};
    if (!jostFamily.isEmpty() && jostFamily != QLatin1String("Jost")) fallbacks.prepend(jostFamily);
    if (jostFamily != QLatin1String("Jost")) QFont::insertSubstitutions(QStringLiteral("Jost"), fallbacks);

    hop::App hopApp;
#ifdef Q_OS_ANDROID
    hopApp.gamepad()->registerAndroid();   // game controllers: the activity reports them to this object
    hopApp.registerPictureInPicture();     // a stream popped out into a small window (picture in picture)
#endif
    if (!hopApp.init()) return 1;

    hop::registerVideoQmlTypes();
    hop::registerEmuQmlTypes();
    QQmlApplicationEngine engine;
    hopApp.installImageProviders(&engine);
    engine.rootContext()->setContextProperty(QStringLiteral("hop"), &hopApp);
    // Developer hook: HOPTUNES_VIEW=collection|artists|albums|songs|nowplaying|quickplay|settings picks the first view.
    engine.rootContext()->setContextProperty(QStringLiteral("initialView"),
                                             QString::fromLocal8Bit(qgetenv("HOPTUNES_VIEW")));
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;
    if (auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
        using hop::DiagLog::note;
        QObject::connect(w, &QQuickWindow::sceneGraphError, w, [](QQuickWindow::SceneGraphError, const QString &m) { note(QStringLiteral("scene graph error: ") + m); });
        QObject::connect(w, &QQuickWindow::sceneGraphInitialized, w, [] { note(QStringLiteral("scene graph initialised")); });
        QObject::connect(w, &QQuickWindow::sceneGraphInvalidated, w, [] { note(QStringLiteral("scene graph invalidated")); });
        QObject::connect(w, &QWindow::visibleChanged, w, [](bool v) { note(QStringLiteral("window visible: %1").arg(v)); });
        // Coming back from another screen (the system folder chooser): make sure the window repaints.
        QObject::connect(&app, &QGuiApplication::applicationStateChanged, w, [w](Qt::ApplicationState s) {
            if (s != Qt::ApplicationActive) return;
            note(QStringLiteral("active again: repaint requested, window %1x%2").arg(w->width()).arg(w->height()));
            w->update();
            w->requestUpdate();
        });
        // log the first frame after each resume
        auto frames = std::make_shared<int>(0);
        QObject::connect(&app, &QGuiApplication::applicationStateChanged, w, [frames](Qt::ApplicationState s) { if (s == Qt::ApplicationActive) *frames = 0; });
        QObject::connect(w, &QQuickWindow::frameSwapped, w, [frames] { if (*frames < 3) note(QStringLiteral("frame %1 drawn").arg(++*frames)); });
    }

#ifdef HOPTUNES_HAVE_GST
    // Media keys / desktop media widgets.
    hop::Mpris mpris(hopApp.player());
    QObject::connect(&mpris, &hop::Mpris::quitRequested, &app, &QCoreApplication::quit);
    QObject::connect(&mpris, &hop::Mpris::openUriRequested, &hopApp, &hop::App::openUri);
    QObject::connect(&mpris, &hop::Mpris::raiseRequested, &app, [&engine] {
        if (auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) { w->show(); w->raise(); w->requestActivate(); }
    });
    mpris.start();
#endif
    hopApp.openFiles(files);   // played now, or once a profile is open

    // Developer hook: HOPTUNES_AUTOPLAY=<row> starts playing that song once the library has loaded.
    bool autoplayOk = false;
    const int autoplayRow = qEnvironmentVariableIntValue("HOPTUNES_AUTOPLAY", &autoplayOk);
    if (autoplayOk) {
        auto tryPlay = [&hopApp, autoplayRow] {
            if (!hopApp.player()->hasTrack() && hopApp.songs()->count() > autoplayRow) hopApp.playSongs(autoplayRow);
        };
        QObject::connect(hopApp.songs(), &hop::TrackListModel::countChanged, &app, tryPlay);
        tryPlay();
    }

    // Developer hook: HOPTUNES_SCREENSHOT=/path/out.png saves the window after startup, then quits.
    const QString shot = QString::fromLocal8Bit(qgetenv("HOPTUNES_SCREENSHOT"));
    if (!shot.isEmpty()) {
        QTimer::singleShot(2500, &app, [&engine, &hopApp, shot] {
            bool saved = false;
            if (auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                saved = w->grabWindow().save(shot);
            // One machine-readable line for automated smoke tests.
            const hop::Player *p = hopApp.player();
            fprintf(stdout, "hop-tunes selftest: version=%s profile=\"%s\" songs=%d playing=%d position_ms=%lld screenshot=%d error=\"%s\"\n",
                    HOPTUNES_VERSION, qPrintable(hopApp.profile().value(QStringLiteral("name")).toString()), hopApp.songs()->count(), p->isPlaying() ? 1 : 0,
                    static_cast<long long>(p->position()), saved ? 1 : 0, qPrintable(p->error()));
            fflush(stdout);
            QCoreApplication::exit(saved ? 0 : 2);
        });
    }
    return app.exec();
}
