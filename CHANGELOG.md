# Changelog

All notable changes to Hop-tunes. Versions follow [Semantic Versioning](https://semver.org).

## [Unreleased]

## [1.19.0] - 2027-01-02: The News App and Recomp Launcher Quality of Life Update

### Added
- **"add to Steam" for each installed recomp.** A recomp's page has its own *add to Steam* button (beside *play*): it adds that one game to Steam as its own non-Steam game, named after the recomp, and Steam starts it through `hop-tunes --play-recomp <folder> <id>`, a new command-line mode that starts the recomp the way the play button does, with no Hop-tunes window, and stays until the game ends (so Steam counts the game as running, and gets its exit code). It is a separate thing from *settings > games > steam*, which adds Hop-tunes itself, and the two never replace each other. It asks nothing of Steam except its shortcuts file: never while Steam runs, a copy of the file as it was is kept first, a Flatpak build says it cannot reach Steam, and only an installed recomp for this computer can be added.
- **A game you already added to Steam from RecompLauncher is pointed at Hop-tunes, not added twice.** If Steam has an entry RecompLauncher made for that game (it carries RecompLauncher's tag and the game's name, or `--play <id>`), *add to Steam* points that entry at Hop-tunes (the note under the button says so) and changes only where it starts and how; its Steam id, so its pictures, controller settings, collections and play time, stays. Shortcuts of your own, or anything without RecompLauncher's tag, are never touched. If nothing is found, a new entry is added and the page reminds you to remove an old shortcut by hand.
- Tried with test files and a fake game only: not with a real Steam or a real game.
- **News** (shows Lunduke news), a new app in the apps lineup (beside Kick, DeviantArt and the Internet Archive) for [news.lunduke.com](https://news.lunduke.com). It reads the site's public RSS feed and its article pages through the gateway (that one host, off until you allow it, asks first, no cookies, no account, no pictures). Your own lists live in your profile and are never sent anywhere: **save for later** (bookmarks), **favourites**, **read / unread** (opening a story counts as read; *mark all read*), and **hidden categories** (a story with any hidden category is left out of *all* and *unread*; saved and favourite stories always show, without the internet).
- **Optional read-aloud** (new `core/Speech`): an opened Lunduke story can be spoken through a speech program already installed on the computer, picked from a fixed list (espeak-ng, espeak; `say` on macOS; Windows' own speech through PowerShell). Off until turned on in the app, no voice is shipped, the text goes to the program's standard input (no shell, no command line, nothing sent anywhere), and it is unavailable in a Flatpak sandbox. The macOS and Windows engines are written but not tried on those systems; the Linux path is tested with a stand-in program.

## [1.18.0] - 2026-12-23: The Recomp Launcher Update: FREE DA GAMES!

> "FREEEEEDOOOOOMMMM!!!!!" (William Wallace)

### Changed
- **Hop-tunes now uses the REE Open Source License 2.0** (`LicenseRef-REE-2.0`) instead of GPL-3.0-or-later: the `LICENSE` file, every source file's SPDX line, the About text, the man page and the Debian, AUR and AppStream package details. Code already released under GPL-3.0 stays available under it. Third-party parts (Qt, GStreamer, mpv, TagLib, Vosk and others) keep their own licences, see `THIRD_PARTY_NOTICES.md`.

### Added
- **Bring your RecompLauncher saves over.** A recomp Hop-tunes installed itself keeps its saves in a folder of its own; RecompLauncher keeps a game's saves in a `recompdata` folder inside the game's folder. If RecompLauncher has that game on this computer (Hop-tunes finds its `library.json` the usual places), the recomp's page has **bring my RecompLauncher saves**: it copies RecompLauncher's save files (not caches, logs, screenshots or mods) into Hop-tunes' folder for the game. It never overwrites a file that is as new or newer, first makes a copy of what is there now (undo it with *restore a copy*), and never changes or deletes anything of RecompLauncher's. A recomp Hop-tunes found *in* RecompLauncher's folder (*use my RecompLauncher install*) already uses those very saves, and the page says so. Tried with test files only, not with a real game.
- **Recomps: a favorite star and two ratings.** Every recomp page has a **☆ favorite** button (filled **★** once chosen) and a rating chip for **1–5 stars and a 1–10 score**, both kept offline in the profile (the same rating the page's review box uses, so they always agree; rating a recomp never wipes a review you wrote). Favorites and ratings show on the covers, and "my recomps" has a **favorites** filter that also works in the bookshelf and menu views. (The rating chip no longer clears a written review's text or recommendation when you change the stars.)
- **Your recomps have a library and an installed shelf, each as covers, a bookshelf or the menu.** Under *my recomps*: *library* holds every recomp you added from the list (*add to library* installs nothing), installed or not, and *installed* shows the ones that are on this computer (installing one does not take it out of the library). Each can be shown as *covers*, as a *bookshelf* (spines on planks, some leaning out) or as the *menu*: the same pages of glass tiles as the games menu with everything it has (arrange by dragging, folders, your own picture behind it and how much it is dimmed, tile size, *scheme save*), kept apart from the games' own arrangement and look. A search box narrows all three.
- **Your own picture for a recomp.** On a recomp's page, *use my own picture…* puts a picture of yours in place of the cover (a resized copy kept in your profile) and *back to the original picture* undoes it.
- **Block what you do not want to see.** On a recomp's page, *block…* offers to block that game, its developer (all their recomps), its series (all of it) or one of its tags; developers, series and tags ask first and say how many recomps they hide ("including any you might like"). Blocked recomps leave the lists and your library view but are kept, recomps you installed are never hidden, and every block is listed in settings > games > recomps where one press undoes it. Hop-tunes has no filters of its own (no "hide AI" or the like): what you see is up to you.
- **Recomps RecompLauncher already installed are used where they are.** Next to *install* a recomp's page has *use my RecompLauncher install*, and *my recomps* has *find my RecompLauncher recomps*: Hop-tunes looks for RecompLauncher's `library.json` in its usual places (normal, Flatpak, macOS, Windows), or you choose the file, and takes the installed recomps the list knows about as installed, in their own folders: nothing is copied or downloaded again, so no duplicates. They get *play*, the saves section (using RecompLauncher's own `recompdata` folder, so the saves are the same ones), and update checks like any other. Only the list of what it installed is read; its settings, accounts and play history are never looked at, kept or sent anywhere. Hop-tunes never deletes those folders: *uninstall* on one of them only forgets it. The same search is in settings > games, right under the built-in emulators, in a new *recomps* section that also has the recomps internet switch, a count (installed, on your list, with an update), *check for updates*, *open install folder* and *choose library.json…* for a library kept somewhere unusual.
- **Recomps: Hop-tunes knows where the saves are.** Each recomp gets a data folder of its own that stays when you update or uninstall, handed to the program as `RECOMPLAUNCHER_DATA` (and `RECOMPLAUNCHER=1`, the way RecompLauncher does, so recomps already written for it keep their saves in one place and do not update themselves). If the recomp's release has a `recomplauncher.json`, Hop-tunes also starts it the way its developer says (program and arguments, with `{data}` and `{install}` filled in) and reads which folders its saves are in; nothing is guessed, so a recomp that does not say shows "does not say where it saves". An installed recomp's page has a *saves* section: where they are, *open saves folder*, *back up saves now* (a zip kept on this computer, the newest ten, no game files or caches) and *restore a copy…*. Hop-tunes copies the saves automatically before an update or uninstall deletes the folder they were in, and a restore keeps what was there before as a copy. *delete saves and copies* removes the data folder of a recomp that is no longer installed. Everything stays local: no cloud, no account, nothing is uploaded. Saves of an AppImage recomp can only be found when the developer tells Hop-tunes (the file inside an AppImage is not read).
- **Recomps can be installed and updated from Hop-tunes.** A recomp's page has *install*: Hop-tunes asks GitHub (the developer's own project) for the newest release, downloads the file for your system (a `.zip` or `.AppImage`), checks it against the checksum from the list or from GitHub, and unpacks it into a folder of its own in Hop-tunes' data folder (never in your profile or an export). If nobody published a checksum it asks before installing and says afterwards that it could not check. Installed recomps show *installed* on their card; *check for an update* (and opening an installed recomp) asks the developer's project for a newer release, and *update* installs it, removing the old version only once the new one is in place. *uninstall* deletes the files and keeps your list, review and replies. Needs the recomps permission (settings > apps); a guest session installs nothing. *install* is a big button at the top of the page and opens a list of the files in the newest release (AppImage, a Windows zip and so on, the one for this computer first and marked) so you pick which build; an update brings the same kind of build again. Once installed, a big *play* button starts the recomp through the same launcher as the other programs (no shell, a clean environment, detached): the recomp builds itself from your own copy of the game the first time, in its own window, and Hop-tunes never reads or copies that file. A Windows build is kept but cannot be started on Linux. Files it cannot unpack (7z, installers) or bigger than 700 MB are left to the developer's page.
- **Recomps, a fourth way to look at your games** (desktop). A recomp is a native PC version of a console game that its developers made from the original game (you bring your own copy). Games has a new *recomps* view next to covers, bookshelf and menu: browse the list that the RecompLauncher project publishes (search, narrow by console, sort, show only what runs on this computer), read up on each one (what it needs, features, tags, licence, about the original game, credits) and put the ones you want on *my recomps*. Your list is local to your profile (it travels with a profile export) and needs no account. Nothing is installed or started by adding it: a recomp on your list says so, and the developer's page opens only when you press its button. It is off until you allow it (settings > apps > recomps): then it contacts recomplauncher.com for the list (one file, about 5 MB, fetched only when you press the button, and kept on this computer so it works offline afterwards) and recompstore.com for covers, and nothing else. No account calls, no sign-in, no cookies. Recomps work with or without a games folder, and each recomp page has the same *offline review* (score, stars, recommend, text) and *offline replies* as other items: yours alone, kept in the profile, never posted. Not made or endorsed by RecompLauncher.
- **Quickplay has tabs for more than music**: music, videos, audiobooks, books, podcasts and, when the networked apps are on, Kick, DeviantArt and the Internet Archive. Each tab has its own *pinned* row and its own *history*, kept apart (a pinned movie never shows among the songs). Videos, audiobooks, books and podcasts remember what you opened or finished last, with progress and a DONE mark; Kick keeps the *streams* you watched in its history and pins *channels*; DeviantArt keeps the works you opened (pins are artists); the Internet Archive keeps the items you opened. Those recents stay in your profile and are sent nowhere. **Quick-view:** click a video in its history to watch it right there in Quickplay, without being taken to the Videos tab (closing the player returns you to Quickplay). Pictures are left out on purpose.
- **Info boxes for artists and albums**, like a movie's: an artist has a biography, year (formed or first active), band members and genres; an album has a release date, label, genres and an overview. They are collapsed under *about the artist* and *about the album* (the summary shows when closed). Typed by hand and kept in the profile (so they export with it); nothing is looked up or sent anywhere.
- **Genres, typed per song.** Next to each song in an album there is a genre box: type any genre, or several with commas, and it is saved when you leave the box. Genres are never read from the files any more (new ones appear all the time, and bands branch out), so a song's genre is only what you wrote. The **GENRES tab**, which was a greyed placeholder, now lists every genre you used with its song count; click one to see its songs and play them, and search finds songs by genre too.
- **Ratings for artists, albums and songs**: 1 to 5 stars and/or a score out of 10 (rate chip on each song, and in the artist and album boxes), yours alone and offline. Click the same star or number again to clear it.
- **Quickplay**: new *last played* (the songs you played most recently) and *play activity* (the songs you play most, with how many times: a play counts when you hear half of a song). A *customise* button lets each person hide *pinned*, *history*, *new*, *last played* or *play activity*; turning play activity off also stops counting new plays (what was counted stays, hidden). Kept per profile.
- **Drag a song onto an artist.** In an album's song list, drag a song (not by the ≡ handle, which still reorders) onto an artist in the list on the left to put just that song under that artist, to fix a scan that got it wrong. It keeps its album's title there (joining the artist's album of that name if there is one), a note offers *undo*, and the artist's *split back* list shows moved songs too. Kept in the profile's settings; a guest cannot do it. Desktop only (phones have no drag).

### Fixed
- **Recomps: unpacking is safer and lighter.** A downloaded zip is now unpacked in small pieces straight to disk instead of holding each file in memory, so a very large file can no longer run the computer out of memory or crash Hop-tunes (a single file over 2 GB used to turn into a negative size). Empty files packed inside a zip no longer count as "damaged", and a half-finished or corrupted zip is reported plainly. Switching profiles while a recomp unpacks no longer adds it to the other profile. Looking for RecompLauncher's own library no longer stalls on a game folder with a huge number of files.
- **Smoother screens.** Fixed four "binding loops" (parts of the screen recalculating themselves over and over): the Now Playing stage and phone visualizer switch, the Kick search headers, and a phone turned sideways in Kick, where the full-window theatre could flicker on and off near the edge of landscape. A huge photo used as a background is now shrunk while it loads instead of held at full size, and the games shelf draws only the planks you can see instead of one per row of the whole library.
- **Videos in `.mpg` (and many other older formats) were not found.** The list of film file endings was short. Added `.mpg`, `.mpeg`, `.mpe`, `.m2v`, `.m1v`, `.vob`, `.mts`, `.m2t`, `.3gp`, `.3g2`, `.flv`, `.f4v`, `.ogv`, `.ogm`, `.divx`, `.qt`, `.rm`, `.rmvb`, `.mxf`, `.dv`, `.wtv` and `.dvr-ms`. The AppImage and Windows builds also carry the parts that read these files' length and size. A film whose details cannot be read on a system is still listed and plays.

## [1.17.2] - 2026-12-05: Small quality-of-life update

### Added
- **Play time card under a game's cover.** A small card right under the cover art shows how long you have played in total, when you first played it and, only if it was today or yesterday, "played today" / "played yesterday" (older plays are not listed, to keep it short). *mark as beaten* puts a crown on the card and on the game's cover on the shelf, and the card then shows when it was beaten and how long it took (play time and days since the first start); you can take the crown off again. Kept on this computer only, like the rest of the game activity. Play time is only known for games Hop-tunes starts and watches itself: Steam and other programs keep their own time.
- **Text colours that react to the music** (desktop). *settings > music > text colours*: with "react to the music" on (off by default), rainbow, fire and blue fire text all move the same way: faster and toward their bright end as the music gets louder, calm again when it stops. It rises fast and falls slowly so nothing flashes more than about once a second, it stands still with *reduce motion*, and the text only ever gets lighter on a dark background and darker on a light one, so it stays readable. It uses the same sound tap as the visualizer (needs *visualizer & games* on) and is not on the phone. *Tried here with simulated sound levels and a test song; not tried on real music and real hardware yet.*
- **Folders inside folders, as deep as you like.** Inside an open folder, *new subfolder* makes a folder in it; drag a folder onto another folder to file it there, or drag it onto the back button to move it up one level. The back button now goes up one level and shows the name of the folder above. Deleting a folder inside another hands its contents to the one around it. Loops are impossible (a folder cannot go into itself or below itself), and an old or damaged layout file is repaired when it loads. Works on the apps page and in the games menu (a folder tile says "3 games, 2 folders").
- **The health lights are buttons.** A click on the Internet Archive, Kick or DeviantArt light opens that app, the same as its tile (no click or hover look, only the tooltip it already had).
- **Copy or move media to another profile, without a second copy on disk.** Songs, albums, artists, videos (with their subtitles), ebooks, and whole picture albums, audiobooks and podcast shows can be handed to another profile (one without a PIN), like games. *Copy* makes a hard link (a second name for the same file: no extra space, and it survives if the original is deleted); *move* renames the file into the other profile's own `received` folder, which their library picks up. Two drives, or a file system that cannot link, ask before making a real copy (a move then removes the original only after checking the copy). Nothing is ever overwritten, and sending the same thing twice does not duplicate it. Offline reviews and replies go along. Find it in the song, album and artist menus, on a movie's page, on an ebook row (*share*) and in an open picture album, audiobook or podcast. Not on the phone.
- **Offline reviews and replies beyond games.** Videos (every shelf except "other videos"), ebooks and audiobooks get the same optional offline review as games (score, stars, recommended mark, unlimited text); ebooks, audiobooks, pictures and podcasts get offline replies. Videos keep their own comments. Ebook, audiobook and podcast rows have a *notes* button; the picture viewer has *replies*; the movie page has the review. Music has neither. All of it stays in the profile (exported with it); nothing is sent anywhere.

### Changed
- The health lights now also show inside folders, not only on the apps home.
- The games menu now always shows its empty tiles (as the apps page does), so a game moved into a folder leaves an empty tile where it was.

## [1.17.1] - 2026-12-05: Better voice commands with navigation fixes

### Added
- **Voice commands that move around and play.** Say your wake word and: *up, down, left, right, scroll down two times, to the top, to the bottom, go all the way down*; *take me to the movies / music / shows / games ...* (*videos* alone means movies; music also goes to *artists, albums, songs, playlists*); *play star wars episode 1* (starts it), *play linkin park* (the first song of the first album), *play music* (opens the music tab); *next / previous chapter, page, episode, picture*, *skip forward 30 seconds*, *continue listening*, *continue reading*, *close the book*, *open the holiday album*, *read dune*. It only ever looks in your own files: nothing is looked up online. Saved podcasts, audiobooks, books, picture albums and games are found by name. **A game is never started by a guess:** *play <game>* asks, and only a spoken *yes* within 15 seconds starts it. *What can I say* now lists what fits the screen you are on.
- Small words the speech engine drops or garbles ("take me two the movies") no longer stop a command from working.
- **Every command in a foldable list.** *settings > voice commands > show every command she understands*: grouped, with counts, expand all / collapse all and a find box, written with your own wake word.
- **Your own wordings, per profile.** Add as many wordings as you like to any command (for example three more ways to say *take me to the movies*). They only rewrite what was heard before it is understood, can only point at commands that exist, and never carry over to another profile. A wake word can be renamed (default *computer*); a word that is already a command word is refused, and your wordings follow the new wake word.
- **"Did you mean anime?"** When a screen name is heard almost right, a message asks and only a spoken *yes* acts; say *remember that* and it will not ask again. *Japanese cartoons* also means anime and *western animation* also means cartoons; *animation* alone asks which.
- **Better guesses.** The engine's next-best guesses are used when its first guess is no command, only if every command-making guess agrees.
- **Fire and blue fire text colours.** Two more moving styles after *rainbow* in *settings > appearance > colours*: *fire* flickers from red through orange to amber, *blue fire* from deep blue to an almost white cyan, each item a little out of step with its neighbour so the flames seem to run along a row. They follow the same safety rule as the rainbow (refused on a background where they would not show), and stand still with *reduce motion*.
- **Scheme save** (apps page and games menu, next to *new folder*; not shown to a guest). Press it when your folders and places are the way you want them: Hop-tunes keeps that arrangement in your profile (per profile, separately for apps and games) and brings it back whenever the profile opens, even after quitting. Changes made after saving are not what comes back until you press it again.

### Fixed
- **Apps and games could forget where you put them.** Opening a profile checked its saved arrangement against the previous profile's list of games (or against a games scan that was still running) and then saved the trimmed result. The arrangement is now loaded untouched, compared only once the page reports what exists, and the games menu waits for its scan to finish.

### Not tried yet
- A real microphone and real voices: all of this was tried with synthetic voices (85% of a 275-phrase battery understood) and with typed phrases. Playback speed has no voice command because the player has no speed control.

## [1.17.0] - 2026-12-04: Better gaming! Quality of life improvements and bug fixes

### Added
- **Built-in emulators (libretro cores), no RetroArch needed.** Hop-tunes can load the same emulator "cores" RetroArch uses and play roms itself. *Settings > games > built-in emulators* lists cores per system with their licence, the BIOS files they want, and whether they need the graphics card; each core is a separate download from libretro's build server (`buildbot.libretro.com` only, through the gateway, only after you allow it and press install; nothing is shipped). A rom with no emulator program chosen plays in an installed core; an emulator program you chose always comes first. Each game runs in a helper process, so a core that crashes or hangs closes only its game (the window says so; the music and library carry on). Keys: arrows, X Z S A, Q W, Enter, Shift; a controller works; Escape opens a menu with save/load state and restart; batteries saves and states live in Hop-tunes' own data folder. BIOS files are yours to supply (there is a folder for them). *Not yet:* cores that draw with the graphics card (Nintendo 64, 3DS, PSP, GameCube/Wii, Dreamcast, Saturn), trigger buttons (L2/R2), Android. *Tried with a small test core and libretro's 2048 core; real games on real hardware are not tried yet.*
- **Copy a game to another profile.** Next to "move to another profile" on a game's page: the game appears on the other profile's shelf too and stays on yours. Nothing of the game is copied: no second copy of the rom, the executable or the Steam install is made anywhere; both profiles point at the same file. Only the shelf entry (title, notes, system) and its cover pictures are copied, and for a program you added yourself, the other profile gets the same program path to start (stored in that profile's device-local launch file, never exported). A profile with a PIN is refused, and so is one that already has the game. Their play history starts empty. Moving a program you added yourself now also takes its program path along (it used to arrive without one). Tried here: copy and move between profiles, including that no rom or program file appears in the other profile's folder. Not tried: a real Steam library.
- **Notesy chat tools.** Every message can be deleted or edited (yours with "save and send again", which drops what came after, or "save only"); her last answer has "answer again". **reset** (it asks first) wipes the whole chat and what she remembers of it, the saved chat included, and stops her engine so nothing stays in memory. Slash commands in the box do the same: `/reset`, `/new`, `/delete` (the last message), `/retry`, `/help`; a line that starts with a space is chat even if a slash follows. Tried here: all of it, with a fake engine.
- **Microphone button.** A mic always sits beside the status box (and in the Notesy chat): grey with a slash when voice commands are off (a click turns them on), a ring that flickers with the sound when it listens, a slash when muted, amber with the plain reason (hover for it) when it cannot listen. In the Notesy chat the mic is for talking to her: what you say is added to her box, any words (not only commands), and nothing is recorded. Tried here: the buttons and the reason shown when no speech model is installed. Not tried: a real microphone and the real speech engine, so whether your voice commands start working depends on the speech model and library being installed (the mic button now tells you which is missing).
- **Health lights above the apps grid.** Three small lights, in the order Internet Archive, Kick, DeviantArt, show on the apps screen only, before an app is chosen: green (up), yellow (slow or partly down), red (looks down; only after three failed checks in a row), grey (not checked). Each light is one tiny question to that app's own public site (nothing of yours is sent), asked about once a minute while the apps screen is open, and more often while something looks wrong. An app you have not allowed to use the internet is never asked: its light stays grey and says so. Tried here: the rules, the gateway permission and the screen, against a fake server. Not tried: the real sites.
- **Tile size for the apps page and the games menu.** In *custom themes* (top right) a new **tile size** row offers 1x, 2x and 3x. Bigger tiles mean fewer on a page, laid out so the grid still looks even: on a computer 5x3 (15) at 1x, 4x2 (8) at 2x and 4x1 (4) at 3x; on a phone 3x3 (9), 2x2 (4) and 1x1. Each page keeps its own size, it is remembered per profile, and going back to 1x returns the normal grid (nothing is moved: every app and game keeps its spot, a bigger size just shows fewer spots per page).
- **Your own colours for the text, and your own background.** *settings > appearance > colours* lets you pick a colour for the text in each of six parts of the window: the section names (collection, now playing, ...), the tabs under them, the small tabs (artists, albums, ...), the artist list, the albums and songs next to it, and the player bar. Pick from a palette, any colour you like, or a **moving rainbow** (a stripe that runs along the tabs, down the lists and across the section names). "theme" goes back to the normal colours, and one button resets everything. *background* sets what is behind the whole window: the normal dark, a plain colour, a gradient, or a picture of your own (with a dim slider). The apps page and the games menu keep their own pictures and are drawn on top, so those settings always win. On a phone the colours apply to the main lists and player bar; the phone's tab pills keep the theme's colours for now. With *reduce motion* the rainbow stands still. **A safety rule keeps everything readable:** a text colour that is (nearly) the same as what is behind it, or a background that would swallow some text, is refused with a plain explanation, and such swatches are greyed out. Changing the theme, the dimming or removing a picture puts back any colour that would no longer show.
- **Big picture mode, and moving around with a controller.** *settings > games > big picture* (or "open in it" to start there): fullscreen with a home screen of big tiles (games you played lately, games, music, videos, apps, settings, leave), type a little bigger and a ring around what is selected. With a controller the d-pad or stick moves to the nearest control (and scrolls when there is none), A presses, B steps back, LB and RB switch the main page, start comes back to the home screen. Controller navigation also works in the normal window (settings > games > controller: on by default, only while Hop-tunes is the window you are using and never while a game inside Hop-tunes has the controller). *Tried here with simulated controller presses and screenshots; a real controller, a TV and a Steam Deck's Gaming Mode are not tried yet.*
- **Right click on text fields.** Every text box (including the search boxes of kick, internet archive and deviantart) has cut, copy, paste, select all and clear on a right click or a long press; password and PIN boxes cannot be cut or copied.
- **An on-screen keyboard that never fights another one.** On a Steam Deck KDE's keyboard and Steam's could both pop up. *settings > games > keyboard* picks whose keyboard is used: *automatic* (Hop-tunes' own on a Steam Deck or with a controller connected, the system's otherwise), *hop-tunes' own* or *the system's*. With Hop-tunes' own, text fields no longer ask the system for a keyboard, so nothing else pops up; ours is made for a controller (d-pad, A types, X deletes, Y space, LB and RB move the cursor, start sends, B closes) and touch, shows what you are typing above the keys, and opens when you tap a field with a finger or press A on it. A keyboard you type on always works. Input methods for Japanese or Chinese need *the system's*. *The Steam Deck itself is not tried yet.*
- **Game activity on a game's page.** Under *play*, a game shows how many times you started it from Hop-tunes and when you last did ("started 3 times, last yesterday"), with *forget this*. It is kept on this computer only (never in a settings export or an ejected profile), a guest keeps nothing, and removing a hand-added game forgets it. Play time shows only for games Hop-tunes runs and watches itself; Steam and other programs are started and left alone, so their time is not known.
- **Arrange the games menu like the apps page.** In the games *menu* view you can drag a game to any spot, across pages, onto another game to swap, or onto a folder to file it there (a mouse drags at once; on a touch screen press and hold, then drag; *done* ends it). *new folder*, a right click (*put in a new folder*, *move to a folder…*, *take out of its folder*) and *rename folder* make and keep folders; holding a tile near the edge turns the page. The arrangement is kept in your profile (phone and wide layouts apart; a guest keeps nothing), a game that goes away leaves it by itself, and while the search or a system chip narrows the shelf the menu shows just the matches and cannot be rearranged. *Tried here with simulated drags and screenshots; a real touch screen is not tried yet.*
- **Custom themes for the games menu.** A *custom themes* button on the games menu puts one of your own pictures behind it, with a dim slider; the glass and labels follow how bright it is. It uses the same pictures as the apps tab (a resized copy in your profile, up to 12), but each page picks its own, and removing a picture removes it from both.
- **Add to Steam** (settings > games > steam). Puts Hop-tunes in your Steam library as a non-Steam game, so it also starts from Gaming Mode on a Steam Deck. It asks first and says exactly what it changes: one entry added to Steam's own shortcuts file for each Steam account on this computer, the other entries untouched, and a copy of the file as it was kept next to it. It refuses while Steam is running (Steam rewrites that file when it closes) and inside Flatpak (which cannot reach Steam's folders). *Tried here against sample Steam files; a real Steam and Steam Deck are not tried yet.*
- **Update from inside Hop-tunes (off until you allow it).** *settings > updates*: after you allow update checks, *check for updates* looks at Hop-tunes' own GitHub releases (only when you press it, never by itself; only github.com, through the gateway) and tells you if a newer final release exists with its notes. On the AppImage, *download and install* fetches the file, checks it against the release's `SHA256SUMS`, keeps your current version and replaces the running AppImage; restart to use it, and *go back to the previous version* puts the kept one back. Flatpak, packages, Windows and phones are only told there is a newer version and where to get it; they are never replaced from here. *Tried here with a pretend release server and fake files; a real GitHub release download and replacing a real running AppImage are not tried yet.*

### Fixed
- **A sporadic crash in the music player's tests, and possibly in the player itself.** On older GStreamer (1.20) a message that nobody reads could be the last holder of one of playbin's inner parts and release it at the wrong moment ("gst_object_unref ... ref_count > 0"). Messages the player does not read are now dropped as they arrive.
- **Notesy wrote pages of blank space after a reply.** Some models never send their end-of-reply mark and kept streaming blank lines, so her bubble grew taller and taller. Replies are tidied as they arrive (no blank start, one blank line at most), she stops when only blank space comes, the request carries stop markers for common chat formats, and chats already saved this way show cleaned text. Her first hello no longer uses an emoji that shows as an empty box on systems without an emoji font.
- **Dragging a program onto the apps page or the games shelf** said "that file is not there" with no name on some desktops. The file is now read from whatever the file manager hands over (addresses, text, `file://host/path`, plain paths), and an empty drop says so plainly.
- **The "blur the names and pictures of hidden profiles" switch** in settings did nothing; it works now.
- Quieter logs: a settings call that needs Qt 6.5 no longer errors on Qt 6.4, and apps tiles that are not programs no longer log a warning.
- **Dragging inside a folder.** In an app folder (and a games-menu folder) an app dragged to a spot would slide back to the next place in line, because a folder was only an ordered list. Each app in a folder now has its own spot, like the main grid: drop it on a free spot and it stays there, drop it on another app and they swap, and the spots are remembered in your profile. Folders saved before this open in the same order as before. Tried here: the layout rules (including loading older and damaged saves) and a drag inside a games-menu folder in the UI test. Not tried: dragging with a real mouse or touch on a phone.
- **Big game drives no longer make Hop-tunes freeze.** After every scan the folder watcher used to list every folder on the drive on the interface thread, including all of a Steam game's own files, which on a large USB drive (a hundred Steam games, thousands of roms) made the window stop answering and could use up the system's file-watch limit. It now lists folders in the background, watches game folders only a couple of levels down, never looks inside Steam's own game folders, and stops at a sensible total. The game scan itself makes fewer calls to the disk (no per-file readable check or sorting), reads a Steam-only folder just near its top, runs at low priority behind the window, and says "looking… N found so far" while it walks a slow drive instead of showing nothing.
- Switching sections is quicker: the slide-and-fade between the main sections is 120 ms (was 180) and no longer starts from a blank page.
- Deferred calls in the interface (focusing an app when it opens, scrolling the chat to the end, restoring the ebook position, ...) are now tied to the screen that asks for them, so none can arrive after that screen has gone (this was the likely cause of a rare crash).
- The microphone start code frees what GStreamer hands back and checks it got its sound input.
- A sporadic crash seen in CI (in different UI tests, once in the Cover Pinball test). Most of those crashes came right after the log line "Qt.callLater: first argument not a function or signal" from the settings page, which scheduled a deferred call on the page's layout that could run after the page was gone. It now uses a timer owned by the layout. Tried here: the settings page and the full UI run. The crash never showed up on this machine, so this is the most likely cause, not a proven one; if CI shows it again, the next step is a backtrace in the CI job.
- DeviantArt: the app now introduces itself with an honest, descriptive name (`Mozilla/5.0 (compatible; Hop-tunes/<version>; +project address)`) instead of a bare `Mozilla/5.0`, which DeviantArt's CDN bot filter can answer with a 403. It also states what it accepts (RSS) and a language; compression is still negotiated by Qt. If DeviantArt does answer 403 or 429, the app says so plainly and does not retry on its own. Tried here: the headers and the message, against a fake server. Not tried: the real DeviantArt servers, so whether the old 403 is gone for good is for you to see over time.
- **Controllers other than an Xbox 360 pad on Linux.** Hop-tunes assumed every pad numbers its buttons like an Xbox 360 pad. On a DualShock 4, DualSense or Switch Pro pad that made the triggers act as back and start (and the real back and start do nothing); on the Bluetooth Xbox Wireless Controller, X acted as a shoulder button. The layouts of those pads (and the 8BitDo Pro 3) now come from RetroArch's controller profiles (MIT); other pads are still treated as an Xbox 360 pad. *Tried with tests of the layouts, not with the real pads.*
- **More game file types are recognised** where libretro's core data lists them for one system only: SNES `.swc` `.fig`, Game Boy `.dmg`, Game Boy Color `.cgb`, GBA `.agb`, Lynx `.lyx`, Neo Geo Pocket `.npc`, PC Engine `.hes`, N64 `.ndd`, GameCube `.dol` `.ciso` `.tgc` `.wia`, ZX Spectrum `.szx` `.trd` `.scl` `.rzx`.
- **Voice commands never started from the AppImage** ("not listening: the speech engine library (libvosk) is not installed"). The library was in the AppImage, in `lib/x86_64-linux-gnu`, but Hop-tunes only looked in `lib`. It now looks in every library folder of the install it runs from. Found on a Steam Deck and checked against the released AppImage's own library and model with synthetic speech (16 of 21 test commands came out right). *Still not tried here: a real microphone and voice.*
- **Voice settings now show what is going on.** The last words heard (even when they were not a command), a warning when the microphone is open but no sound arrives, a message when the microphone stops working, and a choice of microphone (the system's choice by default).

## [1.16.0] - 2026-12-03: Play your games, Notesy and voice commands

### Added
- **Play your games from the shelf.** A game's page has a **play** button that shows the exact command it will run. Steam games start through Steam's own address (`steam://rungameid/<id>`); programs (AppImages, executables, `.exe` on Windows) are added by dragging them onto the shelf or with *add a program*, and ask first (with *don't ask again for this game*); roms start in an emulator chosen per system or for one game. Emulators are found on this computer (applications menu, integrated AppImages, Flatpak apps started as `flatpak run <id>`) or picked as a file, with editable presets. Hop-tunes never uses a shell, only starts an existing runnable file, cleans the AppImage environment from what it starts, and keeps where programs and emulators are on this computer only (never in a settings export or an ejected profile). Inside Flatpak Hop-tunes cannot start host programs and says so (Steam still works through the portal). *Tried here with a fake starter and real detached starts on Linux; a real Steam Deck, real emulators, Windows and Android are not tried yet.*
- **Everyday programs on the apps page.** Drag AppImages, executables or portable exes onto the apps grid (or *add a program*) and start them from there, with a name and picture of your own. Same safety rules as the launcher; guests cannot add programs.
- **Notesy: an optional offline chat friend.** An **AI** tab after *apps* and *settings > AI*, off by default. Her words are made by a model file on your computer, run by a local engine that Hop-tunes starts only when you talk to her and stops after ten idle minutes; it listens on 127.0.0.1 only. Uses the Desktop College Dorms models folder when it exists, your own folders, or downloads (a short list of presets, or a pasted huggingface.co / archive.org link) that go through the gateway after your yes, resume and are checked. She says she is an AI if sincerely asked. Her chat lives on this computer only and is never exported.
- **Games: tags, an info box, offline reviews and replies.** Your own tags on a game (chips on the shelf narrow it, the search finds them), an info box like a film's page (year, developer, publisher, genre, tagline, overview, all typed by you), an optional score, stars and recommended mark with unlimited review text, and short offline replies under a game. All of it stays in the profile and travels with it.
- **Games: live Kick streams of the game, beside its cover.** On a game's page a *live on Kick* panel shows who is live playing it (most watched first, 18+ and blocked channels left out) with previous/next, or **NO SIGNAL**. Nothing plays until you press play (autoplay is a setting, off by default); the panel exists only once Kick is allowed, and only the game's title is sent, only while the page is open.
- **Games shelf: a menu view, remove for good, move to another profile.** A third view of glass tiles (like the apps tab) with a tile editor (drag, zoom, your own picture); *remove from the shelf* takes a scanned game off for good (put back in settings); *move to another profile* sends a game to a profile without a PIN; hidden profiles can be blurred in settings.
- **Notesy's chat engine is built and bundled.** Release builds now carry llama.cpp's `llama-server` (MIT, pinned to release b12949, CPU only, no internet code) beside the app as `notesy-engine` (AppImage, Flatpak, Windows) or as `libnotesy_engine.so` (Android), so Notesy chats without installing anything. Source builds opt in with `-DHOPTUNES_BUNDLE_LLAMA=ON` (see `cmake/NotesyEngine.cmake`). Notesy still finds Dorms' engine or your own pick first, and the engine only ever listens on 127.0.0.1. Tried here with the real engine and two real models on Linux; the Windows, Android and Flatpak packaging steps are written but have not been run.
- **Notesy can join the pretend live chats (optional).** In settings > AI, *pretend chat > notesy joins in* lets her read what the pretend chatters and you say beside a movie, a song or a Kick stream, and answer in one short line marked **AI**. She only knows what the page says is on screen. When you type to her she answers at once. On her own she speaks up only as often as **how often** allows (only when you talk to her, rarely about every minute, sometimes 30 seconds, chatty 15, very chatty 8), because every line uses your model and your graphics card or processor. The pretend chatters themselves are not limited. It is off by default, her saved chat is untouched, and nothing leaves the device.
- **Voice commands (off by default, desktop for now).** *settings > voice commands*: switch it on, say the wake word (default "computer", yours to change) and what you want. "take me to the movies", "go to games", "open settings", "launch kick", "pause", "next song", "louder", "scroll down two times", "scroll to the bottom", "search for star wars" (the words go into the search box of what is on screen), "what can I say". What was understood shows in a caption for a moment. **It listens only while it is on**: a red *listening* tag is shown the whole time (click it, or use *mute* in settings, to close the microphone), the sound is turned into words in memory and thrown away (nothing is recorded or sent anywhere; a test checks the voice code has no network or file-writing code). It works with Vosk (Apache-2.0), an offline recognizer, which releases carry together with a small English model (about 90 MB; source builds opt in with `-DHOPTUNES_BUNDLE_SPEECH=ON`). The recognizer listens only for the command words, which is far more accurate than free speech, and hears a search phrase a second time without that limit. A wake word the model does not know (a made-up name) can not be heard: settings says so. *Tried here with computer-made test speech only (16 of 21 commands in three voices): real voices, real microphones, the Steam Deck and Windows are not tried yet. Android has no voice commands yet.*
- **Notesy answers your offline game replies (optional).** With *pretend chat > notesy joins in* on, a reply you write on a game's page gets one short answer from her, marked **AI**, from what the page says (title, system, tags). She is never asked unless you chose it; hers can be deleted like any reply.
- **Adding a games folder asks what is in it.** After you pick the folder, a card lets you say *a steam library* (only Steam and GOG games, never anything ROM-like), *roms and discs*, or *let hop-tunes see* (as before), and shows what would be found ("found 2 Steam games and 2 ROMs (1 NES, 1 PS2)") before anything is added; cancel costs nothing. The choice is remembered with the folder.

### Packaging
- **Debian, Ubuntu and Mint: a `.deb` with each release** (`hop-tunes_<version>-1_debian12_amd64.deb` for Debian 12, Ubuntu 24.04 and Mint 22; `..._debian13_...` for Debian 13). Like the AppImage, Flatpak and Windows builds it carries Notesy's engine and the voice engine. A Debian hand-off kit (`debian/` source package) is attached too, for anyone who wants to package it for a distribution.
- **The AUR packages now build with voice commands** (the Vosk library and model are fetched at build time, checksum pinned) and list `llama.cpp` as an optional dependency for Notesy.

### Fixed
- **`steamapps/common` no longer shelves game data as ROMs.** Picking `common` (or a folder inside a Steam library, `compatdata`, `shadercache`, `workshop`) is read as the `steamapps` folder beside it; folders already saved that way are fixed on the next rescan. Seen on a Steam Deck, where data files were shelved as "Amiga".
- **ROM updates and DLC are not games.** Files tagged `[UP]`, `[update]`, `(Patch)`, `[DLC]` or `addon` are skipped, and 3DS dump names such as `8585858585.Mario Kart 7.standard.cia` show as "Mario Kart 7".

## [1.15.1] - 2026-11-27: Profile touch-ups

### Added
- **A menu on your profile icon.** While a profile is open, right-click the profile icon at the top right (or long-press it on a touch screen) for **switch**, **eject** and **quick settings**. *eject* goes back to the picker and starts the eject flow for that profile (a profile with a PIN asks for it first; a guest has nothing to eject); *quick settings* just opens the settings page. A left click still switches profile.

### Changed
- **The hidden profiles list is lower in settings**, just above *about*, so it is out of sight of anyone glancing at the top of the page (it is a privacy tidy-up, not a lock). **Click a hidden profile in the list to open it**; it stays hidden (the *open* and *show on the picker* buttons are still there).

## [1.15.0] - 2026-11-27: The game shelf

### Added
- **Game covers from SteamGridDB (optional).** On a game's page, **find a cover on SteamGridDB…** searches steamgriddb.com and lets you pick one of its vertical covers, which is kept as a small copy in your profile. It is off until you allow it (a card says exactly what is sent: your search, your own key and your internet address, to `www.steamgriddb.com` and SteamGridDB's own picture servers, only while the picker is open) and it needs **your own free SteamGridDB key**, which is kept in a file of its own in your profile (never in the profile settings or an export) and sent only to the search address. A Steam game is looked up by its Steam id. The gateway now lets exactly one app send a key, to exactly one host, never to a picture server or on to a redirect.
- **The game shelf: a new `collection › games` tab, right after videos.** Add your games folders and Hop-tunes puts your games on a wooden bookshelf of covers, with a chip for each system (PC, Switch, Wii U, Wii, GameCube, N64, SNES, NES, Game Boy, GBA, DS, 3DS, PSP, Vita, PS1 to PS5, Xbox, Dreamcast, Mega Drive, Atari, arcade and more) and a search box. **PC** holds your **Steam** and **GOG** games together (from `steamapps` manifests and GOG's `goggame` files; Steam's tools and GOG add-ons are skipped, and Steam's own cover picture is used when it is on this computer). Roms and disc images are found by file type and, for `.iso`, `.cue`, `.chd`, `.zip` and the like, by the name of the folder they sit in (`PS2`, `Wii U`, ...). **Epic Games Store libraries are not scanned**: a game from any other launcher is added by hand under **Third-party PC**. A game's page keeps your own title, system, notes and cover picture (a small copy in your profile); titles, systems, notes and hand-added games travel with the profile when it is ejected and imported. Browse only for now: Hop-tunes never opens or launches a game, only reads file names, and a missing drive's games return with the drive. **On Android** it can also show the games installed on the phone, such as Google Play games like Wuthering Waves, under **Google Play** and **Android** with each game's own icon as its cover; this is off until you switch on *phone games*, it only reads which games are installed (apps with a launcher icon that Android marks as games), and nothing leaves the phone. Two ways to see it, remembered in your profile: **covers** (a wall of front covers on planks) and **bookshelf** (a real bookcase: games stand on their spines on wooden shelves, some leaning out to show part of their front cover; point at a spine to lift it and read its title). Phones get the same shelf.

### Fixed
- **The Android app builds without the networked apps again.** The background-playback code was only declared in builds that include the networked apps, so a build without them did not compile.

## [1.14.0] - 2026-11-26: Folders and a profile menu

### Android: uninstall the old version first
- **The Android app is now signed with a new key, so please uninstall the previous Hop-tunes before installing this one.** The old signing key was lost, so Android will not install this version over an earlier one ("app not installed"). Uninstalling removes the app's own data, including your profiles: if you want to keep one, **eject** it to a file first (profile picker › right-click › eject); your music files are never touched. Future updates will install over this one as usual, as long as the key is kept.

### Added
- **Apps page: drag apps anywhere, and app folders.** Tiles can now be dragged to any free spot on the grid (even another page, by dropping on a page dot or holding at the edge), swap places when dropped on each other, and the layout is remembered in your profile (separately for the wide and the phone layouts). On a touch screen a long press (or the new *arrange* button) starts arranging; then a drag moves a tile. New **folders**: a clear, glassy tile that apps are dragged into (or filed with *move to a folder…* in an app's right-click menu); clicking a folder opens it inside the grid, with *‹ all apps* to go back. A folder can be **renamed**, given a **colour** or **a picture from your photos** (a small rounded square copy is kept in your profile, never the photo) from its editor, and deleting a folder only removes the folder: its apps return to the grid.
- **Profile picker: a right-click menu with open, hide and eject.** Right-click a profile on the picker (or long-press it on a touch screen) to get three choices; a left click still just opens it. **open** is the same as a left click. **hide** takes the profile off the picker and adds a **hidden profiles** list to settings (it only appears once something is hidden, and a guest sees it too) where each one can be opened or shown on the picker again; a profile with a PIN cannot be hidden (hiding only tidies the picker, a PIN is the curtain). **eject** saves the profile to a file, checks the file and only then removes the profile from this computer (your music is never touched), right from the picker: a profile with a PIN asks for it first, and nothing is removed until you confirm that you have the file.

### Fixed
- **A drive pulled out while Hop-tunes was scanning could make it forget songs until the next rescan.** The music, video and section scans first asked whether a folder was there and then for its real path; if the drive vanished in between, the empty answer matched every file in the library, so the scan forgot them all (the songs came back on the next rescan, but the library looked empty meanwhile). A folder that disappears while it is scanned is now left alone, like an unplugged drive, and a test covers it.

## [1.13.0] - 2026-11-20: DeviantArt and the Internet Archive

### Added
- **Android mini player (the pop-out window): a play/pause button, a calmer X, and sound that keeps going (please test).** The small window now has its own **play/pause button**. Closing it with the **X** closes only the picture: Hop-tunes is left as it was, suspended, and the stream's sound (or your music) keeps playing in the background; open the app again and the picture comes back, or expand the small window to take the whole screen. To keep the app alive while sound plays out of sight, Hop-tunes now runs a small **playback service with one quiet notification** ("Hop-tunes · playing", tapping it opens the app); Android 13 and newer ask once for the notification permission. For the **black small window**, a likely cause is fixed (the picture waited for a drawn frame the small window may never draw; on Android's player it now starts at once, and one that is still not playing 1.2 seconds after it was built is started again), and the diagnostics log now records what the picture is doing, so a window that is still black leaves evidence in "copy last run". These could not be run on a phone here, so they are fixes to the likely causes, not proven ones.
- **Internet Archive, a new app (the fourth).** Find music, films and books on archive.org inside Hop-tunes, with no account and nothing to register: **play the music** (an album's tracks in order), **watch the videos** (seek bar, full screen, the small window) and **read the books** (the EPUB, or the plain text of a scanned book, page by page with a text size button), and keep favourites in your profile on this computer. The media preserver **normand64**'s picks come first, marked with his tag, then everyone else's results; filter by music, films or books. It is off until you switch apps on, asks before it uses the internet, lists the sites it contacts (archive.org and its file servers), connects only while it is open, and saves nothing (streamed, read from memory). His row comes from his public favourites collection on archive.org (his own uploads cannot be listed without an account). Scanned books that only have a PDF open on archive.org. Not made or endorsed by the Internet Archive; items keep their makers' rights and each shows its licence.
- **DeviantArt, a new app (the third).** Browse artwork from DeviantArt's public feeds inside Hop-tunes, with no account and nothing to register: search a word or an artist (`@name`), look at a work full size (next, previous, a slideshow, its licence and copyright, and a button that opens it on deviantart.com in your browser), and keep **favourite works and artists**, **blocked artists**, **blocked words** and an **18+ switch** (off at the start) in your profile on this computer. It is off until you switch apps on, asks before it uses the internet, lists the two sites it contacts (backend.deviantart.com and the picture host wixmp.com), connects only while it is open, and saves no picture ever (only a title and a link for a favourite). View-only for now: no offline saving. Not made or endorsed by DeviantArt, and the public feeds can change or stop at any time. Blocked words are a word filter on titles and descriptions (the feed carries no tag list).
- **A new look for the apps page.** The apps are now pages of glass tiles (five across and three down on a computer, three across on a phone) with page dots at the top: the blue one is the page you are on. Swipe, turn the mouse wheel, use the arrow keys or click a dot to change page. Free spots are drawn as faded empty glass. It follows your theme: pale in the light theme, dark glass in the dark theme.
- **Custom themes.** The **custom themes** button at the top right of the apps page lets you put one of your own pictures behind the apps. Hop-tunes keeps a resized copy in your profile on this computer (up to 12 pictures; nothing is uploaded or shared, and a guest keeps none), you can choose or remove a picture, and a **dim** slider (0 to 60%) darkens it. The glass and the labels switch between dark and light to suit how bright the picture is.

### Fixed
- **Internet Archive: the media preserver's banner is now a button.** Tapping "normand64 · the media preserver" opens his own page with all of his picks (his public favourites on archive.org, page after page, filtered by music, films or books); the banner (or Esc, or the back button) returns to everything, and "his page on archive.org" opens his profile in your browser. His own uploads still cannot be listed without an account, so his page shows his picks.
- **Android: the Kick pop-out window and the music, hardened (please test).** These come from reading the code, since they could not be run on a phone here, so they are fixes to the likely causes, not proven ones. (1) The small window could stay black: Android can say "the app is hidden" a moment before it says "the small window is up", and the stream had been let go in between; popping out now always gets the stream back, and the picture is rebuilt a second time a moment later. (2) Closing the small window with its X could freeze and close the app: its video surface was torn down underneath the stopping window; now the stream is told to let go first, the surface is kept (stopped) until the window is back, and only the stream ends, back to the lists. (3) Music: the Android player now starts the next song from a fresh turn of its audio thread instead of from inside the engine's own "song ended" call, and takes the sound tap (visualizer and games) off for the change of song. (4) Settings > diagnostics now records what Android does to the app (stop, start, memory warnings, pop-out on and off, Java crashes) and every song that starts with how much memory the app holds, so if a crash still happens "copy last run" shows what led to it.
- Streams of the networked apps can now be played for any app's gateway, not only Kick's (the video engines take the app's name when they check an address).
- **Pictures asked for with only a width were drawn as nothing.** The picture loader for the apps shrank a picture to a zero height when only one side was asked for. A side that is not asked for is now left free.
- **Closing the small stream window (or any video that is not the whole window) crashed Hop-tunes on the computer.** The window froze for a moment and then the whole program closed. The cause was in the video engine (libmpv): its picture was still alive on the screen's drawing thread when the video was taken down, and mpv aborts when that happens. The picture is now released on the drawing thread first and mpv is shut down afterwards. A new test plays a real clip and removes it again and again to make sure of it. (The phone's own pop-out window is a different mechanism and is not changed by this.)
- **The pretend chat could stay empty and invisible beside a video on a slow machine.** Its place in the layout is now always there instead of appearing and disappearing with the chat setting, so the layout can no longer miss it.

## [1.12.0] - 2026-11-13: neko cafe

### Added
- **neko cafe, a little game in the apps tab.** Run a cafe as a neko maid: customers walk in and sit, you take their order, hand the slip to the cook, fetch the coffee from the counter and serve the right customer, fast (a quick serve earns a bigger tip; a slow one leaves them upset and you earn nothing from them). The day lasts five minutes, then a results screen shows the orders, bills, tips, profit, happiness and a grade from A to D; your profit goes on the best list. Arrow keys or WASD walk, Space, Enter or Z is the A button, Esc pauses (and again leaves); a game controller and a touch pad on phones work too. It works offline, sends nothing anywhere, and has no music or sound of its own, so your music (or a stream playing in its small window) carries on. Space is the game's A button while it is open; it does not pause the music there.

### Removed
- **Kick's optional sign-in.** The official sign-in (your own Kick app, tokens kept in your profile) is gone, along with its settings and the loopback listener. Kick is now purely a local viewing experience: your follows, blocks and playlists live in your Hop-tunes profile and are never tied to a Kick account. The network gateway is back to plain GET requests only (no posts, no tokens), and the two sign-in sites (id.kick.com and api.kick.com) are no longer contacted or listed on the permission card. Anything an older version saved for the sign-in (the app's ID and secret, tokens) is ignored and dropped from your profile the next time it is saved. Kick's own live chat is not offered (Kick has no way to read it without signing in); the chat beside a stream stays none or pretend.

## [1.11.0] - 2026-11-13: A stream that keeps playing

### Added
- **A stream that keeps playing (desktop).** Leave a stream by going back to the streams list, out of the Kick app or to the music, and it shrinks to a small window you can drag anywhere and keeps playing as company. The small window has a **✕** to close it, a mute button and an arrow back to the channel; it ends by itself when you start a song or a video, and starting a stream pauses a song that is playing. The mini player at the bottom now says **kick** on the streams list and **now playing <channel>** while a stream runs, even with Kick closed. The permission card says that a stream you pick keeps playing after you leave the app, and that nothing else connects once the app is closed.

### Changed
- **The seek meter is only for videos kept on your device.** A live stream no longer shows it (it is just watched, and now has the small red **live** tag again); a downloaded stream, a recording or a clip keeps the meter along the top.

### Fixed
- **The follow button did not show that you followed.** It kept saying "☆ follow" after you pressed it. It now flips to a filled "★ following" at once and back again, and the follow/unfollow entry in a card's menu follows suit.

## [1.10.0] - 2026-11-13: Kick grows up

### Added
- **Kick on Android.** The phone version of Hop-tunes now has the Kick app too, with the same promises: off until you switch apps on, it asks before it uses the internet, only the listed sites, no cookies, nothing kept, follow and block lists stay on the phone. One column of stream cards, the picture on top with the chat underneath on the watch page, and the video plays through Android's own player. The Android app now carries the internet permission (and OpenSSL, for secure connections); a build made without the networked apps has neither.
- **Download past streams and clips (Kick).** A channel's page has three tabs: live, past streams and clips. Press **download** on a finished stream or a clip (quality: up to 480p, 720p or the best) and Hop-tunes keeps it inside its own offline folder, counted against your offline storage limit, to watch without the internet. It is not saved as a loose video file. A **downloads** page lists what you have, with progress, play, pause, resume and delete. Downloads only run while the Kick app is open (leaving it pauses them, opening it again carries on), and they stop, never delete, when the limit is reached or the drive is nearly full.
- **Record a live stream (Kick).** A live channel's page has a **record** button (never automatic). It keeps the stream from that moment on, in your offline downloads, until you press **stop**, the stream ends, your storage limit or the drive is nearly full (it then stops cleanly and keeps what it has), or you close the Kick app. A red bar shows how long and how big the recording is; finished recordings are in the downloads page and play from your device. Recording starts from "now" (no rewind), and a long recording is large, so keep an eye on your storage limit.
- **Room set aside for offline Kick.** Settings > apps settings > kick offline storage: you choose how much space Kick may use for things kept offline, in MB or GB, and you can raise or lower it at any time. A meter shows what is used, with a warning at 80%. At the limit, or when the drive is nearly full, new downloads pause; nothing is ever deleted to make room. Optionally keep it on another drive or folder: what is already stored is moved there, and an unplugged drive just shows as "not available" until it is back. The setting is per profile.
- **Playlists (Kick).** Make your own lists of favourite channels (or of clips, or of past streams): **playlists** on the streams page, then **+ playlist** on a channel (or **+ list** on a clip or past stream). Open a list to jump to a channel, see who is live right now (only when you press the button), or download and play the clips and streams you saved. Playlists stay on this device, in your profile, and a blocked streamer stays hidden in them too.
- **Add channels by pasting (Kick).** **add channels** on the streams page: paste channel names or kick.com links (one per line, or separated by spaces or commas) and they go into your follow list or a playlist of channels. Nothing is sent to Kick; a streamer you blocked is skipped and nothing is doubled.
- **Kick's official sign-in (optional).** Streams page > **sign in**: Kick's own OAuth sign-in (PKCE) with your own free Kick app, so no secret is built into Hop-tunes. For now it only shows who is signed in (it cannot import follows: Kick has no such API). Your browser goes to id.kick.com and back to a one-shot listener on this computer; the tokens and your app's ID and secret are kept in your profile on this device; **sign out** revokes them. The network gateway lets exactly three sign-in requests carry a body or a token. Details: docs/kick-sign-in.md. Not yet tried against real Kick or on Android: please test with your own app.
- **A health light for Kick.** The dot in the status bar is green when Kick is up, yellow when it is slow or partly down, red when it is not answering. While the app is open it asks Kick two tiny questions (the list and a channel page, nothing about you) about once a minute, more often when something looks wrong. When it is red nothing live can be loaded or watched (a cover says so, with a button to your downloads), your downloads and recordings keep playing, and as soon as Kick answers again the list (and an open channel) refreshes by itself.
- **A seek meter on the video.** A wide meter along the top of the picture: drag it left to rewind or right to skip ahead, or tap **−10** / **+10**. For a downloaded stream or clip it spans the whole video. On a live stream it spans what Kick keeps behind "now" (about half a minute), and the **live** pill jumps back to the front; if a phone's player cannot rewind a stream it says so.
- **Pretend chat on downloaded streams.** Playing a download has the same **none / pretend** chat as a live channel, beside the picture (under it on a phone); moving around in the video recalculates the chat for that moment.
- **Widescreen on a sideways phone.** Turn the phone sideways while watching a stream or a download and the bars around it go away: the picture takes all the room, the chat sits beside it, and a **‹** button leaves. Held upright again, everything comes back.
- **Full screen** (phone): a button on the picture fills the whole phone (status and navigation bars hidden); a normal wide video turns with the phone and a tall, shorts-style one stays upright, and a rotate button helps when the phone's own rotation is off. Back (or the button) leaves it.
- **Pop-out window (Android).** Press the pop-out button, or leave Hop-tunes with the home button or gesture while a stream (or a download) is playing, and the picture pops out into a small window over the home screen and other apps (Android's picture in picture: drag it, pinch it, tap it to come back).
- **Search that follows you (Kick).** The streams list follows your spelling a moment after you pause, closest names first (a phrase Kick finds nothing for is searched by its longest word and still ranked against everything you typed). Typing a game or category ("Palworld") shows the live streams playing it first, then channels with a similar name; three choices under the box (**everything**, **streams playing it**, **channels**) keep gameplay streams and channel names apart.
- **Make Kick yours.** **edit** at the end of the category chips swaps Kick's popular categories for your own (add a game by name, move, remove, or go back); **english only** keeps the streams list to English streams; a round arrow at the top right pulls the menu (search, filters, categories, a channel's header) up out of the way like a curtain; on a phone, tapping a stream asks "watch this stream?" first (settings > apps settings > opening a stream turns it off), and the bottom **search** button searches Kick while the Kick app is open.
- **Phone: push the mini player away.** Press the mini player and slide it to the right to push it off the screen (more room, for a stream's chat for example); a slim tab at the right edge brings it back. Settings > apps settings > descriptions can also hide the short line on an app's tile.

### Changed
- **Kick: no TV-code sign-in.** The optional "sign in with a code" (Kick's unofficial TV link, which some security scanners flag), the session token it kept and the special account requests it needed in the network gateway are gone: apps inside Hop-tunes can now only ask for pages (GET); the only exceptions are the three exact requests of Kick's official sign-in. A token an earlier version saved in your profile is ignored and dropped on the next save.
- **Kick: no disconnect button.** The yellow "disconnect" button in the status bar is gone, so a stray tap can no longer cut the connection; taking the permission back in settings → apps settings → kick still closes it.
- **A calmer Kick page on a phone.** The connection bar is right under the app's title bar; the chat is taller and always gets a usable amount of room (the page scrolls if the screen is short); the follow, list and block buttons have their own line.

### Fixed
- **Kick stream pictures.** Kick sends every picture as WebP, which Qt can only read through an optional plugin that the Android app (and some Linux installs) do not have, so cards showed plain tiles. Hop-tunes now reads WebP itself (libwebp), on desktop and phone. Pictures also stay: live search results, channel avatars, playlists, downloads and recordings keep theirs.
- **Black screen in full screen and in the pop-out window (Android).** The picture is set up again once the window has settled after full screen, pop-out or turning the phone. (A best effort that could not be tried here: please say if it still goes black.)
- **Kick streams after switching apps (Android).** Switching to another app and back used to leave "the stream could not be played: Demuxing failed" (the stream's address is time-limited). Now the stream is let go while Hop-tunes is away and asked for again, with a fresh address, when you come back; any stream error also has a **try again** button.
- The line above the search results made the whole page wider than a phone's screen; it wraps now. The tick boxes and little arrows in the Kick filter row showed as empty squares on some phones; they are drawn now.

## [1.9.0] - 2026-11-12: Giving power back to the ordinary

### Added
- **Kick, the first app (desktop).** Browse the live streams on kick.com in a wide menu (nothing plays until you pick one), watch one inside Hop-tunes, and keep a follow list and a block list that stay on this computer. It is off until you switch apps on in settings, and it asks before it uses the internet, listing exactly which sites it contacts. Everything it reaches goes through one gateway: secure connections only, only those sites, no cookies, no referrer, nothing kept after you close the app, and a bar that shows what is connected with a disconnect button. When the developer (gamehopper) is live, that stream takes the first card of the default feed, marked "developer" (your block and 18+ choices still win). No Kick account is needed, and Hop-tunes never follows or subscribes for you on Kick.

### Added
- **Apps (desktop).** A new collection tab, next to pictures, audiobooks, ebooks and podcasts: small apps that are part of Hop-tunes and open inside its window, each one a glass tile. The tab is off until you switch it on in the new **settings > apps** section, so a fresh Hop-tunes shows every other tab and stays as quiet as before. There is one sample app for now; real ones come one at a time. The music keeps playing inside an app, and Esc or the back button leaves it.

## [1.8.0] - 2026-11-06

### Added
- **Cover Pinball (desktop).** A pinball table made from the cover of the song that is playing: the bumpers stand where the cover is brightest and take its colours, the beat of the song kicks them (a hit on the beat pays double) and the bass changes how heavy the ball feels. Flippers on Z and / (or left and right, or a controller's LB and RB), space to launch, three balls, a best list per profile, and "let the song play" plays it for you without keeping a score.

### Changed
- **Meet Notesy, the Hop-tunes mascot.** The little note from Musy Note, winking, is now the app icon on the desktop (Linux, Windows) and on Android (adaptive, round and legacy icons).
- **Now playing: "album fall" became "games".** The chip opens the last game you played, and a small picker offers Album Fall and Cover Pinball.

### Fixed
- Clicking a button in a game (pause, let the song play) no longer takes the keys: Space used to press that button again instead of dropping the piece or launching the ball.

## [1.7.5] - 2026-11-06

### Added
- **Android: game controllers, the visualizer and a game, Musy Note.** Hop-tunes now sees game controllers (USB, Bluetooth,
  clip-on ones like the Red Magic Gravity X) and reads their buttons. With a controller connected, starting a song in the
  collection, or plugging the controller in while one plays, opens Now playing (setting: "controller"). Now playing on a
  phone has a **visualizer** (bars, mirror or rings, in your accent, a rainbow or white; the same one as on the desktop) in
  place of the cover, in portrait and landscape, and a **games** button for **Musy Note**: a cute music note that flies
  through gaps in walls made of your album covers. The walls reach the note on the beat of the song, the tempo sets the pace
  and the pitch decides where the gap is. Tap, or press any button on a controller, to flap; "let the song play" flies it for
  you (and then no score is kept). Best scores are kept per profile. On Android the visualizer and the game listen to the
  song through an optional sound tap that is only on while one of them is on screen; if a song ever fails with it on, it is
  taken out and the song retried, if the app ends while it is on it stays off next time, and Settings has a "visualizer &
  games" switch. Music playback never depends on it.
- **Landscape Now playing on phones**: the cover on the left, the song and buttons on the right.
- **Media on a drive that is not plugged in is left out, and comes back by itself.** Music, videos, books, podcasts and
  pictures in a folder that cannot be reached (an external drive, a USB stick, a network share that is away) no longer show
  as songs that cannot play: they are simply not listed until the drive is back, and Settings marks the folder "not
  connected". Every few seconds Hop-tunes notices a drive coming or going and scans what came back. Nothing is deleted.
- **Album Fall (desktop): a pause button and "let the song play".** The game now has an on-screen pause button (P still works),
  and "let the song play" hands the controls to an autopilot that plays on the rhythm of the song, turning, sliding and
  dropping each piece. Nothing is scored while the song plays: a game it played never goes on your best list.
- **Live chat: whoever types is a member.** Your own messages in the pretend live chat (films and Now playing) carry the
  MEMBER badge, because nobody pays for a pretend stream.

### Fixed
- **Now playing on a narrow phone** (portrait) was cut off at the right and the bottom: the buttons at the top, the cover and
  the controls now fit, and the cover shrinks on a short phone.
- **A game controller whose stick rests off-centre could press buttons by itself** the moment it was opened (the "resting
  state" Linux reports at start was taken for presses).

## [1.7.4] - 2026-11-05

### Added
- **Games and a visualizer in Now playing (desktop).** Next to "the song" there are now two more views, switched with
  the buttons at the top (or the G key): a **music visualizer** (bars, a mirrored skyline or rings; colour from your
  accent, a rainbow or white; a strength slider; your choices are remembered with your profile) and **Album Fall**,
  a falling-blocks game where every block is one of your album covers and the music runs the game. A beat in the song
  chooses the next piece (a soft beat gives a small piece, a hard one a big five-block piece), the tempo and the bass set
  how fast things fall, and landing a piece right on the beat scores a bonus and a streak that multiplies line clears. If
  a song has no clear beat the game keeps its own pulse. Play with the keyboard (arrows or WASD, up or X to turn, Z to
  turn back, space to drop, P to pause, Esc to leave) or a game controller (d-pad or stick, A/RB turn, B/LB turn back,
  X drop, start pause, back leave; Linux and Windows). Your best five scores are kept per profile. The visualizer can
  also play faintly behind the game. The sound is only analysed while one of these views is open. (On Android the
  views are not available yet.)
- **Optional live chat in Now playing.** A "live chat" switch at the top shows the pretend live-stream chat beside the
  song or the game, talking about the song that is playing (its title, artist, album, year). Nobody in it is real, it
  is off until you switch it on, and what you type gets an answer from a chatter or two, like the chat for films.
- **Folder slots in videos, audiobooks and podcasts**, like pictures already had. Every video category (movies,
  shows, cartoons, anime, other videos), audiobooks and podcasts now show one slot per folder (a cover or the folder's
  first letter, its name and how many items it holds) instead of one big pile. Open a slot to see just that folder's
  items, use "‹ folders" (or the phone's back button) to return, and "rename" gives a slot a name of your own: the
  folder on disk is never renamed, and the name is remembered (and travels with an exported profile). Ebooks and the
  other sections are unchanged.
- **Fix wrong artist names in your collection.** Right-click an artist: **merge into another artist…** (pick the
  one that takes over, with a swap button and a confirm step), **rename artist…** (a name that is already in the
  list merges the two), and **split back…** to undo. You can also drag an album from an artist's albums onto another
  artist in the list to move just that album, and repeat for the next. The artist you merge into takes over: its name
  and cover are shown and albums with the same title combine into one. Your edits to the albums (title, cover, track
  order, quickplay pins) follow them, nothing is deleted, your music files are never changed, and it all travels
  with your exported profile. Desktop; phones don't have the artist list menu yet.

## [1.7.3] - 2026-11-04

### Added
- **Eject profile, save a copy, and import a profile** (desktop and Android). Settings › "take your profile with
  you" saves a plain `.hoptunes.json` file with your name, colour, picture, settings, playlists, hearts, play counts,
  history, pins, resume points, edits and comments. "save a copy…" just writes it. "eject profile…" saves it,
  reads the file back to check it, and only after you tick "I have the file and it is safe" removes the profile
  from the device. Importing is on the profile picker ("import a profile…"): it checks the whole file first,
  never overwrites a profile (a taken name is refused), lets you pick a new name and a PIN, and lists any music
  folders that are not on this device. The PIN is never put in the file, and music, videos and pictures stay where
  they are. Cover and thumbnail pictures you picked are not exported (their files live on the old device).
- A short, optional support note at the very bottom of Settings (a tip link and a Locals page; no popups, nothing
  nagging, and no shame in freeloading).
- **Video playback on Android.** Films, shows and the rest now play on the phone: the picture, play and pause,
  jump back or forward 10 seconds, tap the bar to seek, and your place is remembered and resumed. Volume stops at
  100 % there (the boost past 100 % is desktop only), and subtitles are not on Android yet. Films still show without
  a length or a picture in the list on Android.

### Fixed
- **Android: the app going completely grey after pressing "back".** The back button used to close the app's
  screen and leave a grey window behind. Back now steps back through the app instead (a song list to its albums to
  the artists, a picture or book closes, a film's page closes, settings go back to profile) and never leaves the
  app; at the top of the music collection it does nothing, and from another collection tab it returns to music.
  Desktop is unchanged.
- **Android: Hop-tunes had no icon on the home screen / app list.** It now has the same icon as the desktop app
  (a round / adaptive version for newer Android).
- **Android: music did not move on to the next song (or repeat) while the screen was off, until you woke the
  phone.** Android pauses the app's main loop in the background, and the queue was driven from that loop. The
  hand-off to the next song now runs on the music player's own thread, so loop and the queue keep going with the
  screen off. (With crossfade switched on, songs from different albums still wait for the screen.)
- **Android: adding a folder turned the whole screen grey and left the app unusable.** The folder chooser Qt provides
  has no Android version, so it drew a dark layer over everything and nothing could be tapped. Android now opens the
  system's own folder chooser instead; desktop is unchanged. (A first fix was not enough on one phone, so this
  patch also repaints the window when you return from the chooser and starts the scan only after that first paint.)
- **Android: "Hop-tunes isn't responding" after choosing a folder.** The real cause: right after a folder was
  chosen, the app walked the whole folder tree and set up a live-update watch on every sub-folder, on the thread
  that draws the screen. A big music (or storage) folder kept that thread busy for so long that Android reported the
  app as frozen. Phones no longer watch folders live (they scan at start-up and on "rescan now"); desktop keeps
  live updates.

### Changed
- **Phones: the video player keeps the picture clear.** The round buttons no longer sit over the film. Held
  upright, only the close arrow, the time and a thin progress bar are on the picture; play / pause sits just
  under it, rotate and subtitles are at the right end of the title row, and the button row has play, back 10 s,
  subtitles, forward 10 s and volume. Turned sideways, the controls show when you tap the picture and hide
  again after a few seconds while the film plays.
- **Phones: the close arrow, rotate and search icons are drawn instead of typed**, so they no longer show as
  empty boxes on phones whose font lacks those symbols.
- **Phones: the collection stays together during the first scan.** The title, tabs, "scanning…" note and the
  albums / artists / songs / playlists pills used to be spread far apart down the screen while the library was
  being scanned for the first time; they now sit together at the top.
- **Phones: you make your profile first and choose your music folder afterwards**, in the collection, instead of
  on the profile form (the profile still starts with the phone's Music folder). Desktop is unchanged.

### Added
- **Settings › diagnostics on phones:** a small log of what the app did and any errors, kept on the phone only,
  with buttons to show it and copy it (this run or the last one), so a problem can be reported without a terminal.

## [1.7.2] - 2026-10-30

### Added
- **An Android app (first version).** Hop-tunes now builds for Android phones and tablets: your library screens,
  music playback, and a navigation you can switch in settings between a **bottom bar** and a **side drawer** (a
  side rail or permanent drawer on tablets), with the phone screens laid out as in the design mockups. Video
  playback is not on Android yet (the video screens are there, the picture is not). See `docs/android.md`.

## [1.7.1] - 2026-10-30

### Fixed
- **Closing Hop-tunes during a video scan no longer makes the next scan start over.** New videos are now
  listed straight away, so shows and films appear while the scan is still working, and a scan that was cut
  short carries on with only the files it had not finished. The lists refresh every couple of seconds while
  it runs.
- **Videos that had no thumbnail now get one.** A film whose picture could not be grabbed (or whose cached
  picture was cleared) was never tried again; later scans now retry it.

## [1.7.0] - 2026-10-30

### Added
- **A private status box** at the top right of the collection view, right above your profile: an empty
  box for anything you want to see there, like a lyric, a quote or how you feel. Nobody else ever sees
  it; it is saved in your profile (up to 300 characters) as you type and is there next time you open
  Hop-tunes. Guests do not get one, since a guest keeps nothing.
- **Picture albums.** `collection › pictures` now shows one slot per folder (a cover, the folder's
  name and how many pictures it holds) instead of pouring every picture into one big grid. Click a slot to
  open its pictures, and "‹ albums" to go back; the viewer, arrow keys and slideshow work inside the open
  album. Add several folders and each stays its own album. Slots can be **renamed** ("rename" on the slot
  or in the open album; clearing the name goes back to the folder's name), and the name is remembered per
  profile, across restarts and rescans.
- **A movie volume that is separate from the music volume.** The video player has its own volume slider
  (and a mute button) that goes from 0 to **150 %**: past the mark at 100 % it boosts quiet films. It is
  saved per profile and never touches the music volume. Keys: `↑` / `↓` change it by 5, `m` mutes.
- **Video categories.** The videos tab now has sub sections like music does: **movies, shows, cartoons**
  (western animation), **anime** and **other videos** (for things like videos you saved from YouTube to
  keep). Each has its own folders and its own "choose a folder" button (in the tab and under
  settings), and a video belongs to the category whose folder is its closest parent, so a folder
  inside a movies folder can still be added as anime. Your existing video folders are your movies, so
  nothing moves. The "up next" list while watching follows the category you are in.

### Changed
- **Search now sits right after the tabs.** In the collection view the search box (with the song count after
  it) moved from the far right to just after "podcasts" in the music · videos · pictures row. Nothing
  else about the menu changed.
- **Your profile moved down.** The profile name and picture are at the right end of that tab row, where
  search used to be, in the collection view. In settings, quickplay and the other views the profile stays
  in the top bar.

## [1.6.0] - 2026-10-30

### Added
- **A page for every movie.** Clicking a tile in `collection › videos` now opens the movie's page instead
  of playing it; playing is a button on that page ("play", or "resume from 12:30"). The page has empty
  boxes for you to fill in: title, year, rating, score, tagline, description, genre, director,
  writers, studio and tags, a cast and crew list (name, role and an optional photo for each person), a
  poster (the same picture as the grid tile; "change poster" / "reset") and a "mark watched" toggle.
  Nothing is looked up or detected for you; only facts from the file itself are shown (length,
  resolution, codec, size). A title you type replaces the file name in the grid and the player.
  Everything is saved per profile and private to it. Finishing a movie marks it watched.
- **Three ways to watch: window, theater and fullscreen**, and fullscreen is no longer the default.
  *Window* shows the video with your other videos in an "up next" list beside it and the movie's
  details (what you filled in on its page) underneath; *theater* stretches the video across the
  window with the details and the list below it; *fullscreen* fills the screen. Switch while watching with
  the "theater" and "fullscreen" buttons or the `t` and `f` keys (`esc` steps back, and `space` pauses).
  Choose the one you start in under **settings › video settings › viewing style**; it is saved per
  profile. Picking another video from the list switches to it, keeping your place in the first.
- **Comments under videos** (settings › video settings › comments; window and theater only, never fullscreen).
  Three choices: *off* (the default; the section is gone completely, for anyone who finds it bloat),
  *only mine* (a box where you can write as many comments as you like and nobody ever answers; they are
  saved per video in your profile and can be deleted), and *populated* (made-up commenters with likes and
  replies, sorted by "top" or "newest first", "show more comments" never runs out, and a few of them answer
  what you write after a little while). Like the chat, nobody is real, everything is generated on your
  computer from the details you filled in on the movie's page, and only your own comments are saved.
- **Livestream chat: a pretend live chat beside the video** (settings › video settings › livestream chat, off by
  default; a separate switch from the viewing style, so it works with window, theater and fullscreen). Nothing is
  streamed and nobody in it is real: the chatters are generated on your computer from the video and the second you
  are at, so it is the same every time and seeking just recalculates it. They react to the details you filled in on the
  movie's page (title, year, genre, director, cast and roles, studio, tagline, tags) and answer when you type: ask who
  directed it and they tell you if the page says. They are friendly and generic ("sane mode"). Two looks, **clean**
  (round avatars, plain text) and **lively** (colours, badges, emote chips). Toggle it while watching with the "chat"
  button or `c`. Nothing is saved; the chat is marked as pretend.
- **Livestream chat: a pretend live chat beside the video** (settings › video settings › livestream chat, off by
  default; a separate switch from the viewing style, so it works with window, theater and fullscreen). Nothing is
  streamed and nobody in it is real: the chatters are generated on your computer from the video and the second you
  are at, so it is the same every time and seeking just recalculates it. They react to the details you filled in on the
  movie's page (title, year, genre, director, cast and roles, studio, tagline, tags) and answer when you type: ask who
  directed it and they tell you if the page says. They are friendly and generic ("sane mode"). Two looks, **clean**
  (round avatars, plain text) and **lively** (colours, badges, emote chips). Toggle it while watching with the "chat"
  button or `c`. Nothing is saved; the chat is marked as pretend.

## [1.5.0] - 2026-10-30

### Added
- **Hop-tunes for Windows 10 and 11 (64-bit), experimental:** an **installer** (`Hop-tunes-Setup-<version>-x64.exe`:
  per user by default, no administrator prompt, Start Menu and optional desktop shortcut, and
  uninstalling never touches your profiles or library) and a **single-file portable exe**
  (`Hop-tunes-<version>-portable-x64.exe`: no install, run it from anywhere, even a USB stick).
  The portable exe unpacks itself once on first launch (a few seconds, with a progress window) and
  then starts at once; your profiles, playlists and settings stay in a `Hop-tunes-data` folder
  beside it, so they travel with the file. Both include everything they need: Qt, GStreamer, libmpv.
- Both Windows builds are built and tested on GitHub's Windows machines before they are published
  (the full test suite; the app started from the staged folder, from a real silent install and
  uninstall, and from the portable exe; and a generated song found and played).

### Known limits on Windows
- The files are **not code-signed**, so Windows SmartScreen may warn on first run: choose
  "More info", then "Run anyway".
- No Windows media keys or system media overlay yet, and opening a second file does not hand it to an
  already-running window.
- **WARNING: the developer never tests on Windows.** Hop-tunes is tested on Linux (and Android, once it
  exists), not Windows. These builds have only ever been run by automated tests on GitHub's Windows
  machines, never by a person on a real PC. **Install at your own risk. Windows testers wanted:** please
  report what works and what doesn't at https://github.com/theStyleWithin/Hop-tunes/issues.

### Fixed
- A damaged profile database could not be replaced on Windows (the file was still open when the app
  tried to move it aside); it is now closed first.

### Changed
- Tests no longer share the real user folders (they use `HOPTUNES_DATA_DIR` and
  `HOPTUNES_MUSIC_DIR`, new overrides that also work for kiosks and portable setups), and a flaky UI
  test now waits for its popup instead of failing on slow machines.

## [1.4.0] - 2026-10-29

### Added
- **Four new collection sections: pictures, audiobooks, ebooks and podcasts.** Each has its
  own per-profile folder list and its own "choose a folder" button (also listed in settings,
  one list per section); nothing is scanned until you add a folder to that section.
  - **pictures**: a thumbnail grid and a full-window viewer (arrow keys, slideshow).
  - **audiobooks**: plays through the normal player and remembers where you stopped, also
    after closing the app; the list shows how far you are.
  - **podcasts**: local episode files grouped by show, with the same resume, plus played /
    unplayed marks. Local files only: no feeds, no network.
  - **ebooks**: EPUBs open in a built-in reader (chapters, contents list, text size, saved
    reading position). PDFs open in your default PDF viewer.
- **Videos have their own folders.** A "choose a video folder…" button in the empty videos
  tab and a "video folders" list in settings. Until you add one, videos keep being found under
  your music folders, so existing libraries are unchanged; the first video folder you add starts
  from those folders so nothing disappears.
- **Pick your own video thumbnail.** An "image" button under each video opens a picture picker
  (PNG/JPEG), with a "reset" link back to the detected frame. Saved per profile, hidden in
  guest mode.

### Changed
- The settings folder list that feeds music is now labelled "music folders".
- Profile databases migrate to schema v6 automatically on first launch (new tables only; no
  data is changed or removed). EPUB reading adds a build dependency on zlib.

## [1.3.1] - 2026-10-17

### Fixed
- **Video still not playing after v1.2.0's locale fix** (found on the same Steam Deck
  running CachyOS Handheld Edition): the `mpv_create failed` error was gone, but the player
  screen came up black/frozen at 0:00 with no picture or audio and no visible error.
  `MpvVideoItem::setResumePosition()` was missing `Q_INVOKABLE`, so QML's call to it — the
  very first thing that happens on every video open — threw and silently aborted before the
  video ever loaded. Fixed and **confirmed on the user's actual Steam Deck** — video plays.
- **Video rendered upside down**, found from that same hardware test: `MPV_RENDER_PARAM_FLIP_Y`
  was `1`; mpv's own Qt Quick render-API example uses `0` for this FBO integration. **Also
  confirmed fixed on the user's actual Steam Deck.**

## [1.3.0] - 2026-10-16

### Added
- **M6 quality of life: per-profile album overrides, and live drag-reorder everywhere.**
  An album's cover and title can now be edited right in the Collection grid — an "image"
  button under the art opens a picture picker, and the title is a clickable, editable
  field — and its tracks dragged into a custom order live, even mid-playback. The *songs*
  tab (the whole library) now drags and reorders the same way, not just albums and manual
  playlists. All of it is per-profile and private (`SPEC.md` §3.3): none of it is ever
  visible to another profile sharing the same install, and guest mode keeps the live
  reorder for the session but saves nothing.
- Quickplay's *pinned* strip now groups into labelled artists/albums/playlists sub-rows
  instead of one mixed row, so a few pins of different kinds don't read as clutter.

## [1.2.0] - 2026-10-16

### Fixed
- **Video playback failing with "mpv_create failed" on real hardware** (found testing
  v1.1.0 on a Steam Deck running CachyOS Handheld Edition). libmpv's own sanity check in
  `mpv_create()` rejects a process whose `LC_NUMERIC` locale category isn't `"C"` — it
  parses its own option values assuming `.` as the decimal separator — and Qt/GLib/
  GStreamer startup code commonly sets the process locale from the desktop environment
  before any video playback code runs. CI's runners default to the `C` locale already,
  which is why this was never caught before a real desktop exercised it. `MpvCore` now
  reasserts `LC_NUMERIC=C` right before every `mpv_create()` call, with a regression test
  that reproduces the exact failure under a non-`C` locale.

### Changed
- Settings' folder list, and its description text, are now called "media folders" instead
  of "music folders" — the same folder list has fed the video scanner since M7, so the
  old label was inaccurate.

## [1.1.0] - 2026-10-16

### Added
- **M7: video playback.** A `collection › videos` grid (scanning, GStreamer-probed codec/
  resolution/duration, frame-grab thumbnails, 4K/HDR/codec badges) and a video player with
  two engines: **libmpv** (richer subtitles, `hwdec=auto-safe`) where available, falling
  back to **GStreamer**'s own Qt video sink (`qml6glsink`) where it isn't — currently the
  Flatpak build, with no extra dependency beyond what Hop-tunes already uses for music.
  Both engines auto-load subtitles (embedded tracks and same-name `.srt`/`.ass` sidecar
  files) and remember a resume position. See [`SPEC.md`
  §5b](SPEC.md#5b-video-modern-resolutions-including-4k) for exactly what's verified —
  notably, the GStreamer path's on-screen rendering was checked end to end (a real video,
  visibly playing); the libmpv path's render code follows mpv's documented API but
  couldn't be checked against real GPU hardware or a real display.
- **Live library updates.** Folders are watched (inotify via `QFileSystemWatcher`,
  debounced ~1.5 s), so a song or video dropped into a watched folder appears without a
  manual rescan. Purely local — no network involved.

### Removed
- The planned optional MusicBrainz/Cover Art Archive lookup (`SPEC.md` §6) was dropped
  before being built: it doesn't fit an offline-only player, opt-in or not.
- The planned podcasts feature (RSS/OPML subscriptions, `SPEC.md` §8) is dropped for the
  same reason, before being built: it was the only thing in the spec that needed network
  access at all, and that doesn't fit an always-offline player. Collection's sub-pivots
  are now just music and videos.

## [1.0.0] - 2026-10-15

First release, feature complete.

> **Download at your own risk.** Hop-tunes 1.0 passes its automated test suite on 16 Linux
> distributions, but it has not yet been tested by the developer on real hardware. If you
> choose to try it, you do so at your own risk. Running it in a virtual machine is recommended.
> See [which distros it runs on](https://github.com/theStyleWithin/Hop-tunes/blob/main/docs/COMPATIBILITY.md).

### Added
- **Local profiles** instead of accounts: a "who's listening?" picker, optional PIN (a privacy
  curtain, not security), colour and picture per profile, guest mode that saves nothing.
- **Playlists**: manual playlists (drag to reorder), smart playlists with a rule builder, and
  built-in lists: hearted, most played, recently added, never played.
- **Import and export**: `.m3u`, `.m3u8`, `.pls`, `.xspf` and Zune `.zpl`/`.wpl` playlists
  (even ones made on Windows); export as `.m3u8` with relative paths.
- **Quickplay**: pinned albums, artists and playlists, recently played, new albums, and an
  offline smart DJ.
- **Instant search** across titles, artists, albums and genres (case- and accent-insensitive).
- **Hearts and play counts** per profile.
- **Playback**: crossfade (0–12 s; albums stay gapless), even volume with ReplayGain (per song
  or per album), shuffle, repeat all or one, play next, add to queue.
- **Now Playing**: an up-next list you can reorder, controls that fade while you listen.
- **Themes**: dark, light, or match the system; smooth transitions with a "reduce motion" option.
- **Open files** from a file manager or the command line; a second launch reuses the open window.
- `--help` and `--version`, a man page, and an About section with keyboard shortcuts.
- **Packages**: Flatpak, AUR (`hop-tunes`, `hop-tunes-git`) and the portable AppImage.

- **Release kits** for AUR and Flathub publishers, verified by real `makepkg`/`namcap` and
  `flatpak-builder`/`flatpak-builder-lint` before every release.

### Fixed
- Building against Qt 6.4 (Ubuntu 24.04, Debian system Qt).
- A damaged track index no longer stops Hop-tunes from starting (it is set aside and
  rebuilt); a damaged profile database is set aside and started afresh.
- Junk entries in damaged or binary playlist files are ignored.

## [0.1.0] - 2026-10-14

First preview: library scanning, gapless playback, artists/albums/songs, cover art, Now
Playing, media keys (MPRIS) and the portable AppImage.

[1.3.1]: https://github.com/theStyleWithin/Hop-tunes/releases/tag/v1.3.1
[1.3.0]: https://github.com/theStyleWithin/Hop-tunes/releases/tag/v1.3.0
[1.2.0]: https://github.com/theStyleWithin/Hop-tunes/releases/tag/v1.2.0
[1.1.0]: https://github.com/theStyleWithin/Hop-tunes/releases/tag/v1.1.0
[1.0.0]: https://github.com/theStyleWithin/Hop-tunes/releases/tag/v1.0.0
[0.1.0]: https://github.com/theStyleWithin/Hop-tunes/commits/main
