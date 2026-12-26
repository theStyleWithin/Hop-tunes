# Hop-tunes: Product & Technical Spec

**Status:** v1.1.0 shipped (M7: video + live library updates) · **Date:** 2026-10-16 · **Platform:** Linux first

Hop-tunes is a simple, fast, local-first music player for Linux. Its organisation and feel are inspired by how the Zune desktop software *worked*: calm, typography-led, seamless. It has **no online accounts, no store and no device sync**. Several people can share one install, each with their own private local profile and library.

---

## 1. Goals and non-goals

### Goals
1. **A great music player first.** Gapless playback, fast library browsing, clean organisation.
2. **No login required, ever.** Nothing in the app needs an internet account, and the app works fully offline. The exceptions to "offline" are the optional **apps** (off until you switch them on in settings), starting with the Kick viewer, and the optional **SteamGridDB cover picker** on the game shelf (off until allowed, with the person's own key, which is kept in a file of its own and sent only to SteamGridDB): anything that uses the internet says so, asks before it connects, contacts only the sites it lists, and only while it is open, all through one gateway (`src/net`). Signing in anywhere is optional and never needed.
3. **Local profiles.** Multiple people on one computer each get their own profile with their own library view, playlists, play history, ratings and settings. Profiles are created inside the app and are independent of the operating system's user accounts.
4. **Zune-inspired UX, original implementation.** Reproduce the *behaviour* and *organisation* (pivots, collection layout, Now Playing, Quickplay) with original code, art and branding.
5. **Linux-native.** Feels at home on KDE and GNOME. Packaged as Flatpak and AppImage, with an AUR package for Arch/CachyOS.

### Non-goals (explicitly removed from the Zune concept)
| Removed | Why |
|---|---|
| Zune / Microsoft / Windows Live sign-in | The core design principle: no accounts |
| Marketplace, Zune Pass, rentals, purchases | The services are gone, and selling content is out of scope |
| Zune Social, friends, cards | Needs a server and accounts |
| Zune / KIN / Windows Phone device sync, MTPZ | Removed to stay simple and avoid MTPZ legal issues (may be revisited as a separate plugin later, see §10) |
| Telemetry or "phone home" of any kind | Privacy (the opt-in Kick app contacts only kick.com's own sites, and only because you opened it) |
| Microsoft trademarks, logos, fonts, sounds, art | Legal: see §9 |

---

## 2. Users and scenarios

- **Solo listener:** opens the app and their library is just there. No setup beyond picking a music folder.
- **Shared family PC / Steam Deck:** three people use the same machine and OS account. Each picks their profile at launch and sees their own playlists, recently played, ratings and Quickplay.
- **Private listener:** wants their profile hidden behind a PIN so siblings can't browse their history.
- **Big-library collector:** 50k+ tracks on an external drive. Needs fast scanning, a drive that may be offline, and correct album-artist and compilation handling.

---

## 3. Local profiles (replaces Zune sign-in)

### 3.1 Concept
A **profile** is a local, offline container for one person's listening world. It is *not* an identity, *not* tied to an email address, and never leaves the machine.

### 3.2 Behaviour
- **First run:** the "Create your profile" screen asks for a name (required), a colour accent and an avatar picture (optional, picked from bundled original art or a local image), and the music folder(s) to watch.
- **Launch:**
  - With one profile, it opens straight into it. No picker.
  - With two or more, a profile picker shows big tiles (name, avatar, accent colour), plus "Add profile".
- **Optional PIN** per profile (4–8 digits). This is a **privacy curtain, not security**: it stops casual browsing, but anyone with access to the OS account can read the files. The UI says so plainly. An optional "encrypt this profile" mode is a later milestone (§11).
- **Switching** profiles from the top bar never needs a restart. Playback stops on switch.
- **Removing** a profile deletes only that profile's data (playlists, history, settings). It **never** deletes music files.
- **Guest mode:** a temporary profile that keeps no history and is wiped on exit.

### 3.3 What is per-profile vs shared
| Data | Scope | Notes |
|---|---|---|
| Watched folders | Per profile | Two profiles may watch the same folder |
| Track index (tags, durations, file paths) | **Shared cache**, keyed by file | Avoids scanning the same files twice |
| Artwork cache | Shared | Content-addressed by hash |
| Playlists, smart playlists | Per profile | |
| Play counts, last played, skips, ratings, "hearts" | Per profile | |
| Quickplay pins, history | Per profile | |
| Settings (theme, accent, EQ, crossfade, ReplayGain, layout) | Per profile | |
| Album cover/title overrides, manual song order | Per profile | A profile's own edits — never seen by another profile sharing the same install |

A profile only *sees* tracks that live under its own watched folders, even though the index is shared.

### 3.4 Storage layout (XDG)
```
$XDG_DATA_HOME/hop-tunes/            (~/.local/share/hop-tunes)
├── shared/
│   ├── index.sqlite                 track index: files, tags, audio properties
│   ├── games.sqlite                 game shelf index: Steam / GOG games and roms found in the chosen folders
│   └── art/<sha256>.jpg             artwork cache
└── profiles/
    ├── profiles.json                list: id, name, accent, avatar, has_pin, created
    └── <profile-uuid>/
        ├── profile.sqlite           play stats, hearts, history, playlists, quickplay pins
        ├── settings.json            watched folders (music, videos, games ...), volume; more settings as they land
        ├── game-covers/<sha1>.jpg   the cover pictures the user picked for games (copies, up to 600x900; never exported)
        └── avatar.png               256 px square, cropped from the picture the user picked
$XDG_CONFIG_HOME/hop-tunes/hop-tunes.conf   app-wide (Qt settings format)
$XDG_CACHE_HOME/hop-tunes/            cover art cache, thumbnails (safe to delete)
```
- PINs are stored in `profiles.json` as salted **PBKDF2-HMAC-SHA256** hashes
  (`pbkdf2-sha256$<iterations>$<salt>$<hash>`, 120 000 iterations), built from QtCore so the
  feature adds no dependency. A 4–8 digit PIN can be brute-forced by anyone who can read the
  file, whatever the hash, which is why the UI calls it a privacy curtain. After 5 wrong PINs
  the profile waits 30 s.
- `profiles.json` and `settings.json` are written atomically with `0600` permissions; profile
  folders are `0700`. Profile ids must be UUIDs, so a hand-edited file cannot point outside
  `profiles/`. An unreadable `profiles.json` is moved aside, never overwritten.
- **Upgrading from M1/M2:** the folders from the old app-wide setting are adopted by the first
  profile created, then the old setting is removed.
- Guest mode writes nothing to `profiles/`. It watches `~/Music`; files it scans still land
  in the shared index cache, which holds no personal data.

---

## 4. UX and organisation (Zune-inspired)

Hop-tunes takes the *organising ideas* that made Zune pleasant, not its assets:

### 4.1 Navigation model
- **Top pivots** in large lowercase type: **collection · now playing · quickplay · settings**.
- Collection has **sub-pivots**: **music · videos · games · pictures · audiobooks · ebooks · podcasts**. *v1 ships music*; **videos** follows in v1.1 (§5b); the others came later. **games** is a browse-only shelf of covers by system (Steam and GOG together as PC, roms by file type and folder name; Epic Games libraries are not scanned, other launchers' games are added by hand as Third-party PC); it reads file names to build the shelf, and starts a game only when its **play** button is pressed (Steam through its own address, programs and roms through the launcher: no shell, an absolute existing runnable file, a cleaned environment, commands kept on this device and never exported; not from inside Flatpak). On Android it can also list the games installed on the phone (opt-in, local only; Google Play ones under "Google Play", others under "Android"). Two displays (a profile setting): a **covers** wall, and a **bookshelf** with games on their spines, some leaning out to show their front cover.
- Inside music: **artists · albums · songs · genres · playlists**.
- Navigation is flat and text-led, with no toolbar clutter. Back/forward arrows sit top-left, and a persistent **mini player** sits along the bottom.

### 4.2 Collection: music
- The **three-pane browse** is the key Zune layout: *Artists* → *Albums by that artist* (art grid) → *Songs* on the selected album.
- Album view is a large art grid with title and artist under each tile. Sort by artist, title, year, date added.
- Song view is a dense list with columns # · title · artist · album · length · rating, sortable and configurable.
- An instant filter box searches as you type across artist, album and title.
- Multi-select, then right-click: play, play next, add to queue, add to playlist, edit tags, show in folder.
- An album's cover and title can be overridden manually (a picture picker under the art, a
  clickable title field) and its tracks dragged into a custom order live, even mid-playback.
  The *songs* list drags and reorders the same way. Both are per-profile (§3.3).

### 4.3 Now Playing
- Full-window view with a **mosaic of the artist's or library's album art** slowly drifting in the background, plus big type for title / artist / album.
- Up next: the queue is shown inline and can be reordered by drag. *(M5: drag the ≡ handle; click a song to jump to it, × to remove it.)*
- Minimal controls that fade out after inactivity. *(M5: after 3.5 s while playing; mouse or keys bring them back.)*

### 4.4 Quickplay (start page)
- **Pinned:** user-pinned albums, artists and playlists.
- **History:** recently played.
- **New:** recently added to the library.
- **Smart DJ:** pick an artist, and Hop-tunes builds an endless mix from the *local* library using tag similarity (genre, year), hearts and play history. No network. *(Built in M4: weighted sampling around the artist's genres and era, same artist spread apart, often-skipped songs played less, topped up automatically near the end of the queue. Co-occurrence in playlists is a later refinement.)*

> **Backlog (QoL, partly done):** *Pinned* now groups by kind (artists/albums/playlists — see
> PR #18) instead of one flat row. Still open: a dedicated *History* tab instead of a section
> on this page. A pinned-*videos* group is deferred until pinning a video exists at all (no
> `"video"` pin kind yet) — folded into the §5b video-playback fix below rather than tracked
> separately, since both land together once that's picked back up.

### 4.5 Visual language (original)
- Typography-first: large, light-weight sans-serif with generous whitespace. Use an open font (Inter, Selawik-style alternatives, Noto Sans), **not** Segoe/Zune Pro.
- Dark and light themes, plus a user-chosen accent colour per profile. *(M5: dark, light and "match system" (Qt 6.5+); in the light theme the accent is darkened so it stays readable as text.)*
- Motion: subtle slide-and-fade transitions between pivots (≤200 ms) and smooth kinetic scrolling. Respects the system "reduce motion" setting. *(M5: 180 ms slide-and-fade; "reduce motion" is a per-profile setting, as Linux desktops expose no common system flag for it.)*
- Original icon set and app logo. No Zune shapes or colours.

### 4.6 Mini player and system integration
- An always-visible bottom bar: art thumbnail, title/artist, play/pause/next/prev, seek bar, volume.
- **MPRIS2** support, so media keys, the KDE/GNOME media widgets and the Steam Deck overlay all work.
- System tray icon (optional) and desktop notifications on track change (optional).

---

## 5. Playback

| Feature | v1 | Notes |
|---|:-:|---|
| Formats: MP3, AAC/M4A, FLAC, ALAC, Ogg Vorbis, Opus, WAV, WMA | ✓ | Via GStreamer plugins |
| Gapless playback | ✓ | Must be seamless on albums. This is the signature feel |
| Crossfade (0–12 s, off by default) | ✓ | Disabled automatically within a continuous album. *Built in M5: a second playbin starts the next song and the two cross with an equal-power curve; consecutive tracks of one album stay gapless.* |
| ReplayGain (track/album), with tag fallback scanning | ✓ | *M5 uses the gain tags in the files (rgvolume + rglimiter, pre-amp ±15 dB, −6 dB for untagged songs). Scanning untagged files to compute their gain is left for a later release.* |
| 10-band EQ + presets | v1.1 | Per profile |
| Shuffle, repeat one/all, queue, play next | ✓ | *Shuffle keeps the playing song and restores the original order when switched off; repeat and shuffle are also controllable from desktop media widgets (MPRIS LoopStatus/Shuffle).* |
| Resume position for long tracks / audiobooks (`.m4b`) | v1.1 | |

---

## 5b. Video (modern resolutions, including 4K) ✅ M7

> **The main bug is confirmed fixed on real hardware** (Steam Deck, CachyOS Handheld
> Edition): video wasn't playing at all after v1.2.0's locale fix — black/frozen screen, no
> picture or audio, no visible error. Root cause: `MpvVideoItem::setResumePosition()` was a
> plain C++ method missing `Q_INVOKABLE`, so `VideoPlayerView.qml`'s call to it (the very
> first thing it does on every video open) threw `TypeError: ... is not a function` and
> silently aborted before the video ever loaded — never surfaced as an error since it's a QML
> console warning, not something routed through `surface.error`. **A second bug, found from
> that same hardware test, is also confirmed fixed on real hardware:** video rendered upside
> down (`MPV_RENDER_PARAM_FLIP_Y` was `1`; mpv's own Qt Quick render-API example uses `0` for
> this exact `QQuickFramebufferObject` integration). Covered by the regression test in
> `test_ui.cpp` (`mpvVideoItemQmlInvokableMethods`) and a real (software-GL) end-to-end
> harness outside the test suite — see `MpvVideoItem.h`'s header comment. Ships as v1.3.1. A
> `"video"` Quickplay pin kind and pinned-videos group (§4.4) remain deferred, unrelated to
> this fix.
> **Backlog (QoL, not started) — noted 2026-10-17 after v1.3.1 shipped:**
> - Video player controls are missing fast-forward/rewind (skip) buttons.
> - Video player has no volume control — only play/pause and stop.
> - Collection's video thumbnails don't match the frame a file manager shows for the same
>   file. Music's cover art is correct; videos aren't.
> - Add a file-based art/thumbnail picker for videos, matching the one music albums already
>   have in Collection (per-profile album override), even though a video's thumbnail isn't
>   strictly required the way album art is — for consistency and to cover the mismatch above.
> - The pinned-videos Quickplay group noted just above is still part of this backlog too.

*Implementation status: built and tested — probing, scanning, thumbnails, resume
persistence, and both playback engines' load/play/pause/seek/subtitle logic, all with
unit tests. Two engines exist, chosen at build time and reported at runtime as
`hop.videoEngine` ("mpv" | "gstreamer" | "none"):
- **libmpv** (`MpvCore`/`MpvVideoItem`), the primary engine — the spec's original choice,
  richer subtitle styling (ASS/SSA), `hwdec=auto-safe`. Its render-thread glue follows
  mpv's documented render API precisely, but that on-screen render path could **not** be
  exercised in the sandbox this was built in (no GPU, no attached display) — "follows the
  docs" and "proven on real hardware" are different claims, and the performance targets
  below are the spec's design goals, not measured results.
- **GStreamer** (`GstVideoPlayer`/`GstVideoSurfaceView.qml`, via gst-plugins-good's
  `qml6glsink` + gst-plugins-base's `glsinkbin` — ordinary GStreamer plugins, no new kind
  of dependency), the fallback used when libmpv isn't available (`HOPTUNES_HAVE_MPV` off
  — currently the Flatpak build; see its manifest's comment on whether the KDE runtime
  actually ships those two plugins). Unlike the mpv path, this one **was** verified with
  real on-screen rendering end to end (software GL via llvmpipe under Xvfb in that same
  sandbox — a real frame of a real test video, visibly advancing; see the commit history
  for how) — more than the mpv path's render code can currently claim.
- **Neither** (`hop.videoEngine === "none"`): the Videos grid still scans, probes and
  lists files; opening one shows a plain "no video engine is available" message instead
  of a crash.

One deliberate deviation from this section as originally written: audio and video do
**not** share one literal C++ `PlaybackEngine` interface — three engines now (GStreamer
`Player` for music, libmpv, GStreamer-via-qml6glsink for video) stay fully separate,
unified only where the UI actually needs one shared idea (MPRIS, the App-level API,
VideoPlayerView.qml's property surface), which was simpler and lower-risk than forcing a
shared abstraction over unrelated native APIs. Deferred, not built: chapters on the seek
bar, a per-profile default subtitle language (each engine's own auto-selection is used
instead), an explicit 5.1/7.1 downmix control (each engine's audio output handles this on
its own), and the optional Jellyfin-folder note below.*

Zune 4.8 (built August 2011, codename "Dorado") is a **32-bit** app with its **own bundled 2011-era decoders** (`ZuneH264Dec.dll`, `ZUNEMP4SDECD.dll`, `ZuneDXVA2.dll`, `ZuneEvr.dll`), and it ignores the system's codecs. That explains why it falls over on modern HD/4K files. It wasn't built for:
- **H.264 at 4K** (High profile, level 5.1/5.2), which is beyond what 2011 PC media players were tuned for;
- **HEVC/H.265, VP9 or AV1**, the codecs most 4K files actually use. Zune has no decoder for them at all;
- **10-bit / HDR** video;
- the memory that 4K frame buffers need, inside a 32-bit process.

*(This is an informed reading of the bundled components and their build dates, not a measured crash analysis.)*

Hop-tunes avoids all of this by using maintained, modern media engines instead of shipping its own decoders.

### Requirements
| Feature | Target |
|---|---|
| Resolutions | SD → 1080p → **1440p → 4K (3840×2160) → 8K** where the hardware allows |
| Codecs | H.264, **HEVC/H.265, VP9, AV1**, MPEG-4 Part 2, VC-1/WMV (legacy Zune-era files), MPEG-2 |
| Containers | MKV, MP4/M4V, WebM, MOV, AVI, WMV/ASF, TS |
| Bit depth / HDR | 8- and 10-bit; HDR10 / HLG with tone-mapping to SDR displays; HDR passthrough when the compositor supports it (KDE Plasma 6 HDR) |
| Frame rates | Up to 60 fps (120 fps where supported); frame-accurate seeking |
| **Hardware decoding** | **VA-API** (AMD / Intel, including Steam Deck), **NVDEC** (NVIDIA), **Vulkan Video** where available, with automatic, safe fallback to software decoding |
| Audio tracks | Multiple tracks, selectable; 5.1/7.1 downmix to stereo |
| Subtitles | SRT, ASS/SSA (styled, common for anime), PGS, embedded MKV subtitle tracks; per-profile default language |
| Resume | Per-profile resume position for each video |
| Chapters | MKV/MP4 chapters shown on the seek bar |

### Engine
- **Video playback uses `libmpv`**, embedded in the Qt/QML window through mpv's render API (OpenGL or Vulkan). mpv is the most battle-tested open-source video engine on Linux: it handles 4K/HDR, hardware decoding (`hwdec=auto-safe`), every subtitle format and odd files, and it is LGPL/GPL-licensed.
- **Music keeps the GStreamer engine** (§5), which is tuned for gapless, ReplayGain and library playback. Both engines sit behind one `PlaybackEngine` interface, so the UI (mini player, MPRIS, Now Playing) treats audio and video the same way.
- No bundled decoders. Codecs come from the system's FFmpeg/GStreamer, so the app gets new formats with OS updates (Flatpak: via the FFmpeg runtime extension).

### Performance targets
- **4K HEVC 10-bit at 60 fps** plays with **<15% CPU** on any GPU with a hardware decoder for it, such as the Steam Deck APU or AMD RDNA2+.
- Starting a 4K file takes **<1 s** to the first frame from local SSD storage.
- When the GPU can't decode a codec in hardware (for example AV1 on older GPUs), Hop-tunes falls back to software decoding and shows a small "software decoding" hint instead of crashing.

### Library side
- The **Videos** pivot lists items by type: movies, shows (series → season → episode, from folder names or filename patterns), music videos and other.
- Thumbnails come from a frame grab, cached in `$XDG_CACHE_HOME`.
- Video metadata is probed at scan time via GStreamer's `GstDiscoverer` (resolution, codec, duration; HDR is a heuristic — a BT.2020 colorimetry hint in the negotiated caps, not a full transfer-function check). Badges like **4K · HDR · HEVC** appear on the tiles.
- Optional: point a Videos folder at the same library you already serve with Jellyfin. Hop-tunes only reads the files and never modifies Jellyfin's data.

---

## 6. Library

- **Sources:** one or more local folders per profile, including removable or network drives. Missing drives show tracks greyed-out rather than deleting them.
- **Scanning:** an initial scan in a background thread, then live updates through inotify. Target: index 10k tracks in under 60 s on an SSD.
- **Tags:** read via TagLib (ID3v1/v2, Vorbis comments, MP4 atoms, APE, ASF/WMA). Handles album artist, compilations, disc numbers, and sort tags (`ALBUMARTISTSORT`, …).
- **Artwork:** embedded art, then `cover.jpg`/`folder.jpg` in the folder, then a placeholder tile generated from album name + accent colour.
- **Tag editing:** single and bulk edit, written back to the files (with a confirmation dialog), or stored only in Hop-tunes (a per-profile override, so the files stay untouched).
- **Import:** `.m3u` / `.m3u8` / `.pls` / `.xspf` playlists, and `.zpl` (Zune/WMP playlist XML) for people migrating from Zune.
- *Implementation note (post-M7):* folders are watched live via inotify (`QFileSystemWatcher`),
  debounced about 1.5 s after the last change, so a song or video dropped into a watched
  folder appears without a manual rescan. Purely local file-system notification — no
  network, nothing "phoned home" — the same offline guarantee as everything else here. A
  manual "rescan" action remains for drives that were offline when something changed.

---

## 7. Playlists

- Manual playlists, reordered by dragging the ≡ handle (M5) or with "move up / down" in the song menu.
- **Smart playlists:** rule builder (genre is …, rating ≥ …, added in last N days, play count < …, etc.), live-updating.
- Auto lists: Most played, Recently added, Never played, Hearted.
- Export to `.m3u8` with relative paths.
- *Implementation notes (M4):* playlists, stats, history and pins live in each profile's
  `profile.sqlite`, keyed by file path so they survive a rebuilt index. Imported playlists
  are matched to the library by exact path, by path relative to the playlist, then by
  trailing `artist/album/file`, so a Zune `.zpl` written on Windows (`C:\Users\…\Zune\…`)
  still finds the same songs on Linux. A play counts after half the song (or 4 minutes);
  moving on before 1 s is ignored, after that it counts as a skip. Search is an in-memory,
  accent- and case-insensitive word match over title, artist, album artist, album and genre
  (fast enough for tens of thousands of songs; FTS5 stays an option if libraries outgrow it).

---

## 8. Architecture

### 8.1 Recommended stack
| Layer | Choice | Why |
|---|---|---|
| UI | **Qt 6 + QML** | Fluid animation and typography-heavy layouts are natural in QML. Native on KDE/CachyOS, good on GNOME, works on Steam Deck |
| Core | **C++20** (or Rust with cxx-qt, see open questions) | Performance for big libraries |
| Playback (music) | **GStreamer 1.x** (`playbin3`) | Gapless, ReplayGain, broad format support |
| Playback (video) | **libmpv** (render API in QML) | 4K/HDR, hardware decoding, every subtitle format |
| Tags | **TagLib 2** | Mature, all formats |
| Database | **SQLite** (WAL mode) + FTS5 for search | Fast, embedded, zero config |
| Desktop integration | MPRIS2 over D-Bus, XDG dirs, inotify | |
| Packaging | Flatpak (Flathub), AppImage, AUR | |
| Licence | **REE 2.0** (`LicenseRef-REE-2.0`) | Permissive, AI use explicitly allowed; the LGPL libraries (Qt, GStreamer, TagLib) stay under their own terms |

### 8.2 Modules
```
hop-tunes/
├── src/core/        profiles, settings, paths, PIN hashing
├── src/library/     scanner, watcher, tag reader, index DB, artwork cache, search
├── src/playback/    PlaybackEngine interface; GStreamer (music) + libmpv (video) backends; queue, gapless, ReplayGain
├── src/playlists/   manual + smart playlist engine, import/export (m3u, xspf, zpl)
├── src/smartdj/     local similarity mixer
├── src/mpris/       D-Bus MPRIS2 service
├── src/ui/qml/      pivots, views, mini player, theme
├── assets/          original icons, fonts (OFL), placeholder art
└── tests/
```

### 8.3 Core data model (simplified)
```
shared/index.sqlite
  track(id, path UNIQUE, mtime, size, duration_ms, codec, bitrate, sample_rate,
        title, artist, album_artist, album, disc, track_no, year, genre,
        compilation, rg_track_gain, rg_album_gain, art_hash)
  track_fts(title, artist, album, album_artist)        -- FTS5

profiles/<id>/profile.sqlite
  folder(path)
  stats(track_id, play_count, skip_count, last_played, rating, hearted)
  tag_override(track_id, field, value)
  playlist(id, name, kind{manual,smart}, rules_json, created)
  playlist_item(playlist_id, pos, track_id)
  quickplay_pin(kind{album,artist,playlist}, ref, pos)
  history(track_id, played_at)
```

---

## 9. Legal and clean-room rules

Hop-tunes is an **independent, original program**. It is inspired by how Zune behaved, and contains no Zune code or assets.

1. **Behaviour, not code.** Features and layouts are specified from *using* the Zune software and from public screenshots and reviews, and written down in plain language (this spec). Nobody copies, translates or paraphrases Microsoft code. Nothing from decompilers or disassemblers is used.
2. **No Microsoft assets.** No binaries, resources, images, sounds, fonts (Segoe, Zune Pro), UI markup or strings from Zune.
3. **No trademarks.** "Zune" appears only in docs as a factual reference ("inspired by Zune"). It is never in the app name, logo, UI or store listing, and the app never suggests Microsoft endorsement.
4. **Interoperability is fine.** Reading formats users already own (`.zpl` playlists, WMA files via GStreamer) uses public or widely documented formats.
5. **The teardown research** in `zune-teardown/` is reference documentation only. Hop-tunes code must not depend on it.
6. **Original visual design.** Inspired-by is fine; trace-overs are not. Draw icons and logo from scratch.

*This is a project guideline, not legal advice.*

---

## 10. Possible future (out of scope for v1)
- Optional "sync to a folder / generic MTP player / phone" through a plugin (plain MTP via libmtp, **no** MTPZ).
- Encrypted profiles (SQLCipher + key from PIN).
- Local network sharing (DLNA server) for TVs and consoles.
- Last.fm / ListenBrainz scrobbling as an *optional* plugin (that would be the only login, user-initiated and off by default).
- **Audiobooks, pictures, ebooks and podcasts as new Collection sections: built (M8).** Each
  has its own per-profile folder list and its own "choose a folder" button, one shared index
  (`sections.sqlite`, table keyed by kind + path) and one incremental scanner, so none of the
  older music/video scan paths are touched. Pictures: thumbnail grid and a full-window viewer
  with a slideshow. Audiobooks and podcasts: local files only (no RSS or network), played by
  the normal player with a per-profile resume position (reusing the per-path resume table the
  video player uses) and played/unplayed marks; podcasts group by show. Ebooks: EPUBs open in a
  built-in reader (own zip reader on zlib, reading order from the package file, chapters as Qt
  rich text); PDFs open in the system viewer rather than adding a PDF rendering dependency.
  Not done and possible later: EXIF/zoom for pictures, chapter navigation inside an audiobook
  file, EPUB styling beyond plain text, in-app PDF.
- **Next up (requested 2026-10-29): Windows and Android builds.** Windows: an **installer** and a
  **portable exe** (no install, runs from any folder, keeps its data beside it or in the user
  profile). Android: a native app with the UI revised for touch. Both build on the same Qt/QML
  core; decisions to make first: how the Windows build gets GStreamer, libmpv and TagLib (MSYS2 or
  vcpkg), code signing, the MPRIS desktop integration (Linux only, needs a Windows media-session
  equivalent), and storage access on Android (scoped storage vs. "point at any folder"). The
  Android item below has the longer reasoning.
- **Short-term stretch goal: Android port.** Same local-only, always-offline vision, with the
  UI revised for touch and mobile screens rather than ported as-is. Qt/QML, GStreamer and
  libmpv all have working Android ports already, and sideloading/F-Droid distribution fits
  the "no store gatekeeping" ethos. iOS is not planned alongside this: GStreamer/libmpv are
  LGPL/GPL, which is in tension with App Store distribution terms, and Android's storage
  model (scoped storage vs. "point at any folder") already means this is closer to a second
  product sharing core library/profile logic than a straight UI port.
- **Long-term stretch goal: a free Steam listing**, mainly for Steam Deck users to launch from Gaming
  Mode without dropping into Desktop Mode — not for storefront discovery, which doesn't
  suit a free utility. One-time $100 Steam Direct fee (non-refundable for a free app, since
  that fee is normally recouped from revenue); Valve's 30% cut doesn't apply with no sales.

---

## 11. Milestones

| Milestone | Scope | Done when |
|---|---|---|
| **M0: Skeleton** | Repo layout, CMake, Qt/QML window, CI (GitHub Actions), licence | Empty app builds and runs in CI |
| ✅ **M1: Play a folder** | Scanner + index DB + GStreamer gapless playback + song list | Can pick a folder and play an album gaplessly |
| ✅ **M2: Collection** | Artists/albums/songs pivots, art grid, cover art, mini player, MPRIS. *Search moved to M4.* | Daily-driver usable for one person |
| **M3: Profiles** ✅ | Profile create/pick/switch/delete, PIN, per-profile settings, guest mode (per-profile stats arrive with play history in M4) | Two people can share one install without seeing each other's data |
| **M4: Playlists & Quickplay** ✅ | Manual + smart playlists, auto lists, import m3u/m3u8/pls/xspf/zpl/wpl, export m3u8, Quickplay pins/history/new, smart DJ, instant search, hearts and play counts per profile, play next / add to queue | — |
| **M5: Now Playing & polish** ✅ | Art mosaic, transitions, themes/accents, ReplayGain, crossfade; also repeat/shuffle, volume in the mini player, drag reordering, idle-fading Now Playing controls | Feels "seamless" |
| **M6: Ship 1.0** ✅ | Flatpak, AppImage, AUR, user docs; also man page, third-party notices, About section, opening files with single-instance hand-off, tagged releases | Published as v1.0.0 |
| **M7: Video** ✅ | libmpv engine, Videos pivot, scanning/probing/thumbnails, subtitles, resume, `hwdec=auto-safe` | Builds, passes its tests, and runs — see §5b's implementation note for what's verified on real hardware vs. not. Shipped as v1.1.0 |
| Future (unscheduled) | EQ, tag editing write-back | — |

---

## 12. Open questions

- *Known GStreamer issue (found in M5 testing):* with GStreamer 1.24's playbin3 and an audio
  output running faster than real time (a test-only setup), skipping at the exact moment of a
  gapless hand-off can deadlock inside GStreamer. It did not happen in 30 back-to-back
  real-time runs on either engine. If it is ever seen with real audio, setting
  `HOPTUNES_PLAYBIN=playbin` switches to the classic engine.
1. C++ or Rust (cxx-qt) for the core?
2. Should a PIN be required to *delete* another profile?
3. Should profiles be able to **share** a playlist (read-only link between profiles)?
4. Name and logo: keep "Hop-tunes"? Logo direction?
5. Steam Deck: is a controller-friendly "couch mode" layout worth putting into v1?
