// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "voice/MediaMatch.h"
#include "voice/VoiceCommands.h"
#include "voice/VoskEngine.h"

#include <QDir>
#include <array>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QtTest>

using namespace hop;
using namespace hop::VoiceCommands;

class TestVoice : public QObject {
    Q_OBJECT
private slots:
    void wordsAreTidied()
    {
        QCOMPARE(normalise("Computer, take me to the MOVIES!"), QStringLiteral("computer take me to the movies"));
        QCOMPARE(normalise("scroll down two times"), QStringLiteral("scroll down 2 times"));
        QCOMPARE(normalise("scroll down x5"), QStringLiteral("scroll down 5 times"));
        QCOMPARE(normalise("scroll down 5x"), QStringLiteral("scroll down 5 times"));
        QCOMPARE(normalise("  what's   playing "), QStringLiteral("whats playing"));
    }
    void withoutTheWakeWordNothingHappens()
    {
        const VoiceIntent v = parse("take me to the movies");
        QVERIFY(!v.ok && !v.heardWake && v.reply.isEmpty());
        QVERIFY(parse("take me to the movies", "computer", false).ok);                   // push to talk needs no wake word
        QVERIFY(!parse("my computer is slow and take me to the movies").ok);              // only at the start
    }
    void aCustomWakeWordWorks()
    {
        QVERIFY(parse("notesy take me to settings", "Notesy").ok);
        QVERIFY(!parse("computer take me to settings", "notesy").ok);
        QCOMPARE(parse("notesy", "notesy").reply, QStringLiteral("yes?"));                // just the wake word: she listens
    }
    void goingPlaces()
    {
        VoiceIntent v = parse("computer take me to the movies");
        QVERIFY(v.ok);
        QCOMPARE(v.action, QStringLiteral("goto"));
        QCOMPARE(v.args.value("tab").toString(), QStringLiteral("videos"));
        QCOMPARE(v.args.value("category").toString(), QStringLiteral("movies"));
        v = parse("Computer, please open settings");
        QCOMPARE(v.args.value("view").toString(), QStringLiteral("settings"));
        v = parse("computer show me the shows");
        QCOMPARE(v.args.value("category").toString(), QStringLiteral("shows"));
        v = parse("computer go to games");
        QCOMPARE(v.args.value("tab").toString(), QStringLiteral("games"));
        v = parse("computer go to now playing");
        QCOMPARE(v.args.value("view").toString(), QStringLiteral("now playing"));
        v = parse("computer take me to narnia");
        QVERIFY(!v.ok);
        QVERIFY(v.reply.contains("narnia"));
    }
    void aSpeechEngineDropsLittleWordsSoTheyAreOptional()
    {
        QCOMPARE(parse("computer take me the movies").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse("computer go games").args.value("tab").toString(), QStringLiteral("games"));
        QCOMPARE(parse("computer scroll the bottom").args.value("edge").toString(), QStringLiteral("bottom"));
        QCOMPARE(parse("computer take me two the movies").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse("computer search four star wars").args.value("term").toString(), QStringLiteral("star wars"));
        QCOMPARE(parse("computer scroll bottom").args.value("edge").toString(), QStringLiteral("bottom"));
        QCOMPARE(parse("computer open the games").args.value("tab").toString(), QStringLiteral("games"));
    }
    // What the real Vosk recogniser handed the parser for "computer, take me to the movies" and friends (spoken with synthetic voices): small words
    // dropped or garbled, "[unk]" for a word it could not make out. These used to be "sorry, I did not understand".
    void realRecogniserOutputStillGoesToThePlace()
    {
        const QList<std::array<QString, 3>> heard = {      // heard, tab, category
            {"computer take [unk] movies", "videos", "movies"},
            {"computer take me two the movies", "videos", "movies"},
            {"computer take me movies", "videos", "movies"},
            {"computer take mute cartoons", "videos", "cartoons"},
            {"computer take me two cartoon", "videos", "cartoons"},
            {"computer go shows", "videos", "shows"},
            {"computer shows", "videos", "shows"},
            {"computer take me ten the podcasts", "podcasts", ""},
            {"computer go top podcasts", "podcasts", ""},
            {"computer go to game", "games", ""},
            {"computer take [unk] ebooks", "ebooks", ""},
            {"computer go time videos", "videos", "movies"},
            {"computer the movies", "videos", "movies"},
            {"computer open the games menu", "games", ""},
            {"hey computer take me to the music", "music", ""},
            {"computer take me to the vidios section", "videos", "movies"},      // one letter wrong on a longer word
        };
        for (const auto &h : heard) {
            const VoiceIntent v = parse(h[0]);
            QVERIFY2(v.ok, qPrintable(h[0]));
            QCOMPARE(v.action, QStringLiteral("goto"));
            QCOMPARE(v.args.value("tab").toString(), h[1]);
            QCOMPARE(v.args.value("category").toString(), h[2]);
        }
    }
    void aLostPlaceAsksWhereToInsteadOfGuessing()
    {
        for (const char *h : {"computer take [unk]", "computer show [unk]", "computer go"}) {
            const VoiceIntent v = parse(h);
            QVERIFY2(!v.ok, h);
            QVERIFY(v.heardWake);
            QVERIFY2(v.reply.startsWith("where to"), h);
        }
        QVERIFY(!parse("computer take me to narnia").ok);                                            // a place that does not exist is still said out loud
        QVERIFY(parse("computer take me to narnia").reply.contains("narnia"));
        QVERIFY(!parse("computer [unk]").ok);                                                          // nothing made out at all: not a command
    }
    void aPlaceWordInsideAnotherCommandIsNotATripThere()
    {
        for (const char *h : {"computer pause music", "computer search for movies", "computer launch games", "computer next song"}) {
            const VoiceIntent v = parse(h);
            QVERIFY2(v.action != QLatin1String("goto"), h);
        }
        QCOMPARE(parse("computer search for movies").action, QStringLiteral("search"));
        QCOMPARE(parse("computer show me the anime").args.value("category").toString(), QStringLiteral("anime"));   // "show" is a word for going, not the shows
    }
    void wakeWordSurvivesAStrayWordInFront()
    {
        QVERIFY(parse("[unk] computer take me to the movies").ok);
        QVERIFY(parse("okay computer open settings").ok);
        QVERIFY(!parse("take me to the movies").ok);                                                  // still needs the wake word
    }
    // "videos" with no sub-category selects the default one, movies; shows, cartoons and anime are chosen by name
    void videosWithNoSubCategoryIsMovies()
    {
        QCOMPARE(parse("computer videos").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse("computer take me to the videos").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse("computer movies").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse("computer shows").args.value("category").toString(), QStringLiteral("shows"));
        QCOMPARE(parse("computer take me to cartoons").args.value("category").toString(), QStringLiteral("cartoons"));
    }
    void otherWaysToSayCartoonsAndAnime()
    {
        QCOMPARE(parse("computer take me to japanese cartoons").args.value("category").toString(), QStringLiteral("anime"));
        QCOMPARE(parse("computer japanese animation").args.value("category").toString(), QStringLiteral("anime"));
        QCOMPARE(parse("computer take me to western animation").args.value("category").toString(), QStringLiteral("cartoons"));
        QCOMPARE(parse("computer western cartoons").args.value("category").toString(), QStringLiteral("cartoons"));
        QCOMPARE(parse("computer take me to cartoons").args.value("category").toString(), QStringLiteral("cartoons"));    // the short ones still work
        QCOMPARE(parse("computer take me to anime").args.value("category").toString(), QStringLiteral("anime"));
        QCOMPARE(parse("computer play japanese cartoons").args.value("category").toString(), QStringLiteral("anime"));   // the longer phrase wins over "cartoons"
        QVERIFY(vocabulary("computer").contains("japanese") && vocabulary("computer").contains("western"));
    }
    // the engine hears "anime" as "animation": plain "animation" asks, and the longer phrases are exact
    void animationAloneIsAskedAboutAndReadingIsNotAScreen()
    {
        VoiceIntent v = parse("computer take me to the animation");
        QCOMPARE(v.action, QStringLiteral("suggest"));
        QVERIFY(v.reply.contains("did you mean anime") && v.reply.contains("western animation"));
        QCOMPARE(parse("computer show me animation").action, QStringLiteral("suggest"));
        QCOMPARE(parse("computer take me to western animation").args.value("category").toString(), QStringLiteral("cartoons"));
        QCOMPARE(parse("computer take me to japanese animation").args.value("category").toString(), QStringLiteral("anime"));
        QVERIFY(parse("computer go to reading").action != QLatin1String("goto"));                       // "reading" is not a screen (it once turned "videos" into books)
        QCOMPARE(parse("computer continue reading").action, QStringLiteral("resume"));                   // the real reading commands still work
    }
    void movingAbout()
    {
        auto dir = [](const char *h, const QString &want, int times = 1) {
            const VoiceIntent v = parse(h);
            QVERIFY2(v.ok && v.action == QLatin1String("scroll"), h);
            QCOMPARE(v.args.value("dir").toString(), want);
            QCOMPARE(v.args.value("times").toInt(), times);
        };
        dir("computer up", "up"); dir("computer down", "down"); dir("computer left", "left"); dir("computer right", "right");
        dir("computer scroll down", "down"); dir("computer scroll up", "up");
        dir("computer move up", "up"); dir("computer move down", "down"); dir("computer go up", "up"); dir("computer go down", "down");
        dir("computer move left", "left"); dir("computer go right", "right");
        dir("computer scroll down two times", "down", 2); dir("computer scroll up 2x", "up", 2); dir("computer down five times", "down", 5);
        dir("computer move down 3 times", "down", 3); dir("computer scroll down twice", "down", 2);
        auto edge = [](const char *h, const QString &want) {
            const VoiceIntent v = parse(h);
            QVERIFY2(v.ok && v.action == QLatin1String("scroll"), h);
            QCOMPARE(v.args.value("edge").toString(), want);
        };
        edge("computer bottom", "bottom"); edge("computer top", "top"); edge("computer the top", "top");
        edge("computer go all the way to the bottom", "bottom"); edge("computer go all the way to the top", "top");
        edge("computer move to the top", "top"); edge("computer move to the bottom", "bottom");
        edge("computer scroll to the bottom", "bottom"); edge("computer scroll all the way down", "bottom"); edge("computer go all the way up", "top");
        QVERIFY(!parse("computer volume up").args.contains("dir"));                                   // not a scroll: that is the volume
        QCOMPARE(parse("computer volume up").action, QStringLiteral("playback"));
        QCOMPARE(parse("computer go back").action, QStringLiteral("playback"));                      // unchanged: back is the previous song
    }
    // "play ...": a place when nothing in particular was named, otherwise something to look up in the person's files
    void playingWhatWasNamed()
    {
        VoiceIntent v = parse("computer play music");
        QCOMPARE(v.action, QStringLiteral("goto"));                                                    // no song or artist said: the music tab
        QCOMPARE(v.args.value("tab").toString(), QStringLiteral("music"));
        QCOMPARE(parse("computer play some music").args.value("tab").toString(), QStringLiteral("music"));
        QCOMPARE(parse("computer play movies").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse("computer watch shows").args.value("category").toString(), QStringLiteral("shows"));
        v = parse("computer play linkin park");
        QCOMPARE(v.action, QStringLiteral("playmedia"));
        QCOMPARE(v.args.value("query").toString(), QStringLiteral("linkin park"));
        v = parse("computer play star wars episode 1");
        QCOMPARE(v.action, QStringLiteral("playmedia"));
        QCOMPARE(v.args.value("query").toString(), QStringLiteral("star wars episode 1"));
        QCOMPARE(parse("computer listen to hello by adele").args.value("query").toString(), QStringLiteral("hello by adele"));
        QCOMPARE(parse("computer play").action, QStringLiteral("playback"));                          // just "play" still resumes
        QCOMPARE(parse("computer pause").action, QStringLiteral("playback"));
    }
    void aMediaRequestIsTakenApart()
    {
        using namespace MediaMatch;
        Query q = parseQuery("star wars episode 1");
        QCOMPARE(q.words, QStringList({"star", "wars"}));
        QCOMPARE(q.episode, 1);
        q = parseQuery("Star Wars episode one");
        QCOMPARE(q.episode, 1);
        QCOMPARE(parseQuery("episode four a new hope").episode, 4);
        QCOMPARE(parseQuery("the office season 2 episode 3").season, 2);
        QCOMPARE(parseQuery("the office season 2 episode 3").episode, 3);
        QCOMPARE(parseQuery("the office s02e03").episode, 3);
        QCOMPARE(parseQuery("star wars episode iv").episode, 4);
        q = parseQuery("one direction");                                                                  // "one" in a name is not a number
        QCOMPARE(q.words, QStringList({"one", "direction"}));
        QCOMPARE(q.episode, 0);
        q = parseQuery("hello by Adele");
        QCOMPARE(q.words, QStringList({"hello"}));
        QCOMPARE(q.byWords, QStringList({"adele"}));
        QCOMPARE(fold("Beyoncé & Jay-Z's"), QStringLiteral("beyonce and jay zs"));
    }
    void namesAreMatchedLooselyButNotWildly()
    {
        using namespace MediaMatch;
        QVERIFY(score({"linkin", "park"}, "Linkin Park") > score({"linkin", "park"}, "Linkin Park Live In Texas"));   // closer wins
        QVERIFY(score({"star", "wars"}, "Star Wars Episode I The Phantom Menace") > 0);
        QVERIFY(score({"star", "wars"}, "Star Trek") == 0);                                                          // every word must be there
        QVERIFY(score({"movie"}, "Movies") > 0);                                                                     // a plural is forgiven
        QVERIFY(score({"hello"}, "Hello") > score({"hello"}, "Hello Goodbye"));
        QVERIFY(score({}, "anything") == 0);
        QVERIFY(episodeMatches("Star Wars Episode I The Phantom Menace", 0, 1));
        QVERIFY(episodeMatches("Star Wars Episode IV A New Hope", 0, 4));
        QVERIFY(!episodeMatches("Star Wars Episode IV A New Hope", 0, 1));
        QVERIFY(episodeMatches("The Office S02E03 Health Care", 2, 3));
        QVERIFY(!episodeMatches("The Office S02E03 Health Care", 3, 3));
        QVERIFY(episodeMatches("show 1x05", 0, 5));
        QVERIFY(episodeMatches("Show - E07", 0, 7));
        QVERIFY(episodeMatches("anything at all", 0, 0));                                                           // no episode asked: anything fits
        QVERIFY(!episodeMatches("anything at all", 0, 2));
    }
    void scrolling()
    {
        VoiceIntent v = parse("computer scroll down");
        QCOMPARE(v.args.value("dir").toString(), QStringLiteral("down"));
        QCOMPARE(v.args.value("times").toInt(), 1);
        v = parse("computer scroll up three times");
        QCOMPARE(v.args.value("dir").toString(), QStringLiteral("up"));
        QCOMPARE(v.args.value("times").toInt(), 3);
        v = parse("computer scroll down x2");
        QCOMPARE(v.args.value("times").toInt(), 2);
        v = parse("computer scroll down 500 times");
        QCOMPARE(v.args.value("times").toInt(), 20);                                      // a mishearing cannot scroll forever
        v = parse("computer scroll all the way to the bottom");
        QCOMPARE(v.args.value("edge").toString(), QStringLiteral("bottom"));
        v = parse("computer scroll to the top");
        QCOMPARE(v.args.value("edge").toString(), QStringLiteral("top"));
    }
    void searchKeepsOnlyTheSearchWords()
    {
        VoiceIntent v = parse("computer search for Star Wars the clone wars");
        QCOMPARE(v.action, QStringLiteral("search"));
        QCOMPARE(v.args.value("term").toString(), QStringLiteral("star wars the clone wars"));
        v = parse("computer look up daft punk");
        QCOMPARE(v.args.value("term").toString(), QStringLiteral("daft punk"));
    }
    void launchingAppsAndPlayback()
    {
        VoiceIntent v = parse("computer launch kick");
        QCOMPARE(v.action, QStringLiteral("launch"));
        QCOMPARE(v.args.value("app").toString(), QStringLiteral("kick"));
        QCOMPARE(parse("computer pause").args.value("what").toString(), QStringLiteral("pause"));
        QCOMPARE(parse("computer skip this song").args.value("what").toString(), QStringLiteral("next"));
        QCOMPARE(parse("computer go back").args.value("what").toString(), QStringLiteral("previous"));    // not "go to back"
        QCOMPARE(parse("computer what can I say").action, QStringLiteral("help"));
    }
    // the commands of the other categories: moving through a book, a podcast or an audiobook, confirming, closing
    void stepsSkipsAndClosing()
    {
        VoiceIntent v = parse("computer next chapter");
        QCOMPARE(v.action, QStringLiteral("step"));
        QCOMPARE(v.args.value("unit").toString(), QStringLiteral("chapter"));
        QCOMPARE(v.args.value("dir").toString(), QStringLiteral("next"));
        v = parse("computer next page");
        QCOMPARE(v.args.value("unit").toString(), QStringLiteral("page"));
        v = parse("computer skip forward 30 seconds");
        QCOMPARE(v.action, QStringLiteral("skip"));
        QCOMPARE(v.args.value("seconds").toInt(), 30);
        v = parse("computer close the book");
        QCOMPARE(v.action, QStringLiteral("close"));
        QCOMPARE(parse("computer yes").action, QStringLiteral("confirm"));
    }
    void readingResumingAndOpeningThingsOfTheirOwn()
    {
        VoiceIntent v = parse("computer read dune");
        QCOMPARE(v.action, QStringLiteral("read"));
        QCOMPARE(v.args.value("query").toString(), QStringLiteral("dune"));
        v = parse("computer continue listening");
        QCOMPARE(v.action, QStringLiteral("resume"));
        QCOMPARE(v.args.value("kind").toString(), QStringLiteral("listen"));
        v = parse("computer open dune");
        QCOMPARE(v.action, QStringLiteral("openitem"));
        QCOMPARE(v.args.value("query").toString(), QStringLiteral("dune"));
        v = parse("computer open the holiday album");                                                // an item first, the place if nothing has that name
        QCOMPARE(v.action, QStringLiteral("openitem"));
        QVERIFY(v.args.value("fallback").toBool());
        QCOMPARE(v.args.value("sub").toString(), QStringLiteral("albums"));
        // one misheard sound is not a title
        QVERIFY(!parse("computer open hey").ok);
        QVERIFY(!parse("computer open end me").ok);
        // the music views
        QCOMPARE(parse("computer go to artists").args.value("sub").toString(), QStringLiteral("artists"));
        QCOMPARE(parse("computer show me my albums").args.value("sub").toString(), QStringLiteral("albums"));
    }
    void whatCanISayFitsTheScreen()
    {
        QVERIFY(examplesFor("podcasts").join(" ").contains("next episode"));
        QVERIFY(examplesFor("ebooks").join(" ").contains("next page"));
        QVERIFY(examplesFor("games", "jarvis").first().startsWith("jarvis, "));
        QVERIFY(examplesFor("music").join(" ").contains("what can I say"));        // the everyday ones are always there
        // every example she gives is something she understands
        for (const char *tab : {"music", "videos", "podcasts", "audiobooks", "ebooks", "pictures", "games", "apps"})
            for (const QString &e : examplesFor(tab)) {
                if (e.contains("(")) continue;
                QVERIFY2(parse(e).ok, qPrintable(e));
            }
        QVERIFY(!examplesFor("podcasts").join(" ").contains("subscri"));
    }
    // the list on the settings page is the whole truth: every example in it is understood, and it names what the parser knows
    void theWholeListOfCommandsOnTheSettingsPageWorks()
    {
        const QVariantList cat = catalog("computer");
        QVERIFY(cat.size() >= 10);
        int n = 0;
        for (const QVariant &g : cat) {
            const QVariantList items = g.toMap().value("items").toList();
            QVERIFY(!items.isEmpty());
            for (const QVariant &i : items) {
                const QString ex = i.toMap().value("example").toString();
                QVERIFY(!i.toMap().value("say").toString().isEmpty() && !i.toMap().value("does").toString().isEmpty());
                if (ex.isEmpty()) continue;
                QVERIFY2(parse(ex).ok, qPrintable(ex));
                ++n;
            }
        }
        QVERIFY(n >= 30);
        QVERIFY(catalog("jarvis").first().toMap().value("items").toList().at(1).toMap().value("example").toString().startsWith("jarvis, "));
        QVERIFY(!QString(QJsonDocument::fromVariant(cat).toJson()).contains("subscri"));
    }
    // the person's own wording: a back-up for words the speech engine will not hear right
    void theirOwnWordingIsPutInBeforeTheSentenceIsUnderstood()
    {
        QList<Alias> a{{"animay", "anime", "videos"}, {"movie time", "take me to the movies", "going to a screen"}};
        QCOMPARE(parse(applyAliases("computer take me to the animay", a)).args.value("category").toString(), QStringLiteral("anime"));   // a misheard word
        QCOMPARE(parse(applyAliases("computer movie time", a)).args.value("category").toString(), QStringLiteral("movies"));                // a whole phrase
        QCOMPARE(applyAliases("computer pause", a), QStringLiteral("computer pause"));                                                      // nothing to change
        QCOMPARE(applyAliases("computer movie time now", a), QStringLiteral("computer take me to the movies now"));
        QVERIFY(vocabularyWith("computer", a).contains("animay") && vocabularyWith("computer", a).contains("movie"));                       // the engine is told to listen for them
        QVERIFY(!vocabulary("computer").contains("animay"));
    }
    // as many as they like for one command: each gives exactly the same answer as the original
    void severalWordingsCanMeanTheSameCommand()
    {
        QList<Alias> a;
        for (const char *w : {"movie time", "flicks", "film night", "cinema please", "show me films"}) a.append({w, "take me to the movies", "going to a screen"});
        const VoiceIntent base = parse("computer take me to the movies");
        QVERIFY(base.ok);
        for (const Alias &x : std::as_const(a)) {
            const VoiceIntent v = parse(applyAliases("computer " + x.from, a));
            QVERIFY2(v.ok, qPrintable(x.from));
            QCOMPARE(v.action, base.action);
            QCOMPARE(v.args, base.args);
            QCOMPARE(v.reply, base.reply);
        }
    }
    // the wake word is a target, not a word: renaming it does not break anything that points at it
    void wordingFollowsARenamedWakeWord()
    {
        const QString saved = targetWake("computer movie time", "computer");                  // what is stored when the person types the wake word
        QCOMPARE(saved, QStringLiteral("{wake} movie time"));
        QCOMPARE(targetWake("recompute it", "computer"), QStringLiteral("recompute it"));     // whole words only
        QList<Alias> a{{saved, "take me to the movies", "going to a screen"}};
        QCOMPARE(parse(applyAliases("computer computer movie time", a, "computer"), "computer").args.value("category").toString(), QStringLiteral("movies"));
        QCOMPARE(parse(applyAliases("notesy notesy movie time", a, "notesy"), "notesy").args.value("category").toString(), QStringLiteral("movies"));   // renamed: still works
        // a misheard wake word can be fixed too, and it follows the target
        QList<Alias> w{{"jarvus", "{wake}", "getting her attention"}};
        QVERIFY(parse(applyAliases("jarvus take me to the movies", w, "jarvis"), "jarvis").ok);
        QVERIFY(vocabularyWith("notesy", a).contains("notesy"));
    }
    void aCommandWordCanNotBeTheWakeWord()
    {
        QVERIFY(checkWake("computer").isEmpty());
        QVERIFY(checkWake("notesy").isEmpty());
        QVERIFY(checkWake("jarvis").isEmpty());
        QVERIFY(!checkWake("play").isEmpty());
        QVERIFY(!checkWake("next").isEmpty());
        QVERIFY(checkWake("music").isEmpty());                       // the name of a screen is fine
        QVERIFY(!checkWake("volume").isEmpty());
        QVERIFY(!checkWake("hey play").isEmpty());
        QVERIFY(checkWake("").isEmpty());
    }
    // close to a place but not sure: she asks, and does nothing until the person says yes
    void aCloseWordIsAskedAboutNotActedOn()
    {
        VoiceIntent v = parse("computer take me to the animay");
        QCOMPARE(v.action, QStringLiteral("suggest"));
        QVERIFY(v.reply.startsWith("did you mean anime"));
        QCOMPARE(parse(QStringLiteral("computer ") + v.suggest).args.value("category").toString(), QStringLiteral("anime"));   // yes runs a command she really has
        QCOMPARE(v.args.value("from").toString(), QStringLiteral("animay"));
        QCOMPARE(v.args.value("to").toString(), QStringLiteral("anime"));
        QCOMPARE(parse("computer animay").action, QStringLiteral("suggest"));                  // said on its own, too
        QCOMPARE(parse("computer take me to the anime").action, QStringLiteral("goto"));       // an exact word is never asked about
        QVERIFY(parse("computer take me to narnia").action != QLatin1String("suggest"));      // nothing close: not a guess
        QVERIFY(parse("computer pause").action != QLatin1String("suggest"));
        QCOMPARE(parse("computer remember that").action, QStringLiteral("remember"));
    }
    // the engine's other guesses: used only when the best one is no command, and only when they all say the same
    void anotherGuessIsUsedOnlyWhenItIsClear()
    {
        QCOMPARE(pickHeard("computer take me to the movies", {"computer take me to the shows"}), QStringLiteral("computer take me to the movies"));   // the best guess is a command: kept
        QCOMPARE(pickHeard("computer take [unk] movies", {"computer take me to shows"}), QStringLiteral("computer take [unk] movies"));           // already a command (the parser copes with a dropped word): kept
        QCOMPARE(pickHeard("computer take [unk]", {"computer take me to movies"}), QStringLiteral("computer take me to movies"));                // no command, one clear other guess
        QCOMPARE(pickHeard("computer [unk]", {"computer take me to movies", "computer take me to shows"}), QStringLiteral("computer [unk]"));   // two different commands: no guess is picked
        QCOMPARE(pickHeard("computer [unk]", {"computer [unk] me", "computer pause", "computer pause"}), QStringLiteral("computer pause"));      // the ones that are commands agree
        QCOMPARE(pickHeard("computer take me to animation", {"computer take me to anime"}), QStringLiteral("computer take me to anime"));        // a question is not a command: a clear guess wins
        QCOMPARE(pickHeard("hello there", {"computer pause"}), QStringLiteral("computer pause") /* the guess has the wake word */);
        QCOMPARE(pickHeard("computer [unk]", {}), QStringLiteral("computer [unk]"));
    }
    void ownWordingCanOnlyPointAtThingsThatExist()
    {
        QVERIFY(checkAlias("animay", "anime", "computer").isEmpty());                                      // a word (a name) is fine
        QVERIFY(checkAlias("movie time", "take me to the movies", "computer").isEmpty());                  // a real command is fine
        QVERIFY(!checkAlias("do the thing", "delete everything now please", "computer").isEmpty());        // a command she does not have is refused
        QVERIFY(!checkAlias("", "anime", "computer").isEmpty());
        QVERIFY(!checkAlias("anime", "anime", "computer").isEmpty());
        QVERIFY(!checkAlias("a b c d e f", "anime", "computer").isEmpty());
        // an alias is only ever text put in front of the parser: whatever it says, the result is one of her own commands
        QList<Alias> a{{"zap", "open settings", "x"}};
        QCOMPARE(parse(applyAliases("computer zap", a)).action, QStringLiteral("goto"));
    }
    void nonsenseIsSaidOutLoudNotGuessed()
    {
        const VoiceIntent v = parse("computer delete everything");
        QVERIFY(!v.ok);
        QVERIFY(v.heardWake);
        QVERIFY(v.reply.contains("did not understand"));
        QVERIFY(examples().size() >= 5);
    }
    // The AppImage (and every Debian-style build) puts libvosk in lib/<architecture>-linux-gnu: the loader must look there, not only in lib
    // (it did not, so voice commands never started from the released AppImage: "the speech engine library (libvosk) is not installed").
    void theEngineLibraryIsFoundWhereADistributionStyleBuildPutsIt()
    {
        QTemporaryDir root;
        QDir().mkpath(root.filePath("usr/bin"));
        QDir().mkpath(root.filePath("usr/lib/x86_64-linux-gnu"));
        const QStringList c = SpeechModel::libraryCandidates(root.filePath("usr/bin"));
        QVERIFY(c.contains(root.filePath("usr/lib/x86_64-linux-gnu/libvosk")));
        QVERIFY(c.indexOf(root.filePath("usr/lib/x86_64-linux-gnu/libvosk")) > c.indexOf(root.filePath("usr/bin/libvosk")));
        QVERIFY(c.contains(root.filePath("usr/lib/libvosk")));
        QCOMPARE(c.last(), QStringLiteral("vosk"));                                              // the system's own search is the last resort
        QVERIFY(c.contains("/app/lib/libvosk"));                                                  // the Flatpak
    }
    // The real speech engine, when it is given: HOPTUNES_SPEECH_MODEL=/path/to/model (and libvosk on LD_LIBRARY_PATH), with espeak-ng and sox installed to make
    // test speech. Synthetic speech is not a person: this shows the whole path works (sound in, command out), not how well it hears a real voice.
    void theRealEngineHearsCommandsFromSpeech()
    {
        const QString model = qEnvironmentVariable("HOPTUNES_SPEECH_MODEL");
        if (model.isEmpty()) QSKIP("set HOPTUNES_SPEECH_MODEL (and LD_LIBRARY_PATH for libvosk) to try the real speech engine");
        VoskEngine e;
        QString why;
        QVERIFY2(e.load(model, &why), qPrintable(why));
        QVERIFY(e.knowsWord("movies"));
        QVERIFY(!e.knowsWord("zzqxv"));
        e.setVocabulary(vocabulary());
        QTemporaryDir tmp;
        struct Case { const char *say, *action, *key, *value; };
        const Case cases[] = {
            {"computer take me to the movies", "goto", "category", "movies"}, {"computer open settings", "goto", "view", "settings"},
            {"computer scroll to the bottom", "scroll", "edge", "bottom"}, {"computer launch kick", "launch", "app", "kick"},
            {"computer pause", "playback", "what", "pause"}, {"computer next song", "playback", "what", "next"},
            {"computer search for star wars", "search", "term", "star wars"}};
        int right = 0, total = 0;
        for (const char *voice : {"en-us", "en-gb", "en-us+f3"})
        for (const Case &c : cases) {
            const QString raw = tmp.filePath("raw.wav"), wav = tmp.filePath("t.wav");
            QProcess::execute("espeak-ng", {"-v", voice, "-s", "160", "-w", raw, c.say});
            QProcess::execute("sox", {raw, "-r", "16000", "-c", "1", "-b", "16", wav, "pad", "0", "1.2"});     // the pause after the sentence ends it
            QFile f(wav);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray pcm = f.readAll().mid(44);
            QSignalSpy heard(&e, &SpeechEngine::heard);
            for (int i = 0; i < pcm.size(); i += 3200) e.feed(pcm.mid(i, 3200));
            const VoiceIntent v = heard.isEmpty() ? VoiceIntent() : parse(heard.last().first().toString());
            const bool ok = v.ok && v.action == c.action && v.args.value(c.key).toString() == c.value;
            qInfo().noquote() << (ok ? "heard right:" : "MISSED:") << c.say << "->" << (heard.isEmpty() ? QString("(nothing)") : heard.last().first().toString());
            right += ok; ++total;
            e.reset();
        }
        qInfo() << right << "of" << total << "synthetic commands came out right";
        QVERIFY2(right * 10 >= total * 7, qPrintable(QString("only %1 of %2 commands came out right").arg(right).arg(total)));
    }

