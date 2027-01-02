// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// quickplay (spec §4.4, design/screens/3): pinned, history, new, last played, play activity and smart DJ. The person chooses which parts show (customise).
Item {
    id: root
    signal openAlbum()

    // the tabs: music (the original quickplay), then one for each kind of content that keeps its own pinned and history rows
    property string tab: "music"
    readonly property var tabItems: [["music", "music"], ["videos", "videos"], ["audiobooks", "audiobooks"], ["books", "ebooks"], ["podcasts", "podcasts"]]
                                    .concat(hop.appsEnabled && hop.netAppsBuilt ? [["kick", "kick"], ["deviantart", "deviantart"], ["internet archive", "archive"]] : [])
    readonly property bool contentTab: root.tab !== "music"
    property int refreshTick: 0                         // read by the rows below, so they are built again whenever quickplay changes or the page is shown
    onVisibleChanged: if (visible) root.refreshTick++
    Connections { target: hop; function onQuickplayChanged() { root.refreshTick++ } }
    readonly property var content: { root.refreshTick; hop.quickplayContent(root.tab) }
    readonly property var tabHints: ({
        videos: ["pinned movies and shows", "right-click a video below and choose pin to quickplay.", "videos you start show up here, with how far you got.", "no videos yet: they show up here once you watch one."],
        audiobooks: ["pinned audiobooks", "right-click an audiobook below and choose pin to quickplay.", "audiobooks you listen to show up here, with how far you got.", ""],
        ebooks: ["pinned books", "right-click a book below and choose pin to quickplay.", "books you read show up here, with how far you got.", ""],
        podcasts: ["pinned podcasts", "right-click an episode below and choose pin to quickplay.", "episodes you play show up here, with how far you got.", ""],
        deviantart: ["pinned artists", "pin an artist: right-click a work in the history below and choose pin to quickplay.", "artwork you open shows up here (kept in your profile, on this computer only). clicking one opens that artist's gallery.", ""],
        archive: ["pinned items", "right-click an item in the history below and choose pin to quickplay.", "music, videos and books you open on the internet archive show up here (kept in your profile, on this computer only).", ""],
        kick: ["pinned channels", "pin a channel: right-click a stream in the history below and choose pin to quickplay.", "streams you open show up here, with whose they were and what was playing (kept in your profile, on this computer only).", ""]
    })
    function playAny(tile) {
        if (tile.kind === "album" || tile.kind === "artist" || tile.kind === "playlist") hop.playTile(tile.kind, tile.ref)
        else hop.playContentTile(tile.kind, tile.ref)
    }

    // A single horizontal row of tiles, reused for every group below a Strip's title.
    component TileRow: ListView {
        id: row
        property string rowLabel: ""   // set on a Strip with more than one group (e.g. "pinned"'s kinds)
        Layout.fillWidth: true
        Layout.preferredHeight: 196
        orientation: ListView.Horizontal
        spacing: 18
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
        delegate: Component {
            AbstractButton {
                id: t
                required property var modelData
                objectName: "tile_" + row.rowLabel + "_" + modelData.title
                width: 150; height: 196
                hoverEnabled: true
                onClicked: root.playAny(modelData)
                Accessible.name: "play " + modelData.title
                ToolTip.visible: hovered; ToolTip.delay: 800; ToolTip.text: (modelData.kind === "video" ? "click to quick-view it here, right where you are" : "click to play") + " · right-click for more"
                MouseArea {
                    anchors.fill: parent; acceptedButtons: Qt.RightButton
                    onClicked: function (mouse) { tileMenu.tile = t.modelData; tileMenu.popup(t, mouse.x, mouse.y) }
                }
                contentItem: ColumnLayout {
                    spacing: 4
                    Item {
                        Layout.preferredWidth: 150; Layout.preferredHeight: 150
                        AlbumArt { anchors.fill: parent; key: t.modelData.title; source: t.modelData.art || ""; opacity: t.hovered ? 0.8 : 1 }
                        Rectangle {   // artists read as round, like the Zune artist tiles
                            visible: t.modelData.kind === "artist"
                            anchors { left: parent.left; bottom: parent.bottom; margins: 8 }
                            color: Theme.fade(0.8); width: kindLabel.implicitWidth + 12; height: 22
                            Label { id: kindLabel; anchors.centerIn: parent; text: "ARTIST"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(11); letterSpacing: 1 } }
                        }
                        Rectangle {
                            visible: t.modelData.kind === "playlist"
                            anchors { left: parent.left; bottom: parent.bottom; margins: 8 }
                            color: Theme.fade(0.8); width: plLabel.implicitWidth + 12; height: 22
                            Label { id: plLabel; anchors.centerIn: parent; text: "PLAYLIST"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(11); letterSpacing: 1 } }
                        }
                        Rectangle {   // how far through a video, book or episode (pinned ones, and ones not begun, show nothing)
                            visible: (t.modelData.progress || 0) > 0 && !t.modelData.finished
                            objectName: "tileProgress"
                            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                            height: 5; color: Theme.fade(0.7)
                            Rectangle { width: parent.width * (t.modelData.progress || 0); height: parent.height; color: Theme.accent }
                        }
                        Rectangle {
                            visible: !!t.modelData.finished
                            anchors { right: parent.right; top: parent.top; margins: 8 }
                            color: Theme.fade(0.8); width: doneLabel.implicitWidth + 12; height: 22
                            Label { id: doneLabel; anchors.centerIn: parent; text: "DONE"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(11); letterSpacing: 1 } }
                        }
                        Label {
                            visible: t.hovered
                            anchors.centerIn: parent
                            text: "▶"; color: "white"; font.pixelSize: Theme.fs(34)
                        }
                    }
                    Label { text: t.modelData.title; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } elide: Text.ElideRight; Layout.fillWidth: true }
                    Label { text: t.modelData.subtitle + (t.modelData.when ? (t.modelData.subtitle ? " \u00B7 " : "") + t.modelData.when : ""); color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } elide: Text.ElideRight; Layout.fillWidth: true }
                }
                background: Item { }
            }
        }
    }

    // A titled section. "groups" (optional) splits its tiles into labelled sub-rows, e.g.
    // pinned's "artists" / "albums" / "playlists" — kept apart so they read as organised
    // rather than one jumbled strip; a group with no tiles doesn't render at all.
    component Strip: ColumnLayout {
        id: strip
        property string title
        property var tiles: []
        property var groups: null   // [{label, tiles}], overrides "tiles" when set
        property string empty: ""
        readonly property var effectiveGroups: strip.groups || [{label: strip.title, tiles: strip.tiles}]
        readonly property bool hasAny: strip.effectiveGroups.some(g => g.tiles.length > 0)
        spacing: 12
        Layout.fillWidth: true
        Label { text: strip.title; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } }
        Label { visible: !strip.hasAny; text: strip.empty; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(15) } }
        Repeater {
            model: strip.effectiveGroups
            delegate: ColumnLayout {
                id: groupCol
                required property var modelData
                visible: modelData.tiles.length > 0
                Layout.fillWidth: true
                spacing: 6
                Label {
                    visible: strip.groups !== null
                    text: groupCol.modelData.label
                    color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13); letterSpacing: 1 }
                }
                TileRow { rowLabel: strip.title + "_" + groupCol.modelData.label; model: groupCol.modelData.tiles }
            }
        }
    }

    // The songs played most recently, or most often (with how many times): this profile's own counts, on this computer only.
    component SongStrip: ColumnLayout {
        id: ss
        property string title
        property string which: "last"
        property var songs: []
        property string empty: ""
        spacing: 8
        Layout.fillWidth: true
        Label { text: ss.title; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } }
        Label { visible: ss.songs.length === 0; text: ss.empty; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(15) } }
        Repeater {
            model: ss.songs
            delegate: ItemDelegate {
                id: sr
                required property int index
                required property var modelData
                objectName: "qpSong_" + ss.which + "_" + index
                Layout.fillWidth: true; implicitHeight: 44
                onClicked: hop.playQuickplaySongs(ss.which, index)
                Accessible.name: "play " + modelData.title + " by " + modelData.artist
                background: Rectangle { color: sr.hovered ? Theme.hover : "transparent"; Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.rowLine } }
                contentItem: RowLayout {
                    spacing: 14
                    Label { text: sr.index + 1; Layout.preferredWidth: 24; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    Label { text: sr.modelData.title; Layout.fillWidth: true; Layout.preferredWidth: 4; elide: Text.ElideRight; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                    Label { visible: !Theme.compact; text: sr.modelData.artist; Layout.fillWidth: true; Layout.preferredWidth: 3; elide: Text.ElideRight; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                    Label {
                        text: ss.which === "most" ? sr.modelData.plays + (sr.modelData.plays === 1 ? " play" : " plays") + (sr.modelData.when !== "" ? " \u00B7 " + sr.modelData.when : "") : sr.modelData.when
                        color: Theme.muted; horizontalAlignment: Text.AlignRight; font { family: Theme.font; pixelSize: Theme.fs(14) }
                    }
                }
            }
        }
    }

    Menu {
        id: tileMenu
        property var tile: ({})
        background: Rectangle { implicitWidth: 230; color: Theme.panel; border { width: 1; color: Theme.line } }
        component TItem: MenuItem {
            id: mi
            contentItem: Label { text: mi.text; leftPadding: 6; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } }
            background: Rectangle { implicitHeight: 36; color: mi.highlighted ? Theme.hover : "transparent" }
        }
        TItem { text: tileMenu.tile.kind === "video" ? "quick-view" : "play"; onTriggered: root.playAny(tileMenu.tile) }
        TItem {
            text: "show in collection"; visible: tileMenu.tile.kind === "album"; height: visible ? implicitHeight : 0
            onTriggered: if (hop.showAlbum(tileMenu.tile.ref)) root.openAlbum()
        }
        TItem {
            text: "smart DJ from this artist"; visible: tileMenu.tile.kind === "album" || tileMenu.tile.kind === "artist"; height: visible ? implicitHeight : 0
            onTriggered: hop.startDj(tileMenu.tile.kind === "artist" ? tileMenu.tile.ref : tileMenu.tile.subtitle)
        }
        TItem {
            text: tileMenu.tile.pinned ? "unpin" : "pin to quickplay"
            onTriggered: tileMenu.tile.pinned ? hop.unpinTile(tileMenu.tile.kind, tileMenu.tile.ref)
                                              : hop.pinTile(tileMenu.tile.kind, tileMenu.tile.ref, tileMenu.tile.label || tileMenu.tile.title)
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { }

        ColumnLayout {
            id: col
            x: Theme.pad; y: Theme.compact ? 12 : 24
            width: parent.width - 2 * Theme.pad
            spacing: 30

            PillRow {
                objectName: "quickplayTabs"
                underline: true
                Layout.fillWidth: true
                namePrefix: "qpTab_"
                items: root.tabItems
                current: root.tab
                onPicked: function (v) { root.tab = v }
            }

            // ---- what shows here: each part can be hidden by the person (offline, so nothing is shared either way) ----
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                PlainButton {
                    objectName: "quickplayCustomise"
                    text: custom.visible ? "done" : "customise"
                    implicitHeight: 36
                    onClicked: custom.visible = !custom.visible
                }
            }
            Rectangle {
                id: custom
                objectName: "quickplayCustom"
                visible: false
                Layout.fillWidth: true
                implicitHeight: customCol.implicitHeight + 32
                color: Theme.panel
                ColumnLayout {
                    id: customCol
                    anchors { fill: parent; margins: 16 }
                    spacing: 6
                    Label { text: "show in quickplay"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17); weight: Font.DemiBold } }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                            text: "all of this is offline and only yours. turn off what you do not want to see. turning play activity off also stops counting new plays (what was counted stays, hidden)." }
                    Repeater {
                        model: root.contentTab ? [["pinned", "pinned"], ["history", "history"]] : [["pinned", "pinned"], ["history", "history"], ["new", "new"], ["last", "last played"], ["activity", "play activity: how many times songs were played"]]
                        delegate: Switch {
                            id: sw
                            required property var modelData
                            objectName: "qpShow_" + modelData[0]
                            checked: hop.quickplayShow[modelData[0]] !== false
                            enabled: !hop.guest
                            onToggled: hop.setQuickplayShow(modelData[0], checked)
                            text: modelData[1]
                            contentItem: Label { text: sw.text; leftPadding: sw.indicator.width + 10; verticalAlignment: Text.AlignVCenter; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                        }
                    }
                }
            }

            ColumnLayout {
                id: musicCol
                objectName: "quickplayMusic"
                visible: !root.contentTab
                Layout.fillWidth: true
                spacing: 30
                // ---- smart DJ ----
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: dj.implicitHeight + 40
                    color: Theme.panel
                    GridLayout {   // phones: the controls go under the text
                        id: dj
                        anchors { fill: parent; margins: 20 }
                        columns: Theme.compact ? 1 : 4
                        columnSpacing: 20; rowSpacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Label { text: "smart dj"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } }
                            Label {
                                text: hop.djSeed !== "" ? "playing an endless mix around " + hop.djSeed + "."
                                                        : "pick an artist and hop-tunes keeps playing music like it, from your own library. nothing goes online."
                                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
                                wrapMode: Text.WordWrap; Layout.fillWidth: true
                            }
                        }
                        ComboBox {
                            id: djPick
                            objectName: "djArtist"
                            model: hop.djArtists
                            implicitWidth: 260
                            Layout.fillWidth: Theme.compact
                            enabled: hop.djArtists.length > 0
                            font { family: Theme.font; pixelSize: Theme.fs(16) }
                            contentItem: Label { text: djPick.displayText; leftPadding: 12; color: Theme.text; font: djPick.font; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
                            background: Rectangle { implicitHeight: 44; color: Theme.bg; border { width: 1; color: djPick.activeFocus ? Theme.accent : Theme.line } }
                            popup.background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.line } }
                            delegate: ItemDelegate {
                                required property int index
                                required property var modelData
                                width: djPick.width
                                highlighted: djPick.highlightedIndex === index
                                contentItem: Label { text: modelData; color: Theme.text; font: djPick.font }
                                background: Rectangle { color: highlighted ? Theme.hover : "transparent" }
                            }
                        }
                        Button {
                            objectName: "djStart"
                            text: "start mix"
                            enabled: hop.djArtists.length > 0
                            onClicked: hop.startDj(djPick.currentText)
                            contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(16); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 130; implicitHeight: 44; color: parent.enabled ? (parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent) : Theme.line }
                        }
                        PlainButton { text: "shuffle all"; enabled: hop.librarySize > 0; onClicked: hop.shuffleAll() }
                    }
                }

                Strip {
                    visible: hop.quickplayShow.pinned !== false
                    title: "pinned"
                    empty: "right-click an album, artist or playlist and choose “pin to quickplay”."
                    groups: [
                        { label: "artists", tiles: hop.quickplayPinned.filter(function (t) { return t.kind === "artist" }) },
                        { label: "albums", tiles: hop.quickplayPinned.filter(function (t) { return t.kind === "album" }) },
                        { label: "playlists", tiles: hop.quickplayPinned.filter(function (t) { return t.kind === "playlist" }) }
                    ]
                }
                Strip { visible: hop.quickplayShow.history !== false; title: "history"; tiles: hop.quickplayHistory; empty: "albums you play show up here." }
                Strip { visible: hop.quickplayShow.new !== false; title: "new"; tiles: hop.quickplayNew; empty: "recently added albums show up here." }
                SongStrip { visible: hop.quickplayShow.last !== false; title: "last played"; which: "last"; songs: hop.quickplayLast; empty: "songs you play show up here." }
                SongStrip { visible: hop.quickplayShow.activity !== false; title: "play activity"; which: "most"; songs: hop.quickplayMost; empty: "the songs you play most, and how many times, show up here. a play counts when you hear half of a song." }
            }

            // ---- the other tabs: each keeps its own pinned and its own history ----
            ColumnLayout {
                id: contentCol
                objectName: "quickplayContent"
                visible: root.contentTab
                Layout.fillWidth: true
                spacing: 30
                Strip {
                    visible: hop.quickplayShow.pinned !== false
                    title: "pinned"
                    tiles: root.content.pinned || []
                    empty: (root.tabHints[root.tab] || ["", ""])[1]
                }
                Strip {
                    visible: hop.quickplayShow.history !== false
                    title: "history"
                    tiles: root.content.history || []
                    empty: (root.tabHints[root.tab] || ["", "", ""])[2]
                }
            }
        }
    }
}
