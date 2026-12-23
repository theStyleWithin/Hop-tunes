// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// collection › music: artists (three panes, design/screens/4), albums grid, songs list.
Item {
    id: root
    signal addFolderRequested()
    signal openAiSettings()
    signal addVideoFolderRequested()
    signal addVideoCategoryFolderRequested(string category)
    signal addSectionFolderRequested(string kind)
    signal addGamesFolderRequested()
    property string mode: ["albums", "songs", "playlists"].indexOf(String(initialView)) >= 0 ? String(initialView) : "artists"
    property string collectionTab: "music"   // music | videos | games | pictures | audiobooks | ebooks | podcasts | apps (spec §4.1; apps: desktop only for now)
    function showArtists() { mode = "artists"; collectionTab = "music" }

    TrackMenu {
        id: menu
        property var playFn: null
        onPlayRequested: if (playFn) playFn()
        onNewPlaylistRequested: function (paths) { prompt.pendingPaths = paths; prompt.ask("new playlist", "", "create") }
    }
    NamePrompt {
        id: prompt
        property var pendingPaths: []
        onAccepted: function (name) { var k = hop.createPlaylist(name, pendingPaths); pendingPaths = []; if (k) hop.selectPlaylist(k) }
    }
    // Fixing artist names the scan got wrong: merge into another artist, rename, drag an album onto an artist.
    // an app opened from the apps tab runs inside this page, over the tabs; leaving the collection closes it
    AppHost {
        id: appHost
        anchors.fill: parent
        z: 50
        onLeave: root.collectionTab = "apps"
    }
    readonly property bool appSearchable: appHost.canSearch
    readonly property bool appSearching: appHost.searching
    readonly property bool appTheatre: appHost.theatre
    readonly property Item appVideoSlot: appHost.appVideoSlot
    readonly property bool appActive: appHost.active
    Later { id: later }
    function openGameByPath(path) { collectionTab = "games"; later.run(function () { gamesView.openPath = path }) }
    // by voice: turn a page of the open book or move to another picture of the open album; "close the book / picture" closes what is open
    function voiceStep(a) {
        const d = a.dir === "next" ? 1 : -1
        if (ebookReader.visible) { ebookReader.turnPage(d); return true }
        if (pictureViewer.visible) { pictureViewer.step(d); return true }
        return false
    }
    function voiceClose(what) {
        if (ebookReader.visible && what !== "picture") { ebookReader.close(); return true }
        if (pictureViewer.visible && what !== "book") { pictureViewer.close(); return true }
        if (appHost.active) { appHost.close(); return true }
        return false
    }
    function openApp(id) { root.collectionTab = "apps"; appHost.open(id) }
    readonly property string appNowTitle: appHost.nowPlayingTitle
    readonly property string appNowSub: appHost.nowPlayingSub
    function appSearch() { return appHost.search() }
    onVisibleChanged: if (!visible) appHost.close()
    // switching apps off in settings takes the tab away (and an app that is open with it)
    Connections {
        target: hop
        function onNotesyEnabledChanged() { if (!hop.notesyEnabled && root.collectionTab === "ai") root.collectionTab = "music" }
        function onAppsEnabledChanged() { if (!hop.appsEnabled) { appHost.close(); if (root.collectionTab === "apps") root.collectionTab = "music" } }
    }
    MergeArtistDialog {
        id: mergeDialog
        onDone: function (text, undo) { root.say(text, undo) }
    }
    NamePrompt {
        id: renameArtistPrompt
        property string artist: ""
        onAccepted: function (name) {
            const exists = hop.artistExists(name) && name.toLowerCase() !== artist.toLowerCase()
            if (exists) { mergeDialog.confirm(artist, name); return }   // an existing name is a merge: show who takes over
            const r = hop.renameArtist(artist, name)
            root.say(r === "" ? "renamed \u201c" + artist + "\u201d to \u201c" + name + "\u201d" : r, r === "" ? { from: artist, ref: "" } : null)
        }
    }
    property var undoMerge: null
    function say(text, undo) { mergeNote.text = text; undoMerge = undo; mergeNoteTimer.restart() }
    function dropAlbumOn(artist) {
        const r = hop.moveAlbumToArtist(dragGhost.ref, artist)
        say(r === "" ? "moved \u201c" + dragGhost.title + "\u201d to \u201c" + artist + "\u201d" : r, r === "" ? { from: "", ref: dragGhost.ref } : null)
    }
    function dropSongOn(artist) {   // one song dragged from an album onto an artist: it goes under that artist, keeping its album's title
        const song = dragGhost.ref
        const r = hop.moveSongToArtist(song, artist)
        say(r === "" ? "moved \u201c" + dragGhost.title + "\u201d to \u201c" + artist + "\u201d" : r, r === "" ? { from: "", ref: "", song: song } : null)
    }
    function dropOn(artist) { if (dragGhost.kind === "song") dropSongOn(artist); else dropAlbumOn(artist) }
    // what follows the pointer while an album is dragged onto an artist in the list
    Rectangle {
        id: dragGhost
        objectName: "dragGhost"
        property string ref: ""        // an album's ref, or a song's path
        property string title: ""
        property string kind: "album"  // "album" or "song"
        visible: Drag.active
        z: 100; width: Math.min(220, ghostLabel.implicitWidth + 24); height: 34
        color: Theme.panel; border { width: 2; color: Theme.accent }
        Drag.active: false; Drag.keys: [kind]; Drag.hotSpot.x: width / 2; Drag.hotSpot.y: height / 2
        Label { id: ghostLabel; anchors.centerIn: parent; text: dragGhost.title; color: Theme.text; elide: Text.ElideRight
                width: Math.min(implicitWidth, 196); font { family: Theme.font; pixelSize: Theme.fs(15) } }
    }
    // a short note after a merge or move, with the way back
    Rectangle {
        id: mergeNote0
        objectName: "mergeNote"
        visible: mergeNoteTimer.running
        z: 90
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 24 }
        width: Math.min(parent.width - 32, mergeNote.implicitWidth + undoBtn.implicitWidth + 56); height: 48
        color: Theme.panel; border { width: 1; color: Theme.line }
        RowLayout {
            anchors { fill: parent; leftMargin: 16; rightMargin: 10 }
            spacing: 14
            Label { id: mergeNote; Layout.fillWidth: true; elide: Text.ElideRight; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } }
            PlainButton {
                id: undoBtn
                objectName: "mergeUndo"
                visible: root.undoMerge !== null
                text: "undo"
                onClicked: { if (root.undoMerge) { if (root.undoMerge.song) hop.undoSongMove(root.undoMerge.song); else hop.unmerge(root.undoMerge.from, root.undoMerge.ref) } root.undoMerge = null; mergeNoteTimer.stop() }
            }
        }
    }
    Timer { id: mergeNoteTimer; interval: 9000 }
    // Per-profile album cover override (feature: "image" button under an album's art).
    // hop.selectAlbum() is called right before open() so selectedAlbumRef() names the right album.
    FileDialog {
        id: albumArtDialog
        title: "choose album cover"
        nameFilters: ["pictures (*.png *.jpg *.jpeg)"]
        onAccepted: hop.setAlbumArt(hop.selectedAlbumRef(), selectedFile)
    }
    function songMenu(paths, path, hearted, playFn, src, x, y) {
        menu.paths = paths; menu.heartPath = path; menu.hearted = hearted
        menu.pinKind = ""; menu.playlistRow = -1; menu.playFn = playFn
        menu.popup(src, x, y)
    }
    function albumMenu(paths, ref, label, playFn, src, x, y) {
        menu.paths = paths; menu.heartPath = ""; menu.pinKind = "album"; menu.pinRef = ref; menu.pinLabel = label
        menu.playlistRow = -1; menu.playFn = playFn
        menu.popup(src, x, y)
    }

    // phones: artists › albums › songs is one pane at a time (0 artists, 1 albums, 2 songs)
    property int phoneStep: 0
    AbstractButton {   // phones: the "+" button adds a folder to the videos category on show
        objectName: "videoAddFab"
        visible: root.phone && root.collectionTab === "videos" && !hop.guest && hop.videoDetailRow < 0
        anchors { right: parent.right; bottom: parent.bottom; rightMargin: 20; bottomMargin: 16 }
        width: 56; height: 56; z: 5
        onClicked: root.addVideoCategoryFolderRequested(hop.videoCategory)
        Accessible.name: "add a folder"
        background: Rectangle { radius: 16; color: Theme.accent }
        contentItem: Label { text: "+"; color: Theme.ink; font { family: Theme.font; pixelSize: 34 }
                             horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
    }
    readonly property bool phone: Theme.compact
    // One step back for the phone's back button. Anything open (a picture, a book, an album) closes first, then the
    // song / album / artist panes step back, then another tab returns to music. At the top of music nothing happens.
    function goBack() {
        if (appHost.active) { appHost.close(); return }
        if (pictureViewer.visible) { pictureViewer.close(); return }
        if (ebookReader.visible) { ebookReader.close(); return }
        if (root.collectionTab !== "music") {
            if (root.collectionTab === "games" && gamesView.detailOpen) { gamesView.closeDetail(); return }
            if (root.collectionTab === "pictures" && hop.pictureAlbum !== "") { hop.closePictureAlbum(); return }
            if (hop.sectionOpenSlot[root.collectionTab]) { hop.closeSlot(root.collectionTab); return }
            if (root.collectionTab === "videos" && hop.videoSlot !== "") { hop.closeVideoSlot(); return }
            root.collectionTab = "music"
            return
        }
        if (root.mode === "playlists") { if (playlistsPane.phoneStep > 0) playlistsPane.phoneStep = 0; return }
        if (root.mode === "genres") { if (genresPane.phoneStep > 0) genresPane.phoneStep = 0; return }
        if (root.phoneStep > 0) root.phoneStep = root.phoneStep - 1
    }
    // Phones: while the first scan runs and nothing is listed yet, only the title, the tabs, the scan note and the
    // pills are on screen. Without something to take the spare height the layout spreads them far apart, so a
    // spacer below keeps them together at the top. (forceScanning is for tests.)
    property bool forceScanning: false
    readonly property bool scanningEmpty: root.collectionTab === "music" && (root.forceScanning || (hop.librarySize === 0 && hop.scanning))
    onPhoneChanged: if (phone && mode === "artists") { mode = "albums"; phoneStep = 0 }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // phones: the collection tabs as scrolling pills
        Label {   // phones: the big light title, as in the mockups
            visible: root.phone && hop.videoDetailRow < 0
            text: "collection"
            color: Theme.strong
            font { family: Theme.font; pixelSize: 46; weight: Font.Light }
            Layout.leftMargin: Theme.pad; Layout.topMargin: 12
        }
        PillRow {
            visible: root.phone && hop.videoDetailRow < 0
            underline: true
            Layout.fillWidth: true; Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad; Layout.topMargin: 4
            namePrefix: "pillTab_"
            items: [["music", "music"], ["videos", "videos"], ["games", "games"]].concat(hop.sectionKinds.map(function (k) { return [k, k] })).concat(hop.appsEnabled ? [["apps", "apps"]] : []).concat(hop.netAppsBuilt && hop.notesyEnabled ? [["AI", "ai"]] : [])
            current: root.collectionTab
            onPicked: function (v) { root.collectionTab = v }
        }

        Label {
            visible: root.phone && (hop.scanning || root.forceScanning) && root.collectionTab === "music"
            text: hop.scanTotal > 0 ? "scanning " + hop.scanDone + " / " + hop.scanTotal : "scanning…"
            color: Theme.muted; font { family: Theme.font; pixelSize: 14 }
            Layout.leftMargin: Theme.pad
        }

        // music · videos
        RowLayout {
            visible: !root.phone
            Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad; Layout.topMargin: root.phone ? 6 : 14
            spacing: 28
            AbstractButton {
                id: musicTab
                visible: !root.phone
                objectName: "subTab_music"
                hoverEnabled: true
                onClicked: root.collectionTab = "music"
                contentItem: Label { text: "music"; color: Theme.tint("tabs", root.collectionTab === "music" ? Theme.accent : (musicTab.hovered ? Theme.text2 : Theme.dim), musicTab.x / 90, root.collectionTab === "music" || musicTab.hovered)
                                      font { family: Theme.font; pixelSize: Theme.fs(22) } }
                background: Item {}
            }
            AbstractButton {
                id: videosTab
                visible: !root.phone
                objectName: "subTab_videos"
                hoverEnabled: true
                onClicked: root.collectionTab = "videos"
                contentItem: Label { text: "videos"; color: Theme.tint("tabs", root.collectionTab === "videos" ? Theme.accent : (videosTab.hovered ? Theme.text2 : Theme.dim), videosTab.x / 90, root.collectionTab === "videos" || videosTab.hovered)
                                      font { family: Theme.font; pixelSize: Theme.fs(22) } }
                background: Item {}
            }
            AbstractButton {
                id: gamesTab
                visible: !root.phone
                objectName: "subTab_games"
                hoverEnabled: true
                onClicked: root.collectionTab = "games"
                contentItem: Label { text: "games"; color: Theme.tint("tabs", root.collectionTab === "games" ? Theme.accent : (gamesTab.hovered ? Theme.text2 : Theme.dim), gamesTab.x / 90, root.collectionTab === "games" || gamesTab.hovered)
                                      font { family: Theme.font; pixelSize: Theme.fs(22) } }
                background: Item {}
            }
            Repeater {
                model: hop.sectionKinds
                delegate: AbstractButton {
                    id: secTab
                    visible: !root.phone
                    required property string modelData
                    objectName: "subTab_" + modelData
                    hoverEnabled: true
                    onClicked: root.collectionTab = modelData
                    contentItem: Label { text: secTab.modelData; color: Theme.tint("tabs", root.collectionTab === secTab.modelData ? Theme.accent : (secTab.hovered ? Theme.text2 : Theme.dim), secTab.x / 90, root.collectionTab === secTab.modelData || secTab.hovered)
                                          font { family: Theme.font; pixelSize: Theme.fs(22) } }
                    background: Item {}
                }
            }
            AbstractButton {   // apps: small apps that are part of Hop-tunes (desktop for now)
                id: appsTab
                visible: !root.phone && hop.appsEnabled
                objectName: "subTab_apps"
                hoverEnabled: true
                onClicked: root.collectionTab = "apps"
                contentItem: Label { text: "apps"; color: Theme.tint("tabs", root.collectionTab === "apps" ? Theme.accent : (appsTab.hovered ? Theme.text2 : Theme.dim), appsTab.x / 90, root.collectionTab === "apps" || appsTab.hovered)
                                      font { family: Theme.font; pixelSize: Theme.fs(22) } }
                background: Item {}
            }
            AbstractButton {   // AI: chat with Notesy, who runs on this computer (desktop; off until settings > AI)
                id: aiTab
                visible: !root.phone && hop.netAppsBuilt && hop.notesyEnabled
                objectName: "subTab_ai"
                hoverEnabled: true
                onClicked: root.collectionTab = "ai"
                contentItem: Label { text: "AI"; color: Theme.tint("tabs", root.collectionTab === "ai" ? Theme.accent : (aiTab.hovered ? Theme.text2 : Theme.dim), aiTab.x / 90, root.collectionTab === "ai" || aiTab.hovered)
                                      font { family: Theme.font; pixelSize: Theme.fs(22) } }
                background: Item {}
            }
            Item { visible: !root.phone; Layout.preferredWidth: 20 }
            // instant search (spec §4.2)
            TextField {
                id: search
                objectName: "searchField"
                visible: hop.librarySize > 0 && root.collectionTab === "music"
                implicitWidth: 260
                Layout.fillWidth: root.phone
                placeholderText: "search"
                placeholderTextColor: Theme.dim
                color: Theme.text
                font { family: Theme.font; pixelSize: Theme.fs(16) }
                leftPadding: 34
                text: hop.searchText
                onTextEdited: searchDelay.restart()
                Keys.onEscapePressed: { text = ""; hop.searchText = "" }
                Accessible.name: "search your music"
                Timer { id: searchDelay; interval: 120; onTriggered: hop.searchText = search.text }
                // Typing breaks the text binding; keep the box in step when search is
                // cleared elsewhere (profile switch, "show in collection").
                Connections { target: hop; function onSearchChanged() { if (search.text !== hop.searchText) search.text = hop.searchText } }
                background: Rectangle {
                    implicitHeight: 38; color: Theme.panel
                    border { width: search.activeFocus ? 2 : 1; color: search.activeFocus ? Theme.accent : Theme.line }
                    Label { x: 11; anchors.verticalCenter: parent.verticalCenter; text: "⌕"; color: Theme.dim; font.pixelSize: Theme.fs(18) }
                }
                AbstractButton {
                    visible: search.text !== ""
                    anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    width: 26; height: 26
                    onClicked: { search.text = ""; hop.searchText = "" }
                    Accessible.name: "clear search"
                    contentItem: Label { text: "×"; color: Theme.muted; font.pixelSize: Theme.fs(20); horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    background: Item { }
                }
                EditMenu {}
            }
            Label {
                visible: hop.scanning && root.collectionTab === "music"
                text: hop.scanTotal > 0 ? "scanning " + hop.scanDone + " / " + hop.scanTotal : "scanning…"
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Label {
                visible: !hop.scanning && hop.librarySize > 0 && root.collectionTab === "music"
                text: hop.searchText !== "" ? hop.songs.count + " of " + hop.librarySize : hop.songs.count + (hop.songs.count === 1 ? " song" : " songs")
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Item { visible: !root.phone; Layout.fillWidth: true }
            // centred on this row but adding nothing to its height, so the tabs stay exactly where they were
            Item {
                visible: !root.phone
                Layout.preferredWidth: tabChip.implicitWidth; Layout.preferredHeight: 0; Layout.alignment: Qt.AlignVCenter
                ProfileChip { id: tabChip; anchors { right: parent.right; verticalCenter: parent.verticalCenter } }
            }
            Shortcut { sequences: ["Ctrl+F", "/"]; enabled: hop.profileReady && search.visible; onActivated: { root.mode = root.mode === "playlists" ? "songs" : root.mode; search.forceActiveFocus(); search.selectAll() } }
        }

        // ARTISTS · ALBUMS · SONGS · GENRES · PLAYLISTS
        PillRow {
            visible: root.phone && root.collectionTab === "music"
            Layout.fillWidth: true; Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad
            namePrefix: "pillMode_"
            items: [["albums", "albums"], ["artists", "artists"], ["songs", "songs"], ["genres", "genres"], ["playlists", "playlists"]]
            current: root.mode
            onPicked: function (v) { root.mode = v; root.phoneStep = 0 }
        }
        RowLayout {
            visible: !root.phone && root.collectionTab === "music"
            Layout.leftMargin: Theme.pad; Layout.topMargin: 10
            spacing: 24
            Repeater {
                model: [["ARTISTS", "artists"], ["ALBUMS", "albums"], ["SONGS", "songs"], ["GENRES", "genres"], ["PLAYLISTS", "playlists"]]
                delegate: AbstractButton {
                    id: tab
                    required property var modelData
                    objectName: "tab_" + modelData[1]
                    readonly property bool on: root.mode === modelData[1]
                    enabled: modelData[1] !== ""
                    onClicked: root.mode = modelData[1]
                    hoverEnabled: true
                    Accessible.role: Accessible.PageTab
                    Accessible.name: modelData[0].toLowerCase()
                    background: Item {}
                    contentItem: Label {
                        text: tab.modelData[0]
                        color: !tab.enabled ? Theme.faint : Theme.tint("subtabs", tab.on ? Theme.strong : (tab.hovered ? Theme.text2 : Theme.tabIdle), tab.x / 90, tab.on || tab.hovered)
                        font { family: Theme.font; pixelSize: Theme.fs(15); letterSpacing: 1 }
                        bottomPadding: 4
                        Rectangle { visible: tab.on; anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 2; color: Theme.accent }
                    }
                }
            }
        }

        // empty state
        ColumnLayout {
            visible: root.collectionTab === "music" && hop.librarySize === 0 && !root.scanningEmpty && !hop.scanning
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: Theme.pad; Layout.topMargin: 40
            spacing: 18
            Label {
                readonly property bool notConnected: hop.folders.length > 0 && hop.folders.every(function (f) { return hop.missingFolders.indexOf(f) >= 0 })
                text: hop.folders.length === 0 ? "add your music" : (notConnected ? "your music isn't connected" : "no songs found yet")
                color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(56); weight: Font.Light }
            }
            Label {
                text: hop.folders.length === 0
                      ? "pick a folder and hop-tunes will find your songs. nothing is uploaded anywhere."
                      : (hop.folders.every(function (f) { return hop.missingFolders.indexOf(f) >= 0 })
                         ? "the folder " + hop.folders.join(", ") + " can't be reached. if it is on an external drive, plug it in: your music comes back by itself, nothing is lost."
                         : "hop-tunes looked in " + hop.folders.join(", ") + " and found no audio files.")
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(18) }
                wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.maximumWidth: 640
            }
            Button {
                text: "choose a music folder…"
                onClicked: root.addFolderRequested()
                contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(18); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitHeight: 52; implicitWidth: 260; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
            }
            Item { Layout.fillHeight: true }
        }

        // no search hits
        ColumnLayout {
            visible: !root.scanningEmpty && root.collectionTab === "music" && hop.librarySize > 0 && hop.songs.count === 0 && root.mode !== "playlists" && root.mode !== "genres"
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: Theme.pad; Layout.topMargin: 40
            spacing: 12
            Label { text: "nothing matches \u201c" + hop.searchText + "\u201d"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(40); weight: Font.Light } }
            Label { text: "search looks at titles, artists, albums and genres."; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(16) } }
            Item { Layout.fillHeight: true }
        }

        VideosView {
            onAddFolderRequested: function (c) { root.addVideoCategoryFolderRequested(c) }
            visible: root.collectionTab === "videos"
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad; Layout.topMargin: 18
        }

        GamesView {
            id: gamesView
            visible: root.collectionTab === "games"
            onAddFolderRequested: root.addGamesFolderRequested()
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad; Layout.topMargin: 18
        }

        Repeater {
            model: hop.sectionKinds
            delegate: SectionView {
                id: secView
                required property string modelData
                kind: modelData
                model: hop[modelData]
                visible: root.collectionTab === modelData
                onAddFolderRequested: function (k) { root.addSectionFolderRequested(k) }
                onItemActivated: function (row) {
                    if (secView.kind === "pictures") pictureViewer.openAt(row)
                    else if (secView.kind === "ebooks") hop.openBook(row)
                    else hop.playSectionItem(secView.kind, row)
                }
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad; Layout.topMargin: 18
            }
        }
        AppsView {
            visible: root.collectionTab === "apps" && hop.appsEnabled
            enabled: !appHost.active                    // while an app is open the tiles under it hear nothing (and their pop-up descriptions go away)
            onOpenApp: function (id) { appHost.open(id) }
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad; Layout.topMargin: 18
        }
        NotesyView {
            visible: root.collectionTab === "ai" && hop.netAppsBuilt && hop.notesyEnabled
            onOpenSettings: root.openAiSettings()
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad; Layout.topMargin: 18; Layout.bottomMargin: 8
        }
        Item { objectName: "scanSpacer"; visible: root.phone && root.scanningEmpty; Layout.fillHeight: true }

        PictureViewer { id: pictureViewer; model: hop.pictureAlbumItems }
        EbookReader { id: ebookReader }

        StackLayout {
            visible: !root.scanningEmpty && root.collectionTab === "music" && hop.librarySize > 0 && (hop.songs.count > 0 || root.mode === "playlists" || root.mode === "genres")
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: Theme.pad; Layout.rightMargin: Theme.pad; Layout.topMargin: 18
            currentIndex: ["artists", "albums", "songs", "playlists", "genres"].indexOf(root.mode)

            // ---- artists › albums › songs ----
            RowLayout {
                spacing: root.phone ? 0 : 32
                ListView {
                    id: artistList
                    visible: !root.phone || root.phoneStep === 0
                    Layout.preferredWidth: 240; Layout.fillWidth: root.phone; Layout.fillHeight: true
                    clip: true
                    model: hop.artists
                    currentIndex: hop.selectedArtist
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    keyNavigationEnabled: true
                    onCurrentIndexChanged: if (currentIndex !== hop.selectedArtist && currentIndex >= 0) hop.selectArtist(currentIndex)
                    delegate: ItemDelegate {
                        id: ad
                        required property int index
                        required property string name
                        readonly property bool sel: index === hop.selectedArtist
                        width: artistList.width; height: root.phone ? 52 : 40
                        leftPadding: 10
                        onClicked: { hop.selectArtist(index); root.phoneStep = 1 }
                        Accessible.name: name
                        MouseArea {
                            anchors.fill: parent; acceptedButtons: Qt.RightButton
                            onClicked: function (mouse) { hop.selectArtist(ad.index); artistMenu.artist = ad.name; artistMenu.popup(ad, mouse.x, mouse.y) }
                        }
                        DropArea {
                            id: adDrop
                            objectName: "artistDrop_" + ad.index
                            anchors.fill: parent
                            keys: ["album", "song"]
                            onDropped: root.dropOn(ad.name)
                        }
                        background: Rectangle { color: adDrop.containsDrag || ad.sel || ad.hovered ? Theme.hover : "transparent"
                                                border { width: adDrop.containsDrag ? 2 : 0; color: Theme.accent } }
                        contentItem: Label { text: ad.name; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                                             color: Theme.tint("artists", ad.sel ? Theme.accent : Theme.text, ad.index, ad.sel); font { family: Theme.font; pixelSize: Theme.fs(18) } }
                    }
                }

                ColumnLayout {
                    visible: !root.phone || root.phoneStep === 1
                    Layout.preferredWidth: 300; Layout.fillWidth: root.phone; Layout.fillHeight: true
                    spacing: 6
                    AbstractButton {   // phones: back to the artists
                        visible: root.phone
                        objectName: "backToArtists"
                        implicitHeight: 44
                        onClicked: root.phoneStep = 0
                        Accessible.name: "back to artists"
                        background: Item {}
                        contentItem: Label { text: "‹  artists"; color: Theme.accent; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(18) } }
                    }
                    Label { text: hop.selectedArtistName; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(30); weight: Font.Light }
                            wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight; Layout.fillWidth: true }
                    Label {
                        text: hop.artistAlbums.count + (hop.artistAlbums.count === 1 ? " album" : " albums")
                        color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
                    }
                    InfoBox { kind: "artist"; key: hop.selectedArtistName; heading: "about the artist" }
                    GridView {
                        id: albumGrid
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.topMargin: 10
                        clip: true
                        cellWidth: width / 2; cellHeight: cellWidth + 46
                        model: hop.artistAlbums
                        boundsBehavior: Flickable.StopAtBounds
                        delegate: AbstractButton {
                            id: alb
                            required property int index
                            required property string title
                            required property string art
                            required property int year
                            readonly property bool sel: index === hop.selectedAlbum
                            width: albumGrid.cellWidth - 14; height: albumGrid.cellHeight
                            onClicked: { hop.selectAlbum(index); root.phoneStep = 2 }
                            onDoubleClicked: { hop.selectAlbum(index); hop.playAlbum(0) }
                            Accessible.name: title
                            DragHandler {   // drag an album onto an artist in the list to merge it in (desktop)
                                id: albDrag
                                objectName: "albumDrag_" + alb.index
                                target: null
                                enabled: !root.phone && !hop.guest
                                onActiveChanged: {
                                    if (active) {
                                        hop.selectAlbum(alb.index)
                                        dragGhost.kind = "album"; dragGhost.ref = hop.selectedAlbumRef(); dragGhost.title = alb.title
                                        albDrag.follow()
                                        dragGhost.Drag.active = true
                                    } else {
                                        dragGhost.Drag.drop()
                                        dragGhost.Drag.active = false
                                    }
                                }
                                onCentroidChanged: if (active) albDrag.follow()
                                function follow() {
                                    const p = alb.mapToItem(root, centroid.position.x, centroid.position.y)
                                    dragGhost.x = p.x - dragGhost.width / 2; dragGhost.y = p.y - dragGhost.height / 2
                                }
                            }
                            MouseArea {
                                anchors.fill: parent; acceptedButtons: Qt.RightButton
                                onClicked: function (mouse) { hop.selectAlbum(alb.index); root.albumMenu(hop.selectedAlbumPaths(), hop.selectedAlbumRef(), alb.title, function () { hop.playAlbum(0) }, alb, mouse.x, mouse.y) }
                            }
                            background: Item {}
                            contentItem: ColumnLayout {
                                spacing: 4
                                AlbumArt { key: alb.title; source: alb.art; Layout.fillWidth: true; Layout.preferredHeight: width }
                                AbstractButton {
                                    id: imageBtn
                                    objectName: "albumImageBtn_" + alb.index
                                    visible: !hop.guest && !Theme.compact
                                    hoverEnabled: true
                                    Layout.fillWidth: true; Layout.preferredHeight: 18
                                    Accessible.name: "change album cover"
                                    onClicked: { hop.selectAlbum(alb.index); albumArtDialog.open() }
                                    contentItem: Label {
                                        text: "image"; horizontalAlignment: Text.AlignHCenter
                                        color: imageBtn.hovered ? Theme.accent : Theme.muted
                                        font { family: Theme.font; pixelSize: Theme.fs(12); underline: imageBtn.hovered }
                                    }
                                    background: Item {}
                                }
                                TextField {
                                    id: titleEdit
                                    objectName: "albumTitleEdit_" + alb.index
                                    text: alb.title
                                    Layout.fillWidth: true
                                    readOnly: hop.guest
                                    selectByMouse: true
                                    color: alb.sel ? Theme.accent : Theme.text
                                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                                    leftPadding: 0; rightPadding: 0; topPadding: 2; bottomPadding: 2
                                    background: Rectangle {
                                        implicitHeight: 22; color: "transparent"
                                        border { width: titleEdit.activeFocus ? 1 : 0; color: Theme.accent }
                                    }
                                    Accessible.name: "album title"
                                    onAccepted: {
                                        const t = text.trim()
                                        if (t !== "" && t !== alb.title) { hop.selectAlbum(alb.index); hop.setAlbumTitle(hop.selectedAlbumRef(), t) }
                                        else text = alb.title
                                        focus = false
                                    }
                                    EditMenu {}
                                }
                                Label { text: alb.year > 0 ? alb.year : ""; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                            }
                        }
                    }
                }

                ColumnLayout {
                    visible: !root.phone || root.phoneStep === 2
                    Layout.fillWidth: true; Layout.fillHeight: true
                    spacing: 0
                    AbstractButton {   // phones: back to this artist's albums
                        visible: root.phone
                        objectName: "backToAlbums"
                        implicitHeight: 44
                        onClicked: root.phoneStep = 1
                        Accessible.name: "back to albums"
                        background: Item {}
                        contentItem: Label { text: "‹  albums"; color: Theme.accent; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(18) } }
                    }
                    RowLayout {
                        Layout.fillWidth: true; Layout.bottomMargin: 10
                        Label { text: hop.selectedAlbumTitle; Layout.fillWidth: true; elide: Text.ElideRight
                                color: Theme.tint("details", Theme.text, 0); font { family: Theme.font; pixelSize: Theme.fs(22) } }
                        Button {
                            text: "play album"
                            enabled: hop.albumSongs.count > 0
                            onClicked: hop.playAlbum(0)
                            contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium }
                                                 horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 120; implicitHeight: 40; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
                        }
                    }
                    InfoBox {
                        kind: "album"; heading: "about the album"; Layout.bottomMargin: 8
                        key: { hop.selectedAlbumTitle; hop.selectedArtistName; return hop.selectedAlbumRef() }
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
                    ListView {
                        id: albumSongList
                        objectName: "albumSongList"
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true
                        model: hop.albumSongs
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        delegate: SongRow {
                            required property int index
                            required property var model
                            width: albumSongList.width
                            area: "details"
                            wide: false
                            draggable: true
                            infoEdit: true
                            trackId: model.trackId; title: model.title; artist: model.artist; album: model.album
                            trackNo: model.trackNo; duration: model.duration
                            path: model.path; hearted: model.hearted
                            onPlay: hop.playAlbum(index)
                            onMenu: function (src, x, y) { root.songMenu([model.path], model.path, model.hearted, function () { hop.playAlbum(index) }, src, x, y) }
                            onMoveRequested: function (steps) { hop.moveAlbumSong(index, Math.max(0, Math.min(hop.albumSongs.count - 1, index + steps))) }
                            DragHandler {   // drag a song onto an artist in the list to put it under that artist (fixes a wrong scan; desktop)
                                id: songDrag
                                objectName: "songDrag_" + index
                                target: null
                                grabPermissions: PointerHandler.TakeOverForbidden   // never takes the press from the ≡ reorder handle (or a scroll already under way)
                                enabled: !root.phone && !hop.guest
                                onActiveChanged: {
                                    if (active) {
                                        dragGhost.kind = "song"; dragGhost.ref = model.path; dragGhost.title = model.title
                                        songDrag.follow()
                                        dragGhost.Drag.active = true
                                    } else {
                                        dragGhost.Drag.drop()
                                        dragGhost.Drag.active = false
                                    }
                                }
                                onCentroidChanged: if (active) songDrag.follow()
                                function follow() {
                                    const p = parent.mapToItem(root, centroid.position.x, centroid.position.y)
                                    dragGhost.x = p.x - dragGhost.width / 2; dragGhost.y = p.y - dragGhost.height / 2
                                }
                            }
                        }
                    }
                }
            }

            // ---- albums grid ----
            GridView {
                id: allAlbums
                clip: true
                model: hop.allAlbums
                readonly property int columns: root.phone ? 2 : Math.max(3, Math.floor(width / 200))
                cellWidth: width / columns; cellHeight: cellWidth + (Theme.compact ? 56 : 52)
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: AbstractButton {
                    id: tile
                    required property int index
                    required property string title
                    required property string artist
                    required property string art
                    width: allAlbums.cellWidth - (Theme.compact ? 14 : 18); height: allAlbums.cellHeight
                    onClicked: { hop.openAlbum(index); root.mode = "artists"; root.phoneStep = 2 }
                    Accessible.name: title + ", " + artist
                    MouseArea {
                        anchors.fill: parent; acceptedButtons: Qt.RightButton
                        onClicked: function (mouse) { root.albumMenu(hop.albumPaths(tile.index), hop.albumRef(tile.index), tile.title, function () { hop.playTile("album", hop.albumRef(tile.index)) }, tile, mouse.x, mouse.y) }
                    }
                    background: Item {}
                    contentItem: ColumnLayout {
                        spacing: 4
                        AlbumArt { key: tile.title; source: tile.art; Layout.fillWidth: true; Layout.preferredHeight: width
                                   opacity: tile.hovered ? 0.85 : 1 }
                        Label { text: tile.title; Layout.fillWidth: true; Layout.topMargin: Theme.compact ? 4 : 0; elide: Text.ElideRight; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 17 : Theme.fs(15) } }
                        Label { text: tile.artist; Layout.fillWidth: true; elide: Text.ElideRight; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.compact ? 14 : Theme.fs(13) } }
                        Item { Layout.fillHeight: true }
                    }
                }
            }

            // ---- all songs ----
            ListView {
                id: list
                objectName: "songList"
                clip: true
                model: hop.songs
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { }
                keyNavigationEnabled: true
                focus: true

                header: Rectangle {
                    visible: !Theme.compact
                    width: list.width; height: Theme.compact ? 0 : 34; color: "transparent"
                    RowLayout {
                        anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                        spacing: 16
                        Label { text: "#"; Layout.preferredWidth: 28; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        Label { text: "title"; Layout.fillWidth: true; Layout.preferredWidth: 4; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        Label { text: "artist"; Layout.fillWidth: true; Layout.preferredWidth: 3; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        Label { text: "album"; Layout.fillWidth: true; Layout.preferredWidth: 3; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        Item { Layout.preferredWidth: 27 }
                        Label { text: "length"; Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                    }
                    Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.line }
                }

                delegate: SongRow {
                    required property int index
                    required property var model
                    width: list.width
                    draggable: true
                    trackId: model.trackId; title: model.title; artist: model.artist; album: model.album
                    trackNo: model.trackNo; duration: model.duration
                    path: model.path; hearted: model.hearted
                    onPlay: hop.playSongs(index)
                    onMenu: function (src, x, y) { root.songMenu([model.path], model.path, model.hearted, function () { hop.playSongs(index) }, src, x, y) }
                    onMoveRequested: function (steps) { hop.moveSong(index, Math.max(0, Math.min(hop.songs.count - 1, index + steps))) }
                }
            }

            // ---- playlists ----
            PlaylistsPane {
                id: playlistsPane
                onSongMenu: function (paths, path, hearted, row, count, playFn, src, x, y) {
                    menu.paths = paths; menu.heartPath = path; menu.hearted = hearted; menu.pinKind = ""
                    menu.playlistRow = row; menu.playlistCount = count; menu.playFn = playFn
                    menu.popup(src, x, y)
                }
            }

            // ---- genres: the labels typed in per song (never scanned), each a tag that lists its songs ----
            RowLayout {
                id: genresPane
                objectName: "genresPane"
                spacing: root.phone ? 0 : 32
                property int phoneStep: 0
                ColumnLayout {
                    visible: !root.phone || genresPane.phoneStep === 0
                    Layout.preferredWidth: root.phone ? -1 : 300; Layout.fillWidth: root.phone; Layout.fillHeight: true
                    spacing: 8
                    Label { text: hop.genres.length + (hop.genres.length === 1 ? " genre" : " genres"); color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    Label {
                        visible: hop.genres.length === 0
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: "no genres yet. open an album and type a genre in the box next to a song: they are yours to name, and every one becomes a tag you can click here (or search for)."
                        color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(15) }
                    }
                    ListView {
                        id: genreList
                        objectName: "genreList"
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true
                        model: hop.genres
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        delegate: ItemDelegate {
                            id: gd
                            required property int index
                            required property var modelData
                            readonly property bool sel: hop.selectedGenre.toLowerCase() === modelData.name.toLowerCase()
                            objectName: "genre_" + index
                            width: genreList.width; height: root.phone ? 52 : 40
                            leftPadding: 10
                            onClicked: { hop.selectGenre(modelData.name); genresPane.phoneStep = 1 }
                            Accessible.name: modelData.name + ", " + modelData.count + (modelData.count === 1 ? " song" : " songs")
                            background: Rectangle { color: gd.sel || gd.hovered ? Theme.hover : "transparent" }
                            contentItem: RowLayout {
                                Label { text: gd.modelData.name; Layout.fillWidth: true; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                                        color: Theme.tint("artists", gd.sel ? Theme.accent : Theme.text, gd.index, gd.sel); font { family: Theme.font; pixelSize: Theme.fs(18) } }
                                Label { text: gd.modelData.count; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                            }
                        }
                    }
                }
                ColumnLayout {
                    visible: !root.phone || genresPane.phoneStep === 1
                    Layout.fillWidth: true; Layout.fillHeight: true
                    spacing: 6
                    AbstractButton {   // phones: back to the genres
                        visible: root.phone
                        implicitHeight: 44
                        onClicked: genresPane.phoneStep = 0
                        Accessible.name: "back to genres"
                        background: Item {}
                        contentItem: Label { text: "\u2039  genres"; color: Theme.accent; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(18) } }
                    }
                    RowLayout {
                        Layout.fillWidth: true; Layout.bottomMargin: 10
                        Label { text: hop.selectedGenre !== "" ? hop.selectedGenre : "pick a genre"; Layout.fillWidth: true; elide: Text.ElideRight
                                color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(26); weight: Font.Light } }
                        Button {
                            objectName: "genrePlay"
                            text: "play genre"
                            enabled: hop.genreSongs.count > 0
                            onClicked: hop.playGenre(0)
                            contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium }
                                                 horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 120; implicitHeight: 40; color: parent.enabled ? (parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent) : Theme.line }
                        }
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
                    ListView {
                        id: genreSongList
                        objectName: "genreSongList"
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true
                        model: hop.genreSongs
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        delegate: SongRow {
                            required property int index
                            required property var model
                            width: genreSongList.width
                            trackId: model.trackId; title: model.title; artist: model.artist; album: model.album
                            trackNo: model.trackNo; duration: model.duration
                            path: model.path; hearted: model.hearted
                            onPlay: hop.playGenre(index)
                            onMenu: function (src, x, y) { root.songMenu([model.path], model.path, model.hearted, function () { hop.playGenre(index) }, src, x, y) }
                        }
                    }
                }
            }
        }
    }

    Menu {
        id: artistMenu
        property string artist: ""
        property bool pinned: false
        property bool hasMerged: false
        onAboutToShow: { pinned = hop.isPinned("artist", artist); hasMerged = hop.mergedInto(artist).length > 0 }
        background: Rectangle { implicitWidth: 240; color: Theme.panel; border { width: 1; color: Theme.line } }
        MenuItem {
            text: "play all by " + artistMenu.artist
            onTriggered: hop.playTile("artist", artistMenu.artist)
            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
            background: Rectangle { implicitHeight: 36; color: parent.highlighted ? Theme.hover : "transparent" }
        }
        MenuItem {
            text: "smart DJ from " + artistMenu.artist
            onTriggered: hop.startDj(artistMenu.artist)
            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
            background: Rectangle { implicitHeight: 36; color: parent.highlighted ? Theme.hover : "transparent" }
        }
        MenuItem {
            text: artistMenu.pinned ? "unpin from quickplay" : "pin to quickplay"
            onTriggered: artistMenu.pinned ? hop.unpinTile("artist", artistMenu.artist) : hop.pinTile("artist", artistMenu.artist, artistMenu.artist)
            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
            background: Rectangle { implicitHeight: 36; color: parent.highlighted ? Theme.hover : "transparent" }
        }
        MenuItem {
            objectName: "artistMenuShare"
            text: "copy or move to another profile\u2026"
            visible: !hop.guest && hop.gameMoveTargets().length > 0
            height: visible ? implicitHeight : 0
            onTriggered: hop.requestShare("music", hop.mediaPaths("artist", artistMenu.artist), "all by " + artistMenu.artist)
            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
            background: Rectangle { implicitHeight: 36; color: parent.highlighted ? Theme.hover : "transparent" }
        }
        MenuItem {
            objectName: "artistMenuMerge"
            text: "merge into another artist\u2026"
            visible: !hop.guest
            height: visible ? implicitHeight : 0
            onTriggered: mergeDialog.pick(artistMenu.artist)
            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
            background: Rectangle { implicitHeight: 36; color: parent.highlighted ? Theme.hover : "transparent" }
        }
        MenuItem {
            objectName: "artistMenuRename"
            text: "rename artist\u2026"
            visible: !hop.guest
            height: visible ? implicitHeight : 0
            onTriggered: { renameArtistPrompt.artist = artistMenu.artist; renameArtistPrompt.ask("rename artist", artistMenu.artist, "rename") }
            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
            background: Rectangle { implicitHeight: 36; color: parent.highlighted ? Theme.hover : "transparent" }
        }
        MenuItem {
            objectName: "artistMenuSplit"
            text: "split back\u2026"
            visible: !hop.guest && artistMenu.hasMerged
            height: visible ? implicitHeight : 0
            onTriggered: mergeDialog.undo(artistMenu.artist)
            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
            background: Rectangle { implicitHeight: 36; color: parent.highlighted ? Theme.hover : "transparent" }
        }
    }
}