    // the voice code never touches the network and never writes a recording
    void voiceCodeHasNoNetworkAndNoFileWriting()
    {
        const QStringList bad = {"QNetwork", "QTcpSocket", "QUdpSocket", "QSslSocket", "QHostAddress", "QUrl", "QSaveFile", "QTemporaryFile", "QTemporaryDir", "QStandardPaths",
                                 "QProcess", "QSettings", "WriteOnly", "Append", "ReadWrite", "filesink", "wavenc", "splitmuxsink", "QMediaRecorder", "QAudioSource"};
        QDirIterator it(QStringLiteral(HOPTUNES_SOURCE_DIR "/src/voice"), {"*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories);
        int seen = 0;
        while (it.hasNext()) {
            QFile f(it.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(f.readAll());
            for (const QString &w : bad) QVERIFY2(!text.contains(w), qPrintable(f.fileName() + " uses " + w));
            ++seen;
        }
        QVERIFY(seen >= 6);
    }
    void theVocabularyHasTheCommandWordsAndTheWakeWord()
    {
        const QStringList v = vocabulary("hey buddy");
        QVERIFY(v.contains("movies") && v.contains("scroll") && v.contains("computer") == false);
        QVERIFY(v.contains("hey") && v.contains("buddy") && v.contains("two"));
        QVERIFY(vocabulary().contains("computer"));
    }
};

QTEST_GUILESS_MAIN(TestVoice)
#include "test_voice.moc"
