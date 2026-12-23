// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// The game shelf (collection → games): Steam games and ROMs found in the folders the person added, shown like a gamer's bookshelf:
// covers standing on wooden planks, one chip per system to narrow the shelf (PC, Switch, Wii U, PS2 ...). Browse only: nothing here
// launches a game. A game's page keeps the person's own title, system, notes and cover picture, saved in this profile on this computer.
Item {
    id: root
    Later { id: shelvesLater }

    signal addFolderRequested()

    readonly property var status: hop.gamesStatus
    readonly property var folders: hop.gamesFolders
    property string openPath: ""                         // the game whose page is open ("" = the shelf)
    readonly property bool detailOpen: openPath !== ""
    property string addNote: ""                          // what the last drop / "add a program" left out, and why
    property string moveMsg: ""                          // why a move to another profile did not work
    property string copyNote: ""                         // "copied to …" after a copy to another profile
    property int detailRev: 0                            // bumped when the open game's saved details change
    readonly property var detail: { hop.games.count; detailRev; return openPath !== "" ? hop.gameDetail(openPath) : ({}) }
    function closeDetail() { openPath = "" }
    onOpenPathChanged: { copyNote = ""; moveMsg = "" }
    Connections {   // the open game is gone (its drive was unplugged, or the folder removed): back to the shelf
        target: hop.games
        function onCountChanged() { if (root.openPath !== "" && !hop.gameDetail(root.openPath).path) root.openPath = "" }
    }

    // ---- bookshelf mode: games stand on their spines, some lean out showing part of their front cover ----
    readonly property bool bookshelf: hop.gamesShelfMode === "bookshelf"
    readonly property bool menuMode: hop.gamesShelfMode === "menu"      // pages of glass tiles, like the apps tab
    readonly property bool recompsMode: hop.gamesShelfMode === "recomps" && hop.netAppsBuilt && !hop.androidGamesAvailable   // the recomps list and the person's own (desktop only)
    readonly property bool recompsOffered: hop.netAppsBuilt && !!hop.recomps && !hop.androidGamesAvailable
    property var shelves: []                  // [{ items: [{ idx, path, title, systemName, systemColor, cover, w, h, lean, shade }] }], packed to the shelf's width
    property string hoverTitle: ""            // the spine under the pointer: its full title is shown above the shelves
    readonly property real spineBase: Theme.compact ? 28 : 34
    readonly property real spineTall: Theme.compact ? 150 : 190
    readonly property real leanAngle: 8       // degrees the leaning ones tip over
    readonly property real coverTurn: 58      // degrees the front cover of a leaning one is turned away from you (so only part of it shows)
    function hashOf(s) { let h = 5381; for (let i = 0; i < s.length; ++i) h = ((h << 5) + h + s.charCodeAt(i)) | 0; return Math.abs(h) }
    function rebuildShelves() {
        if (!bookshelf || books.width < 60) { shelves = []; return }
        const items = hop.games.shelfItems()
        const usable = books.width - 2 * railW - 12
        // about one game in four leans out showing part of its cover (which ones is fixed by the game, so a shelf keeps its look); a small shelf always has one
        const leans = items.map(function (it) { return (hashOf(it.path) % 4) === 1 })
        if (items.length >= 3 && leans.indexOf(true) < 0) leans[2] = true
        const out = []
        let cur = { items: [] }, used = 0
        for (let i = 0; i < items.length; ++i) {
            const it = items[i]
            const h = hashOf(it.path)
            const sw = spineBase + (h % 3) * (Theme.compact ? 3 : 5)
            const sh = spineTall + ((h >> 3) % 4) * (Theme.compact ? 6 : 8)
            const lean = leans[i]
            const coverFull = sh * 0.68
            const w = lean ? sw + coverFull * Math.cos(coverTurn * Math.PI / 180) + sh * Math.sin(leanAngle * Math.PI / 180) : sw
            if (used + w > usable && cur.items.length > 0) { out.push(cur); cur = { items: [] }; used = 0 }
            cur.items.push({ idx: i, path: it.path, title: it.title, systemName: it.systemName, systemColor: it.systemColor, cover: it.cover, icon: it.icon,
                             sw: sw, w: w, h: sh, lean: lean, coverW: coverFull, shade: 0.82 + ((h >> 7) % 5) * 0.06 })
            used += w + 3
        }
        if (cur.items.length > 0) out.push(cur)
        // a bookcase is never just the shelves that hold games: empty shelves fill the rest of the view and one more waits below the last full one
        const minRows = Math.max(3, Math.ceil(books.height / shelfH) + 1)
        if (out.length > 0) out.push({ items: [] })
        while (out.length < minRows) out.push({ items: [] })
        const keepY = books.contentY               // a rebuild (a scan finishing, a game added) must not throw the reader back to the top shelf
        shelves = out
        if (keepY > 0) shelvesLater.run(function () { books.contentY = Math.max(0, Math.min(keepY, books.contentHeight - books.height)) })
    }
    readonly property real railW: 9
    readonly property real shelfH: spineTall + 3 * (Theme.compact ? 6 : 8) + 16 + 12 + 14    // the tallest spine, headroom, the plank, the shadow
    Timer { id: reshelve; interval: 40; onTriggered: root.rebuildShelves() }
    Connections {
        target: hop.games
        function onCountChanged() { reshelve.restart() }
        function onModelReset() { reshelve.restart() }
    }
    onBookshelfChanged: reshelve.restart()

    // a drop-down in the app's own colours (the stock one is a bright box in the dark theme)
    component ThemedCombo: ComboBox {
        id: cb
        font { family: Theme.font; pixelSize: Theme.fs(15) }
        implicitHeight: 40
        contentItem: Label {
            leftPadding: 12; rightPadding: 30
            text: cb.displayText
            color: Theme.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
            font: cb.font
        }
        indicator: Label { x: cb.width - width - 12; y: (cb.height - height) / 2; text: "\u25BE"; color: Theme.muted; font { pixelSize: Theme.fs(16) } }
        background: Rectangle { color: Theme.panel; border { width: cb.activeFocus || cb.popup.visible ? 2 : 0; color: Theme.accent } }
        delegate: Component {
            ItemDelegate {
                id: dlg
                required property int index
                required property var modelData
                width: cb.width
                highlighted: cb.highlightedIndex === index
                contentItem: Label { text: dlg.modelData; color: dlg.highlighted ? Theme.ink : Theme.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; font: cb.font }
                background: Rectangle { color: dlg.highlighted ? Theme.accent : "transparent" }
            }
        }
        popup: Popup {
            y: cb.height
            width: cb.width
            implicitHeight: Math.min(contentItem.implicitHeight + 2, 320)
            padding: 1
            contentItem: ListView {
                clip: true
                implicitHeight: contentHeight
                model: cb.popup.visible ? cb.delegateModel : null
                currentIndex: cb.highlightedIndex
                ScrollBar.vertical: ScrollBar {}
            }
            background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.border } }
        }
    }

    // wood for the planks: the same in the light and the dark theme (a shelf does not change colour with the room)
    readonly property color woodTop: "#8a6240"
    readonly property color woodMid: "#6b4a33"
    readonly property color woodLow: "#4a3322"

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        visible: !root.detailOpen && !root.recompsMode

        // ---- header: scanning note, count, search, add folder ----
        Flow {
            Layout.fillWidth: true
            spacing: 14
            Label {
                visible: root.status.scanning
                text: root.status.total > 0 ? "scanning " + root.status.done + " / " + root.status.total : (root.status.done > 0 ? "looking… " + root.status.done + " found so far" : "scanning…")
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Label {
                visible: !root.status.scanning && hop.games.total > 0
                objectName: "gamesCount"
                text: hop.games.count === hop.games.total
                      ? hop.games.total + (hop.games.total === 1 ? " game" : " games")
                      : hop.games.count + " of " + hop.games.total + " games"
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            TextField {
                id: gamesSearch
                objectName: "gamesSearch"
                visible: hop.games.total > 0
                implicitWidth: Theme.compact ? 150 : 240
                placeholderText: "search games"
                placeholderTextColor: Theme.dim
                color: Theme.text
                selectByMouse: true
                font { family: Theme.font; pixelSize: Theme.fs(15) }
                onTextEdited: hop.games.textFilter = text
                Keys.onEscapePressed: { text = ""; hop.games.textFilter = "" }
                Accessible.name: "search your games"
                background: Rectangle { color: Theme.panel; border { width: gamesSearch.activeFocus ? 2 : 0; color: Theme.accent } }
                EditMenu {}
            }
            Row {
                id: modeSwitch
                objectName: "gamesModeSwitch"
                visible: hop.games.total > 0 || root.recompsOffered      // recomps do not need a games folder: the switch is there with an empty shelf too
                spacing: 2
                Repeater {
                    model: root.recompsOffered ? [["covers", "covers"], ["bookshelf", "bookshelf"], ["menu", "menu"], ["recomps", "recomps"]] : [["covers", "covers"], ["bookshelf", "bookshelf"], ["menu", "menu"]]
                    delegate: AbstractButton {
                        id: modeBtn
                        required property var modelData
                        readonly property bool on: hop.gamesShelfMode === modelData[0]
                        objectName: "gamesMode_" + modelData[0]
                        implicitHeight: 28
                        leftPadding: 12; rightPadding: 12
                        hoverEnabled: true
                        onClicked: hop.gamesShelfMode = modelData[0]
                        Accessible.name: modelData[1] + " view"
                        Accessible.role: Accessible.RadioButton
                        contentItem: Label { text: modeBtn.modelData[1]; color: modeBtn.on ? Theme.ink : (modeBtn.hovered ? Theme.text : Theme.muted)
                                             horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                             font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        background: Rectangle { color: modeBtn.on ? Theme.accent : "transparent"; border { width: modeBtn.on ? 0 : 1; color: Theme.borderSoft } }
                    }
                }
            }
            AbstractButton {
                id: phoneGames
                objectName: "gamesPhoneSwitch"
                visible: hop.androidGamesAvailable
                hoverEnabled: true
                onClicked: hop.androidGames = !hop.androidGames
                Accessible.name: "show the games installed on this phone"
                Accessible.role: Accessible.CheckBox
                Accessible.checked: hop.androidGames
                contentItem: Label {
                    text: (hop.androidGames ? "\u2611 " : "\u2610 ") + "phone games"
                    color: phoneGames.hovered ? Theme.accent : (hop.androidGames ? Theme.text : Theme.muted)
                    font { family: Theme.font; pixelSize: Theme.fs(14) }
                }
                background: Item {}
            }
            AbstractButton {
                id: addByHand
                objectName: "gamesAddByHand"
                visible: !hop.guest && !handForm.visible
                hoverEnabled: true
                onClicked: handForm.open()
                contentItem: Label {
                    text: "+ add a game by hand"
                    color: addByHand.hovered ? Theme.accent : Theme.muted
                    font { family: Theme.font; pixelSize: Theme.fs(14); underline: addByHand.hovered }
                }
                background: Item {}
            }
            AbstractButton {
                id: addProgram
                objectName: "gamesAddProgram"
                visible: !hop.guest && hop.programsAvailable
                hoverEnabled: true
                onClicked: addProgramsDialog.open()
                contentItem: Label {
                    text: "+ add a program"
                    color: addProgram.hovered ? Theme.accent : Theme.muted
                    font { family: Theme.font; pixelSize: Theme.fs(14); underline: addProgram.hovered }
                }
                background: Item {}
            }
            AbstractButton {
                id: addMore
                objectName: "gamesAddFolder"
                visible: hop.games.total > 0 && !hop.guest
                hoverEnabled: true
                onClicked: root.addFolderRequested()
                contentItem: Label {
                    text: "+ add folder"
                    color: addMore.hovered ? Theme.accent : Theme.muted
                    font { family: Theme.font; pixelSize: Theme.fs(14); underline: addMore.hovered }
                }
                background: Item {}
            }
        }

        Label {
            objectName: "gamesAddProgramNote"
            visible: root.addNote !== ""
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: root.addNote
            color: Theme.danger; font { family: Theme.font; pixelSize: Theme.fs(13) }
            MouseArea { anchors.fill: parent; onClicked: root.addNote = "" }
        }

        RunnableOffer { Layout.fillWidth: true }

        // ---- add a game by hand: for what a folder cannot show (a game from another launcher, say) ----
        Flow {
            id: handForm
            objectName: "gamesHandForm"
            visible: false
            Layout.fillWidth: true
            spacing: 10
            function open() { visible = true; handName.text = ""; handNote.text = ""; handName.forceActiveFocus() }
            function submit() {
                const err = hop.addManualGame(handName.text, handSystem.choices[handSystem.currentIndex].key)
                handNote.text = err
                if (err === "") visible = false
            }
            TextField {
                id: handName
                objectName: "gamesHandName"
                width: Math.min(320, root.width)
                placeholderText: "game name"; placeholderTextColor: Theme.dim
                maximumLength: 200
                selectByMouse: true
                color: Theme.text
                font { family: Theme.font; pixelSize: Theme.fs(15) }
                onAccepted: handForm.submit()
                Keys.onEscapePressed: handForm.visible = false
                background: Rectangle { color: Theme.panel; border { width: handName.activeFocus ? 2 : 0; color: Theme.accent } }
                EditMenu {}
            }
            ThemedCombo {
                id: handSystem
                objectName: "gamesHandSystem"
                readonly property var choices: hop.gameSystemChoices()
                model: choices.map(function (c) { return c.name })
                width: Math.min(190, root.width)
                font { family: Theme.font; pixelSize: Theme.fs(14) }
                Component.onCompleted: { for (let i = 0; i < choices.length; ++i) if (choices[i].key === "pcother") currentIndex = i }
            }
            Button {
                objectName: "gamesHandAdd"
                text: "add"
                onClicked: handForm.submit()
                contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitWidth: 80; implicitHeight: 40; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
            }
            Label { id: handNote; objectName: "gamesHandNote"; color: Theme.muted; visible: text !== ""; font { family: Theme.font; pixelSize: Theme.fs(13) } }
        }

        // ---- the systems: one chip each, the shelf narrows to it ----
        Flickable {
            id: chipFlick
            objectName: "gamesSystems"
            visible: hop.games.total > 0
            Layout.fillWidth: true
            implicitHeight: 40
            contentWidth: chipRow.implicitWidth; contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            Row {
                id: chipRow
                spacing: 8
                height: chipFlick.height
                Repeater {
                    model: [{ key: "", name: "all", color: "", count: hop.games.total }].concat(hop.games.systems)
                    delegate: AbstractButton {
                        id: chip
                        required property var modelData
                        readonly property bool on: hop.games.systemFilter === modelData.key
                        objectName: "gamesChip_" + (modelData.key === "" ? "all" : modelData.key)
                        anchors.verticalCenter: parent.verticalCenter
                        implicitHeight: 32
                        leftPadding: 13; rightPadding: 13
                        implicitWidth: chipRow2.implicitWidth + 26
                        hoverEnabled: true
                        onClicked: hop.games.systemFilter = modelData.key
                        Accessible.name: modelData.name + ", " + modelData.count
                        Accessible.role: Accessible.RadioButton
                        background: Rectangle {
                            radius: height / 2
                            color: chip.on ? Theme.accent : (chip.hovered ? Theme.hover : "transparent")
                            border { width: chip.on ? 0 : 1; color: Theme.borderSoft }
                        }
                        contentItem: Row {
                            id: chipRow2
                            spacing: 7
                            Rectangle {
                                visible: chip.modelData.color !== ""
                                width: 10; height: 10; radius: 5
                                anchors.verticalCenter: parent.verticalCenter
                                color: chip.modelData.color
                                border { width: 1; color: Qt.rgba(1, 1, 1, 0.35) }
                            }
                            Label {
                                text: chip.modelData.name + "  " + chip.modelData.count
                                color: chip.on ? Theme.ink : Theme.text2
                                font { family: Theme.font; pixelSize: Theme.fs(14); weight: chip.on ? Font.Medium : Font.Normal }
                            }
                        }
                    }
                }
            }
        }

        // ---- the person's own tags: one chip each, the shelf narrows to the games that carry it ----
        Flickable {
            id: tagFlick
            objectName: "gamesTags"
            visible: hop.games.total > 0 && hop.games.tags.length > 0
            Layout.fillWidth: true
            implicitHeight: visible ? 36 : 0
            contentWidth: tagRow.implicitWidth; contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            Row {
                id: tagRow
                spacing: 8
                height: tagFlick.height
                Label { anchors.verticalCenter: parent.verticalCenter; text: "tags"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                Repeater {
                    model: hop.games.tags
                    delegate: AbstractButton {
                        id: tagChip
                        required property var modelData
                        readonly property bool on: hop.games.tagFilter.toLowerCase() === modelData.name.toLowerCase()
                        objectName: "gamesTag_" + modelData.name
                        anchors.verticalCenter: parent.verticalCenter
                        implicitHeight: 28
                        implicitWidth: tagLabel.implicitWidth + 24
                        hoverEnabled: true
                        onClicked: hop.games.tagFilter = on ? "" : modelData.name      // a second click lets go of it
                        Accessible.name: "tag " + modelData.name + ", " + modelData.count
                        Accessible.role: Accessible.CheckBox
                        background: Rectangle {
                            radius: height / 2
                            color: tagChip.on ? Theme.accent : (tagChip.hovered ? Theme.hover : "transparent")
                            border { width: tagChip.on ? 0 : 1; color: Theme.borderSoft }
                        }
                        contentItem: Label {
                            id: tagLabel
                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            text: "#" + tagChip.modelData.name + "  " + tagChip.modelData.count
                            color: tagChip.on ? Theme.ink : Theme.text2
                            font { family: Theme.font; pixelSize: Theme.fs(13) }
                        }
                    }
                }
            }
        }

        // ---- nothing yet ----
        ColumnLayout {
            visible: hop.games.total === 0 && !root.status.scanning
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.topMargin: 30
            spacing: 18
            Label {
                objectName: "gamesEmptyTitle"
                text: root.folders.length === 0 ? "build your game shelf" : "no games found yet"
                color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(40); weight: Font.Light }
                wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Label {
                text: root.folders.length === 0
                      ? "add the folders your games live in: a Steam library (the folder with steamapps in it), a GOG games folder, or folders of roms and disc images from your emulators. hop-tunes finds them and puts them on the shelf by system: PC, Switch, Wii U, Wii, GameCube, N64, Game Boy, PSP, PS2, PS3 and more. games from other launchers (Epic Games, for one, is not scanned) can be added by hand under third-party PC. it only reads file names: it never opens or runs a game, and nothing is uploaded."
                      : "hop-tunes looked in " + root.folders.join(", ") + " and found no games. roms are found by file type (.sfc, .z64, .gba, .nsp ...), and disc images (.iso, .cue, .chd, .zip) when they sit in a folder named after the system, like “PS2” or “Wii U”."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(16) }
                wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.maximumWidth: 700
            }
            Button {
                objectName: "gamesChooseFolder"
                visible: !hop.guest
                text: "choose a games folder…"
                onClicked: root.addFolderRequested()
                contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(18); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitHeight: 52; implicitWidth: 300; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
            }
            Button {
                objectName: "gamesRecompsEmpty"
                visible: root.recompsOffered
                text: "or browse recomps"
                onClicked: hop.gamesShelfMode = "recomps"
                contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitHeight: 44; implicitWidth: 230; color: "transparent"; border { width: 2; color: Theme.border } }
            }
            Button {
                objectName: "gamesPhoneGamesEmpty"
                visible: hop.androidGamesAvailable && !hop.androidGames
                text: "show the games installed on this phone"
                onClicked: hop.androidGames = true
                contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(16); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitHeight: 48; implicitWidth: 300; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
            }
            Label {
                visible: hop.androidGamesAvailable && !hop.androidGames
                text: "this reads which games are installed on this phone (Google Play games like Wuthering Waves, and others) to put them on the shelf. nothing leaves the phone, and hop-tunes does not start them."
                color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.maximumWidth: 700
                font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
            Button {
                objectName: "gamesAddByHandEmpty"
                visible: !hop.guest && !handForm.visible
                text: "or add a game by hand"
                onClicked: handForm.open()
                contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitHeight: 44; implicitWidth: 230; color: "transparent"; border { width: 2; color: Theme.border } }
            }
            Item { Layout.fillHeight: true }
        }

        // ---- the bookshelf: spines on planks ----
        Label {
            visible: root.bookshelf && hop.games.total > 0
            objectName: "gamesHoverTitle"
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.fs(20)
            text: root.hoverTitle !== "" ? root.hoverTitle : "pick a spine to open a game"
            color: root.hoverTitle !== "" ? Theme.text : Theme.dim
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: Theme.fs(15) }
        }
        ListView {
            id: books
            objectName: "gamesBookshelf"
            visible: root.bookshelf && hop.games.total > 0
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            model: root.shelves
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            onWidthChanged: reshelve.restart()
            onHeightChanged: reshelve.restart()
            Component.onCompleted: reshelve.restart()
            flickDeceleration: 2600
            maximumFlickVelocity: 3200
            delegate: Item {
                id: shelfRow
                required property var modelData
                required property int index
                width: books.width
                height: root.shelfH
                objectName: "gameShelfRow_" + index

                Rectangle {   // the back of the case
                    anchors { fill: parent; leftMargin: 0; rightMargin: 0 }
                    color: "#241912"
                }
                Rectangle { id: railL; x: 0; width: root.railW; height: parent.height; color: root.woodMid }
                Rectangle { id: railR; x: parent.width - root.railW; width: root.railW; height: parent.height; color: root.woodMid }
                Rectangle {   // the plank the games stand on
                    id: plank
                    x: 0; width: parent.width
                    y: parent.height - 26
                    height: 12
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: root.woodTop }
                        GradientStop { position: 0.35; color: root.woodMid }
                        GradientStop { position: 1.0; color: root.woodLow }
                    }
                }
                Rectangle {   // its shadow on the front of the case below
                    x: 0; width: parent.width; y: plank.y + plank.height
                    height: 14
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.45) }
                        GradientStop { position: 1.0; color: "transparent" }
                    }
                }

                Row {
                    id: spines
                    x: root.railW + 6
                    spacing: 3
                    height: parent.height
                    Repeater {
                        model: shelfRow.modelData.items
                        delegate: Item {
                            id: book
                            required property var modelData
                            width: modelData.w
                            height: spines.height
                            readonly property bool hot: hit.hovered || hit.activeFocus
                            readonly property real baseY: plank.y     // the plank's top: every game stands on it

                            // the game, standing on the plank (lifted a little when the pointer is on it)
                            Item {
                                id: stand
                                x: 0
                                width: book.modelData.w; height: book.modelData.h
                                y: book.baseY - book.modelData.h - (book.hot ? 8 : 0) + (book.modelData.lean ? 9 : 0)      // (the turned cover looks shorter from the front: settle the leaning ones onto the plank)
                                Behavior on y { NumberAnimation { duration: 110 } }
                                // a leaning game rests on the bottom-right corner you can see (the far edge of its turned cover); its left side lifts off the plank
                                transform: Rotation {
                                    origin { x: book.modelData.sw + book.modelData.coverW * Math.cos(root.coverTurn * Math.PI / 180); y: book.modelData.h }
                                    angle: book.modelData.lean ? root.leanAngle : 0
                                }

                                // the front cover of a leaning game: turned away, so only part of it shows
                                Item {
                                    visible: book.modelData.lean
                                    x: book.modelData.sw; y: 0
                                    width: book.modelData.coverW; height: book.modelData.h
                                    transform: Rotation {
                                        origin { x: 0; y: book.modelData.h / 2 }
                                        axis { x: 0; y: 1; z: 0 }
                                        angle: root.coverTurn
                                    }
                                    Rectangle { anchors.fill: parent; color: book.modelData.systemColor }
                                    Column {
                                        visible: book.modelData.cover === ""
                                        anchors { fill: parent; margins: 8 }
                                        spacing: 6
                                        Item { width: 1; height: parent.height * 0.12 }
                                        Image {
                                            visible: book.modelData.icon !== ""
                                            source: book.modelData.icon
                                            asynchronous: true
                                            width: parent.width * 0.62; height: width
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            fillMode: Image.PreserveAspectFit
                                            sourceSize.width: 128
                                        }
                                        Label {
                                            width: parent.width; text: book.modelData.title
                                            color: "white"; wrapMode: Text.WordWrap; maximumLineCount: 5; elide: Text.ElideRight
                                            horizontalAlignment: Text.AlignHCenter
                                            font { family: Theme.font; pixelSize: 15; weight: Font.DemiBold }
                                        }
                                        Label {
                                            width: parent.width; text: book.modelData.systemName
                                            color: Qt.rgba(1, 1, 1, 0.7); elide: Text.ElideRight
                                            horizontalAlignment: Text.AlignHCenter
                                            font { family: Theme.font; pixelSize: 12 }
                                        }
                                    }
                                    Image {
                                        anchors.fill: parent
                                        visible: book.modelData.cover !== ""
                                        source: book.modelData.cover
                                        asynchronous: true; cache: false
                                        fillMode: Image.PreserveAspectCrop
                                        sourceSize.width: 300
                                    }
                                    Rectangle {   // the turned cover is in shade
                                        anchors.fill: parent
                                        gradient: Gradient {
                                            orientation: Gradient.Horizontal
                                            GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.05) }
                                            GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.45) }
                                        }
                                    }
                                    Rectangle { anchors.fill: parent; color: "transparent"; border { width: 1; color: Qt.rgba(0, 0, 0, 0.5) } }
                                }

                                // the spine
                                Rectangle {
                                    id: spine
                                    x: 0
                                    width: book.modelData.sw; height: book.modelData.h
                                    color: Qt.darker(book.modelData.systemColor, 1 / book.modelData.shade)
                                    border { width: 1; color: Qt.rgba(0, 0, 0, 0.55) }
                                    Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 9 } height: 2; color: Qt.rgba(1, 1, 1, 0.22) }
                                    Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 9 } height: 2; color: Qt.rgba(1, 1, 1, 0.22) }
                                    Rectangle { x: 2; width: 2; height: parent.height - 2; y: 1; color: Qt.rgba(1, 1, 1, 0.10) }     // the lit edge
                                    Label {
                                        anchors.centerIn: parent
                                        rotation: -90
                                        width: parent.height - 34
                                        horizontalAlignment: Text.AlignHCenter
                                        text: book.modelData.title
                                        color: "white"; elide: Text.ElideRight
                                        font { family: Theme.font; pixelSize: Math.max(11, Math.min(15, spine.width - 16)); weight: Font.DemiBold }
                                    }
                                }
                            }

                            AbstractButton {
                                id: hit
                                objectName: "gameSpine_" + book.modelData.idx
                                x: 0; width: book.modelData.w
                                y: stand.y; height: book.modelData.h
                                hoverEnabled: true
                                onHoveredChanged: root.hoverTitle = hovered ? book.modelData.title + "  ·  " + book.modelData.systemName : (root.hoverTitle.indexOf(book.modelData.title) === 0 ? "" : root.hoverTitle)
                                onClicked: { root.openPath = book.modelData.path }
                                Accessible.name: book.modelData.title + ", " + book.modelData.systemName
                                Accessible.role: Accessible.Button
                                background: Item {}
                            }
                        }
                    }
                }
            }
        }

        // ---- the menu: pages of glass tiles ----
        GamesMenu {
            visible: root.menuMode && hop.games.total > 0
            Layout.fillWidth: true; Layout.fillHeight: true
            onOpenGame: function (path) { root.openPath = path }
        }

        // ---- the shelf ----
        GridView {
            id: shelf
            objectName: "gamesShelf"
            visible: hop.games.total > 0 && !root.bookshelf && !root.menuMode
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            model: hop.games
            readonly property int columns: Theme.compact ? 3 : Math.max(3, Math.floor(width / 176))
            cellWidth: width / columns
            readonly property real coverW: cellWidth - 22
            cellHeight: coverW * 1.5 + 12 + 46
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            keyNavigationEnabled: true
            Repeater {     // one plank per row of the shelf, behind the covers
                parent: shelf.contentItem
                model: Math.ceil(shelf.count / shelf.columns)
                delegate: Rectangle {
                    required property int index
                    z: -1
                    x: 0; width: shelf.width
                    y: index * shelf.cellHeight + shelf.coverW * 1.5 + 4
                    height: 12
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: root.woodTop }
                        GradientStop { position: 0.35; color: root.woodMid }
                        GradientStop { position: 1.0; color: root.woodLow }
                    }
                }
            }
            delegate: Item {
                id: cell
                required property int index
                required property string path
                required property string title
                required property string systemName
                required property string systemColor
                required property string cover
                required property string icon
                required property bool customCover
                width: shelf.cellWidth; height: shelf.cellHeight
                objectName: "gameCard_" + index

                // (the planks themselves are drawn by the shelf, one per row, so a half-empty last row still stands on a whole plank)
                Item {
                    id: plank
                    anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: shelf.coverW * 1.5 + 4 }
                    height: 12
                }
                Rectangle {   // the shadow the plank throws on the wall below it
                    anchors { left: parent.left; right: parent.right; top: plank.bottom }
                    height: 5
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.28) }
                        GradientStop { position: 1.0; color: "transparent" }
                    }
                }

                AbstractButton {
                    id: card
                    x: 11; y: 4
                    width: shelf.coverW; height: shelf.coverW * 1.5
                    hoverEnabled: true
                    onClicked: { shelf.currentIndex = cell.index; root.openPath = cell.path }
                    Accessible.name: cell.title + ", " + cell.systemName
                    Accessible.role: Accessible.Button
                    scale: card.hovered ? 1.03 : 1.0
                    transformOrigin: Item.Bottom
                    Behavior on scale { NumberAnimation { duration: 110 } }
                    background: Rectangle {
                        color: cell.systemColor
                        // the drawn cover, for a game without a picture
                        Column {
                            visible: cell.cover === ""
                            anchors { fill: parent; margins: 8 }
                            spacing: 6
                            Item { width: 1; height: parent.height * 0.12 }
                            Image {   // a game installed on a phone: its own icon
                                visible: cell.icon !== ""
                                source: cell.icon
                                asynchronous: true
                                width: parent.width * 0.62; height: width
                                anchors.horizontalCenter: parent.horizontalCenter
                                fillMode: Image.PreserveAspectFit
                                sourceSize.width: 192
                            }
                            Label {
                                width: parent.width
                                text: cell.title
                                color: "white"; wrapMode: Text.WordWrap; maximumLineCount: 5; elide: Text.ElideRight
                                horizontalAlignment: Text.AlignHCenter
                                font { family: Theme.font; pixelSize: Math.max(11, Theme.fs(15)); weight: Font.DemiBold }
                            }
                            Label {
                                width: parent.width
                                text: cell.systemName
                                color: Qt.rgba(1, 1, 1, 0.7); elide: Text.ElideRight
                                horizontalAlignment: Text.AlignHCenter
                                font { family: Theme.font; pixelSize: Math.max(10, Theme.fs(12)) }
                            }
                        }
                    }
                    contentItem: Image {
                        visible: cell.cover !== ""
                        source: cell.cover
                        asynchronous: true
                        cache: false
                        fillMode: Image.PreserveAspectCrop
                        sourceSize.width: 360
                    }
                    Rectangle {   // a thin edge, so the cover reads as a box on the shelf
                        anchors.fill: parent; color: "transparent"
                        border { width: card.activeFocus ? 2 : 1; color: card.activeFocus ? Theme.accent : Qt.rgba(0, 0, 0, 0.45) }
                    }
                    Crown {   // a game that was beaten wears a crown
                        objectName: "gameCardCrown_" + cell.index
                        visible: { root.detailRev; return hop.gameBeaten(cell.path) }
                        anchors { right: parent.right; top: parent.top; margins: 5 }
                    }
                }
                Label {
                    anchors { left: parent.left; right: parent.right; top: plank.bottom; topMargin: 8; leftMargin: 11; rightMargin: 11 }
                    text: cell.title
                    color: card.hovered ? Theme.accent : Theme.text
                    elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.WordWrap
                    font { family: Theme.font; pixelSize: Theme.fs(13) }
                }
            }
        }
    }

    // ---- the fourth way to look: recomps (the list of them, and the person's own list) ----
    Loader {
        id: recompsLoader
        anchors.fill: parent
        active: root.recompsMode
        visible: active && !root.detailOpen
        source: "RecompsView.qml"
        onLoaded: item.backToShelf.connect(function () { hop.gamesShelfMode = "covers" })
    }

    // ---- one game's page ----
    Flickable {
        id: page
        objectName: "gameDetail"
        Later { id: emuLater }
        visible: root.detailOpen
        anchors.fill: parent
        contentWidth: width; contentHeight: pageCol.implicitHeight + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        readonly property bool editable: root.detail.editable === true
        property string coverNote: ""
        property string playMsg: ""
        property bool confirmPlay: false
        property var emuChoice: ({})                         // the emulator picked in the setup panel, not saved yet: {program, args, label, kind}
        readonly property var emuNow: emuChoice.program ? emuChoice : (emu.set === true ? ({ program: emu.program, args: emu.args, label: emu.label, kind: (emu.args && emu.args.length === 2 && emu.args[0] === "run") ? "flatpak" : "" }) : ({}))
        readonly property var emuFound: root.detailOpen ? hop.installedEmulators(root.detail.system || "") : []
        property string emuMsg: ""
        readonly property var emu: { root.detailRev; return root.detailOpen ? hop.emulatorFor(root.detail.system || "") : ({}) }
        readonly property var presets: root.detailOpen ? hop.emulatorPresets(root.detail.system || "") : []
        readonly property var activity: { root.detailRev; return root.detailOpen ? hop.gameActivity(root.openPath) : ({ launches: 0, lastPlayed: 0, lastPlayedText: "", seconds: 0, recent: "", firstText: "", beaten: false, beatenText: "", beatenSeconds: 0, daysToBeat: 0 }) }
        readonly property real coverWidth: Theme.compact ? Math.min(page.width - 2 * Theme.pad, 220) : 240
        function durationText(sec) { return sec >= 3600 ? Math.floor(sec / 3600) + " h " + Math.floor((sec % 3600) / 60) + " min" : Math.max(1, Math.floor(sec / 60)) + " min" }
        readonly property var launch: { root.detailRev; return root.detailOpen ? hop.gameLaunch(root.openPath) : ({}) }
        function playClicked() {
            playMsg = ""
            if (launch.how === "program" && launch.ask) { confirmPlay = true; return }
            playMsg = hop.launchGame(root.openPath)
        }
        readonly property bool liveOn: hop.netAppsBuilt && !!hop.kick && hop.netAllowedApps.indexOf("kick") >= 0   // the panel exists only once kick is allowed (settings > apps): otherwise it would be empty room
        readonly property bool wide: liveOn && width >= 800                        // room on the right of the page for the live panel
        readonly property real panelW: Math.max(300, Math.min(560, width * 0.38))
        readonly property real colW: wide ? width - panelW - 24 : Math.min(width, 760)    // the page's own column

        GameLivePanel {   // one panel: in the free space on the right of the page when there is room, else under the back button
            id: livePanel
            parent: page.wide ? page.contentItem : livePlace
            visible: root.detailOpen && page.liveOn
            x: page.wide ? page.colW + 24 : 0
            y: page.wide ? 40 : 0
            width: page.wide ? page.panelW : Math.min(livePlace.width, 480)
            title: root.detail.title || ""
            active: visible
        }

        ColumnLayout {
            id: pageCol
            objectName: "gamePageCol"
            width: page.colW
            spacing: 12

            AbstractButton {
                id: backBtn
                objectName: "gameBack"
                hoverEnabled: true
                onClicked: root.closeDetail()
                Accessible.name: "back to the shelf"
                contentItem: Label { text: "‹ games"; color: backBtn.hovered ? Theme.accent : Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                background: Item {}
            }

            Item {   // narrow windows: the live panel sits here, under the back button
                id: livePlace
                objectName: "gameLivePlace"
                visible: root.detailOpen && page.liveOn && !page.wide
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? livePanel.implicitHeight : 0
            }
            Flow {
                Layout.fillWidth: true
                spacing: 24
                ColumnLayout {
                    width: page.coverWidth
                    spacing: 10
                    Rectangle {
                        id: bigCover
                        width: page.coverWidth
                        height: width * 1.5
                        color: root.detail.systemColor || Theme.panel
                        Image {   // a game installed on a phone: its own icon
                            visible: !bigImg.visible && !!root.detail.icon
                            source: root.detail.icon || ""
                            asynchronous: true
                            width: parent.width * 0.55; height: width
                            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: parent.height * 0.14 }
                            fillMode: Image.PreserveAspectFit
                            sourceSize.width: 256
                        }
                        Label {
                            visible: !bigImg.visible
                            anchors { fill: parent; margins: 14; topMargin: root.detail.icon ? parent.height * 0.62 : 14 }
                            text: root.detail.title || ""
                            color: "white"; wrapMode: Text.WordWrap; elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            font { family: Theme.font; pixelSize: Theme.fs(22); weight: Font.DemiBold }
                        }
                        Image {
                            id: bigImg
                            anchors.fill: parent
                            visible: !!root.detail.cover
                            source: root.detail.cover || ""
                            asynchronous: true; cache: false
                            fillMode: Image.PreserveAspectCrop
                            sourceSize.width: 600
                        }
                        Rectangle { anchors.fill: parent; color: "transparent"; border { width: 1; color: Qt.rgba(0, 0, 0, 0.45) } }
                    }

                    Rectangle {   // what has been played: free room under the cover (this computer only; Steam and other programs keep their own time)
                        objectName: "gameStatsCard"
                        visible: root.detailOpen
                        Layout.preferredWidth: page.coverWidth
                        implicitHeight: statsCol.implicitHeight + 16
                        color: Theme.panel
                        ColumnLayout {
                            id: statsCol
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                            spacing: 4
                            RowLayout {
                                spacing: 6
                                Crown { objectName: "gameCrown"; visible: page.activity.beaten === true }
                                Label {
                                    objectName: "gameStatsTotal"
                                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    text: page.activity.seconds >= 60 ? "played " + page.durationText(page.activity.seconds) + " in total" : (page.activity.launches > 0 ? "started " + (page.activity.launches === 1 ? "once" : page.activity.launches + " times") + ", no play time known" : "not played from here yet")
                                    color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(14); weight: Font.DemiBold }
                                }
                            }
                            Label {   // start to finish: the first time it was played, and once beaten, when and how long it took
                                objectName: "gameStatsSpan"
                                visible: text !== ""
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                text: {
                                    const a = page.activity
                                    if (a.beaten === true) return "beaten " + a.beatenText + (a.firstText !== "" && a.daysToBeat > 1 ? ", " + a.daysToBeat + " days after the first start" : "") + (a.beatenSeconds >= 60 ? " \u00B7 " + page.durationText(a.beatenSeconds) + " to finish" : "")
                                    return a.firstText !== "" ? "first played " + a.firstText : ""
                                }
                                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(12) }
                            }
                            Label {   // only today or yesterday: older plays are not listed, that would be too much to read
                                objectName: "gameStatsRecent"
                                visible: page.activity.recent !== ""
                                text: "played " + page.activity.recent
                                color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(12) }
                            }
                            PlainButton {
                                objectName: "gameBeatenToggle"
                                visible: page.editable
                                text: page.activity.beaten === true ? "not beaten after all" : "mark as beaten"
                                implicitHeight: 28
                                onClicked: hop.setGameBeaten(root.openPath, page.activity.beaten !== true)
                            }
                        }
                    }
                }

                ColumnLayout {
                    width: Math.max(220, page.colW - (Theme.compact ? 0 : 240 + 24 + 2))
                    spacing: 10
                    Label {
                        objectName: "gameTitle"
                        Layout.fillWidth: true
                        text: root.detail.title || ""
                        color: Theme.strong; wrapMode: Text.WordWrap
                        font { family: Theme.font; pixelSize: Theme.fs(30); weight: Font.Light }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: (root.detail.systemName || "") + (root.detail.source === "steam" ? " · Steam app " + root.detail.appId
                                                : root.detail.source === "gog" ? " · GOG game " + root.detail.appId
                                                : root.detail.source === "android" ? " · installed on this phone: " + root.detail.appId
                                                : root.detail.manual === true ? " · added by hand" : " · rom or disc image")
                        color: Theme.muted; wrapMode: Text.WordWrap
                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: root.detail.manual !== true && root.detail.source !== "android"
                        text: root.detail.path || ""
                        color: Theme.dim; elide: Text.ElideMiddle
                        font { family: Theme.font; pixelSize: Theme.fs(12) }
                    }

                    Rectangle {   // starting the game
                        objectName: "gamePlayBox"
                        visible: root.detailOpen
                        Layout.fillWidth: true
                        implicitHeight: playCol.implicitHeight + 16
                        color: Theme.panel
                        ColumnLayout {
                            id: playCol
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                            spacing: 8
                            Flow {
                                Layout.fillWidth: true
                                spacing: 10
                                PlainButton {
                                    objectName: "gamePlay"
                                    text: "\u25B6 play"; primary: true; implicitHeight: 40
                                    enabled: page.launch.canPlay === true
                                    onClicked: page.playClicked()
                                }
                                PlainButton {
                                    objectName: "gameAttachProgram"
                                    visible: page.editable && page.launch.how !== "steam" && hop.programsAvailable
                                    text: page.launch.how === "program" ? "change the program\u2026" : "choose the program to start\u2026"
                                    implicitHeight: 40
                                    onClicked: programDialog.open()
                                }
                                PlainButton {
                                    objectName: "gameDetachProgram"
                                    visible: page.editable && page.launch.how === "program"
                                    text: "forget the program"; implicitHeight: 40
                                    onClicked: { hop.clearGameProgram(root.openPath); page.confirmPlay = false }
                                }
                            }
                            RowLayout {   // what Hop-tunes saw of this game being started from here (this computer only)
                                Layout.fillWidth: true; spacing: 12
                                visible: page.activity.launches > 0 || page.activity.seconds > 0
                                Label {
                                    objectName: "gameActivityText"
                                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    text: {
                                        const a = page.activity
                                        let t = a.launches === 1 ? "started once" : "started " + a.launches + " times"
                                        if (a.lastPlayedText !== "") t += ", last " + a.lastPlayedText
                                        if (a.seconds >= 60) t += ", " + (a.seconds >= 3600 ? Math.floor(a.seconds / 3600) + " h " + Math.floor((a.seconds % 3600) / 60) + " min" : Math.floor(a.seconds / 60) + " min") + " played"
                                        return t + " (kept on this computer only)"
                                    }
                                    color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(12) }
                                }
                                PlainButton { objectName: "gameActivityClear"; visible: page.editable; text: "forget this"; implicitHeight: 28; onClicked: hop.clearGameActivity(root.openPath) }
                            }
                            Label {
                                objectName: "gamePlayProblem"
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                visible: text !== ""
                                text: page.launch.canPlay === true ? "" : (page.launch.problem || "") + (page.editable && page.launch.how !== "steam" && !hop.programsAvailable && hop.programsProblem !== "" ? "  " + hop.programsProblem : "")
                                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                            }
                            Label {
                                objectName: "gamePlayCommand"
                                Layout.fillWidth: true; elide: Text.ElideMiddle
                                visible: (page.launch.command || "") !== ""
                                text: "starts: " + (page.launch.command || "")
                                color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(12) }
                            }
                            Item {   // a program of your own: asked first, until you say otherwise (the column inside is held to the box's width: the live panel is beside it)
                                objectName: "gamePlayConfirm"
                                visible: page.confirmPlay
                                Layout.fillWidth: true; Layout.preferredWidth: 0; Layout.minimumWidth: 0
                                implicitHeight: confirmCol.implicitHeight
                                ColumnLayout {
                                id: confirmCol
                                width: parent.width
                                spacing: 6
                                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: "start this program?"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                                Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: page.launch.command || ""; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                                CheckBox {
                                    id: dontAsk; objectName: "gamePlayDontAsk"; text: "don\u2019t ask again for this game"; checked: false
                                    contentItem: Label { text: dontAsk.text; color: Theme.text2; leftPadding: dontAsk.indicator.width + 8; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                                }
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    PlainButton {
                                        objectName: "gamePlayConfirmStart"
                                        text: "start"; primary: true; implicitHeight: 36
                                        onClicked: {
                                            page.confirmPlay = false
                                            if (dontAsk.checked) hop.setGameLaunchAsk(root.openPath, false)
                                            page.playMsg = hop.launchGame(root.openPath)
                                        }
                                    }
                                    PlainButton { objectName: "gamePlayConfirmCancel"; text: "cancel"; implicitHeight: 36; onClicked: page.confirmPlay = false }
                                }
                            }
                            }
                            ColumnLayout {   // a rom: which emulator plays this system (kept on this computer only)
                                id: emuPanel
                                objectName: "gameEmulatorPanel"
                                visible: root.detail.source === "rom" && page.editable && hop.programsAvailable
                                Layout.fillWidth: true; Layout.preferredWidth: 0; Layout.minimumWidth: 0
                                spacing: 6
                                Label {
                                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    text: page.emu.set === true ? "emulator for " + (root.detail.systemName || "") + " games: " + page.emu.program
                                                                : "emulator for " + (root.detail.systemName || "") + " games: none chosen yet"
                                    color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) }
                                }
                                ThemedCombo {   // emulators already on this computer: the applications menu, integrated AppImages, Flatpak apps
                                    objectName: "gameEmulatorFound"
                                    Layout.fillWidth: true; Layout.maximumWidth: 460
                                    visible: page.emuFound.length > 0
                                    model: ["found on this computer\u2026"].concat(page.emuFound.map(function (f) { return f.label }))
                                    font { family: Theme.font; pixelSize: Theme.fs(14) }
                                    onActivated: function (i) {
                                        if (i > 0) {
                                            const f = page.emuFound[i - 1]
                                            page.emuChoice = f
                                            emuTemplate.text = f.template
                                            page.emuMsg = "chosen: " + f.label + ". check the arguments against your emulator\u2019s version."
                                        }
                                    }
                                }
                                ThemedCombo {
                                    objectName: "gameEmulatorPreset"
                                    Layout.fillWidth: true; Layout.maximumWidth: 360
                                    visible: page.presets.length > 0
                                    model: ["start from a known emulator\u2026"].concat(page.presets.map(function (p) { return p.name }))
                                    font { family: Theme.font; pixelSize: Theme.fs(14) }
                                    onActivated: function (i) {
                                        if (i > 0) { emuTemplate.text = page.presets[i - 1].template; page.emuMsg = (page.presets[i - 1].note ? page.presets[i - 1].note + ". " : "") + "check these arguments against your emulator\u2019s version." }
                                    }
                                }
                                TextField {
                                    id: emuTemplate
                                    objectName: "gameEmulatorTemplate"
                                    Layout.fillWidth: true
                                    maximumLength: 500
                                    selectByMouse: true
                                    color: Theme.text
                                    font { family: Theme.font; pixelSize: Theme.fs(14) }
                                    placeholderText: "arguments, with {rom} where the game goes (e.g. -f \"{rom}\")"; placeholderTextColor: Theme.dim
                                    text: page.emu.set === true ? page.emu.template : ""
                                    background: Rectangle { color: Theme.bg; border { width: emuTemplate.activeFocus ? 2 : 0; color: Theme.accent } }
                                    EditMenu {}
                                }
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    PlainButton { objectName: "gameEmulatorChoose"; text: "choose a file\u2026 (AppImage, program, .exe)"; implicitHeight: 36; onClicked: emulatorDialog.open() }
                                    PlainButton {
                                        objectName: "gameEmulatorSave"
                                        text: "use for all " + (root.detail.systemName || "") + " games"; implicitHeight: 36
                                        enabled: !!page.emuNow.program
                                        onClicked: page.emuMsg = hop.setEmulator(root.detail.system, page.emuNow, emuTemplate.text)
                                    }
                                    PlainButton {
                                        objectName: "gameEmulatorThisGame"
                                        text: "only for this game"; implicitHeight: 36
                                        enabled: !!page.emuNow.program
                                        onClicked: page.emuMsg = hop.setGameEmulator(root.openPath, page.emuNow, emuTemplate.text)
                                    }
                                    PlainButton { objectName: "gameEmulatorTest"; text: "test it"; implicitHeight: 36; visible: page.emu.set === true; onClicked: page.emuMsg = hop.testEmulator(root.detail.system) }
                                    PlainButton { objectName: "gameEmulatorForget"; text: "forget it"; implicitHeight: 36; visible: page.emu.set === true; onClicked: { hop.clearEmulator(root.detail.system); page.emuChoice = ({}); emuTemplate.text = "" } }
                                }
                                RunnableOffer { Layout.fillWidth: true }
                                Label {   // a Flatpak emulator only sees the folders it is allowed to
                                    objectName: "gameEmulatorFlatpakNote"
                                    Layout.fillWidth: true; wrapMode: Text.WordWrap; textFormat: Text.PlainText
                                    visible: page.emuNow.kind === "flatpak"
                                    text: "this emulator is a Flatpak: it can only open folders it has been allowed to. if it says it cannot find the game, allow the game\u2019s folder once in a terminal:  flatpak override --user --filesystem=\"" + (root.openPath || "").replace(/\/[^\/]*$/, "") + "\" " + (page.emuNow.args && page.emuNow.args.length > 1 ? page.emuNow.args[1] : "")
                                    color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(12) }
                                }
                                Label {
                                    objectName: "gameEmulatorMsg"
                                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    visible: text !== ""
                                    text: page.emuMsg
                                    color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                                }
                            }
                            Label {
                                objectName: "gamePlayMsg"
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                visible: text !== ""
                                text: page.playMsg
                                color: Theme.danger; font { family: Theme.font; pixelSize: Theme.fs(14) }
                            }
                        }
                    }
                    Label {
                        objectName: "gameCopyNote"
                        visible: root.copyNote !== ""
                        text: root.copyNote
                        color: Theme.text2
                        wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                    }
                    Label {
                        objectName: "gameMoveMsg"
                        visible: root.moveMsg !== ""
                        text: root.moveMsg
                        color: Theme.danger
                        wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 10
                        Button {
                            objectName: "gameChangeCover"
                            visible: page.editable
                            text: "change cover…"
                            onClicked: coverDialog.open()
                            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 150; implicitHeight: 40; color: "transparent"; border { width: 2; color: Theme.border } }
                        }
                        Button {
                            objectName: "gameRemoveManual"
                            visible: page.editable && root.detail.manual === true
                            text: "remove from the shelf"
                            onClicked: { const p = root.openPath; root.closeDetail(); hop.removeManualGame(p) }
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 180; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                        Button {
                            objectName: "gameEditTile"
                            visible: page.editable
                            text: "edit menu tile…"
                            Accessible.description: "choose which part of the cover the menu view's tile shows, or give it a picture of your own"
                            onClicked: tileEditor.openFor()
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 170; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                        Button {
                            objectName: "gameMoveToProfile"
                            visible: page.editable && root.detail.source !== "android" && hop.gameMoveTargets().length > 0
                            text: "move to another profile…"
                            Accessible.description: "hands this game to a profile without a PIN; it leaves this shelf"
                            onClicked: { root.moveMsg = ""; moveMenu.open() }
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 220; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                            Popup {
                                id: moveMenu
                                objectName: "gameMoveMenu"
                                y: parent.height
                                width: Math.min(300, root.width - 32)
                                padding: 6
                                background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.border } }
                                ColumnLayout {
                                    width: parent.width
                                    spacing: 2
                                    Label { text: "move to…"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } Layout.leftMargin: 8 }
                                    Repeater {
                                        model: moveMenu.opened ? hop.gameMoveTargets() : []
                                        delegate: Button {
                                            required property var modelData
                                            objectName: "gameMoveTo_" + modelData.name
                                            Layout.fillWidth: true
                                            readonly property bool censor: modelData.hidden && hop.blurHiddenProfiles
                                            text: modelData.name + (modelData.hidden ? "  (hidden)" : "")
                                            onClicked: {
                                                const p = root.openPath
                                                const msg = hop.moveGameToProfile(p, modelData.id)
                                                moveMenu.close()
                                                if (msg === "") root.closeDetail(); else root.moveMsg = msg
                                            }
                                            contentItem: Label { text: parent.text; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.fs(16) }
                                                                 layer.enabled: parent.censor; layer.textureSize: Qt.size(Math.max(1, Math.round(width / 12)), 2); layer.smooth: true }
                                            background: Rectangle { implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                                        }
                                    }
                                }
                            }
                        }
                        Button {
                            objectName: "gameCopyToProfile"
                            visible: page.editable && root.detail.source !== "android" && hop.gameMoveTargets().length > 0
                            text: "copy to another profile…"
                            Accessible.description: "puts this game on another profile\'s shelf too (a profile without a PIN); it stays here, and nothing of the game itself is copied: both point at the same file"
                            onClicked: { root.moveMsg = ""; root.copyNote = ""; copyMenu.open() }
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 220; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                            Popup {
                                id: copyMenu
                                objectName: "gameCopyMenu"
                                y: parent.height
                                width: Math.min(300, root.width - 32)
                                padding: 6
                                background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.border } }
                                ColumnLayout {
                                    width: parent.width
                                    spacing: 2
                                    Label { text: "copy to…"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } Layout.leftMargin: 8 }
                                    Repeater {
                                        model: copyMenu.opened ? hop.gameMoveTargets() : []
                                        delegate: Button {
                                            required property var modelData
                                            objectName: "gameCopyTo_" + modelData.name
                                            Layout.fillWidth: true
                                            readonly property bool censor: modelData.hidden && hop.blurHiddenProfiles
                                            text: modelData.name + (modelData.hidden ? "  (hidden)" : "")
                                            onClicked: {
                                                const p = root.openPath
                                                const msg = hop.copyGameToProfile(p, modelData.id)
                                                copyMenu.close()
                                                root.moveMsg = msg; root.copyNote = msg === "" ? "copied to " + modelData.name + ": it is on both shelves now, still the same file" : ""
                                            }
                                            contentItem: Label { text: parent.text; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.fs(16) }
                                                                 layer.enabled: parent.censor; layer.textureSize: Qt.size(Math.max(1, Math.round(width / 12)), 2); layer.smooth: true }
                                            background: Rectangle { implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                                        }
                                    }
                                }
                            }
                        }
                        Button {
                            objectName: "gameRemoveFromShelf"
                            visible: page.editable && root.detail.manual !== true
                            text: "remove from the shelf"
                            Accessible.description: "takes it off the shelf for good; your files are not touched. settings has a list to put it back."
                            onClicked: { const p = root.openPath; root.closeDetail(); hop.removeGameFromShelf(p) }
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 180; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                        Button {
                            objectName: "gameResetCover"
                            visible: page.editable && root.detail.customCover === true
                            text: "use the original"
                            onClicked: hop.clearGameCover(root.openPath)
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 150; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                    }
                    Label {
                        objectName: "gameCoverNote"
                        Layout.fillWidth: true
                        text: page.coverNote
                        visible: text !== ""
                        color: Theme.muted; wrapMode: Text.WordWrap
                        font { family: Theme.font; pixelSize: Theme.fs(13) }
                    }
                }
            }

            // ---- a cover from SteamGridDB: off until allowed, and needs the person's own key ----
            ColumnLayout {
                id: gridDbBox
                objectName: "gameGridDbBox"
                visible: page.editable && hop.netAppsBuilt
                Layout.fillWidth: true
                spacing: 8
                property bool picking: false
                property string pickNote: ""
                readonly property var db: hop.gridDb
                readonly property bool allowed: { hop.netAllowedApps; return hop.appNetAllowed("steamgriddb") }
                function begin() {
                    pickNote = ""
                    picking = true
                    if (allowed && hop.gridDbHasKey) startSearch()
                }
                function startSearch() {
                    if (!db) return
                    db.open()
                    if (root.detail.source === "steam" && root.detail.appId) db.gridsForSteam(root.detail.appId)
                    else if (root.detail.title) db.search(root.detail.title)
                }
                function end() { if (db) db.close(); picking = false; pickNote = "" }
                Connections { target: root; function onOpenPathChanged() { gridDbBox.end() } }
                Connections { target: hop; function onGridDbPicked(err) { if (err === "") gridDbBox.end(); else gridDbBox.pickNote = err } }

                Button {
                    objectName: "gameGridDbOpen"
                    visible: !gridDbBox.picking
                    text: "find a cover on SteamGridDB…"
                    onClicked: gridDbBox.begin()
                    contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    background: Rectangle { implicitWidth: 250; implicitHeight: 40; color: "transparent"; border { width: 2; color: Theme.border } }
                }

                // 1. permission, with what is sent
                ColumnLayout {
                    visible: gridDbBox.picking && !gridDbBox.allowed
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: "SteamGridDB is a website of game artwork. If you allow it, Hop-tunes sends it what you search for (a game's name or Steam id), your own SteamGridDB key and your internet address, like any visitor: no account, no cookies, nothing about Hop-tunes or your other games. It only does this while this cover picker is open, and only the cover you pick is kept (a copy in your profile). It talks to www.steamgriddb.com for the search and to SteamGridDB's own picture servers (like cdn2.steamgriddb.com) for the covers. Hop-tunes is not made or endorsed by SteamGridDB, and the covers belong to their artists."
                        color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                    }
                    RowLayout {
                        spacing: 10
                        Button {
                            objectName: "gameGridDbAllow"
                            text: "allow SteamGridDB"
                            onClicked: { hop.setAppNetAllowed("steamgriddb", true); if (hop.gridDbHasKey) gridDbBox.startSearch() }
                            contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 190; implicitHeight: 40; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
                        }
                        Button {
                            objectName: "gameGridDbCancel"
                            text: "not now"
                            onClicked: gridDbBox.end()
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 110; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                    }
                }

                // 2. the person's own key
                ColumnLayout {
                    visible: gridDbBox.picking && gridDbBox.allowed && !hop.gridDbHasKey
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: "paste your own SteamGridDB key. It is free: make one in your preferences on steamgriddb.com (log in, then preferences, then API). Hop-tunes keeps it in a file of its own in your profile on this computer, never in your profile backup, and sends it only to SteamGridDB."
                        color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 10
                        TextField {
                            id: keyField
                            objectName: "gameGridDbKey"
                            width: Math.min(380, Math.max(200, page.colW - (Theme.compact ? 0 : 264) - 20))
                            echoMode: TextInput.Password
                            selectByMouse: true
                            placeholderText: "your SteamGridDB key"; placeholderTextColor: Theme.dim
                            color: Theme.text
                            font { family: Theme.font; pixelSize: Theme.fs(15) }
                            onAccepted: saveKey.clicked()
                            background: Rectangle { color: Theme.panel; border { width: keyField.activeFocus ? 2 : 0; color: Theme.accent } }
                            EditMenu {}
                        }
                        Button {
                            id: saveKey
                            objectName: "gameGridDbSaveKey"
                            text: "save key"
                            onClicked: {
                                const err = hop.setGridDbKey(keyField.text)
                                gridDbBox.pickNote = err
                                if (err === "") { keyField.text = ""; gridDbBox.startSearch() }
                            }
                            contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 110; implicitHeight: 40; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
                        }
                        Button {
                            objectName: "gameGridDbCancelKey"
                            text: "cancel"
                            onClicked: gridDbBox.end()
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 90; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                    }
                }

                // 3. search and pick
                ColumnLayout {
                    visible: gridDbBox.picking && gridDbBox.allowed && hop.gridDbHasKey
                    Layout.fillWidth: true
                    spacing: 8
                    Flow {
                        Layout.fillWidth: true
                        spacing: 10
                        TextField {
                            id: dbSearch
                            objectName: "gameGridDbSearch"
                            width: Math.min(320, Math.max(200, page.colW - (Theme.compact ? 0 : 264) - 20))
                            selectByMouse: true
                            placeholderText: "game name"; placeholderTextColor: Theme.dim
                            text: root.detail.title || ""
                            color: Theme.text
                            font { family: Theme.font; pixelSize: Theme.fs(15) }
                            onAccepted: goSearch.clicked()
                            background: Rectangle { color: Theme.panel; border { width: dbSearch.activeFocus ? 2 : 0; color: Theme.accent } }
                            EditMenu {}
                        }
                        Button {
                            id: goSearch
                            objectName: "gameGridDbSearchGo"
                            text: "search"
                            onClicked: { gridDbBox.pickNote = ""; if (gridDbBox.db) { gridDbBox.db.open(); gridDbBox.db.search(dbSearch.text) } }
                            contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 100; implicitHeight: 40; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
                        }
                        Button {
                            objectName: "gameGridDbClose"
                            text: "close"
                            onClicked: gridDbBox.end()
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 90; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                        Button {
                            objectName: "gameGridDbForgetKey"
                            text: "remove my key"
                            onClicked: { hop.clearGridDbKey(); gridDbBox.picking = true }
                            contentItem: Label { text: parent.text; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 140; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                    }
                    Label {
                        objectName: "gameGridDbNote"
                        Layout.fillWidth: true
                        visible: text !== ""
                        wrapMode: Text.WordWrap
                        text: gridDbBox.pickNote !== "" ? gridDbBox.pickNote : (gridDbBox.db ? (gridDbBox.db.busy ? "working…" : gridDbBox.db.message) : "")
                        color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                    }
                    // games that matched the name: pick one to see its covers
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        visible: gridDbBox.db && gridDbBox.db.games.length > 0 && gridDbBox.db.grids.length === 0
                        Repeater {
                            model: gridDbBox.db ? gridDbBox.db.games : []
                            delegate: Button {
                                required property int index
                                required property var modelData
                                objectName: "gameGridDbGame_" + index
                                text: modelData.name + (modelData.verified ? "  ✓" : "")
                                onClicked: gridDbBox.db.gridsForGame(modelData.id)
                                contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(14) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                                background: Rectangle { implicitHeight: 36; implicitWidth: 40; color: parent.hovered ? Theme.hover : "transparent"; border { width: 1; color: Theme.borderSoft } }
                            }
                        }
                    }
                    // the covers: pick one
                    Flow {
                        Layout.fillWidth: true
                        spacing: 10
                        visible: gridDbBox.db && gridDbBox.db.grids.length > 0
                        Repeater {
                            model: gridDbBox.db ? gridDbBox.db.grids : []
                            delegate: AbstractButton {
                                id: gridCell
                                required property int index
                                required property var modelData
                                objectName: "gameGridDbGrid_" + index
                                width: Theme.compact ? 88 : 104; height: width * 1.5
                                hoverEnabled: true
                                onClicked: { gridDbBox.pickNote = "saving…"; hop.gridDbPick(root.openPath, modelData.url) }
                                Accessible.name: "cover " + (index + 1) + (modelData.author ? " by " + modelData.author : "")
                                background: Rectangle { color: Theme.panel; border { width: gridCell.hovered ? 2 : 1; color: gridCell.hovered ? Theme.accent : Theme.borderSoft } }
                                contentItem: Image {
                                    source: "image://steamgriddb/" + encodeURIComponent(gridCell.modelData.thumb)
                                    asynchronous: true; cache: false
                                    fillMode: Image.PreserveAspectCrop
                                    sourceSize.width: 220
                                }
                            }
                        }
                    }
                }
                Label {
                    objectName: "gameGridDbPickNote"
                    visible: !gridDbBox.picking && text !== ""
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: gridDbBox.pickNote
                    color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                }
            }

            Label { text: "title"; color: Theme.muted; visible: page.editable; font { family: Theme.font; pixelSize: Theme.fs(13) } }
            TextField {
                id: titleEdit
                objectName: "gameTitleEdit"
                visible: page.editable
                Layout.fillWidth: true
                maximumLength: 200
                selectByMouse: true
                color: Theme.text
                font { family: Theme.font; pixelSize: Theme.fs(17) }
                placeholderText: root.detail.scannedTitle || "title"; placeholderTextColor: Theme.dim
                text: root.detail.renamed ? root.detail.title : ""
                onEditingFinished: hop.setGameField(root.openPath, "title", text)
                background: Rectangle { color: Theme.panel; border { width: titleEdit.activeFocus ? 2 : 0; color: Theme.accent } }
                EditMenu {}
            }
            Label { text: "system (for a file hop-tunes could not place, or to move a game)"; color: Theme.muted; visible: page.editable; wrapMode: Text.WordWrap; Layout.fillWidth: true; font { family: Theme.font; pixelSize: Theme.fs(13) } }
            ThemedCombo {
                id: systemPick
                objectName: "gameSystemPick"
                visible: page.editable
                Layout.fillWidth: true; Layout.maximumWidth: 360
                readonly property var choices: [{ key: "", name: "as hop-tunes found it" }].concat(hop.gameSystemChoices())
                model: choices.map(function (c) { return c.name })
                font { family: Theme.font; pixelSize: Theme.fs(15) }
                currentIndex: {
                    if (root.detail.systemChosen !== true) return 0
                    for (let i = 1; i < choices.length; ++i) if (choices[i].key === root.detail.system) return i
                    return 0
                }
                onActivated: function (i) { hop.setGameField(root.openPath, "system", choices[i].key) }
            }
            // ---- info (like a film's page): all of it typed by the person, nothing is looked up ----
            Rectangle {
                id: infoBox
                objectName: "gameInfoBox"
                Layout.fillWidth: true
                implicitHeight: infoCol.implicitHeight + 24
                color: Theme.panel
                ColumnLayout {
                    id: infoCol
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                    spacing: 8
                    Label { text: "info"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17); weight: Font.DemiBold } }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Repeater {
                            model: [["year", "year", 90], ["developer", "developer", 200], ["publisher", "publisher", 200], ["genre", "genre", 200]]
                            delegate: TextField {
                                required property var modelData
                                objectName: "gameInfo_" + modelData[0]
                                visible: page.editable || text !== ""
                                readOnly: !page.editable
                                width: modelData[2]
                                maximumLength: modelData[0] === "year" ? 12 : 200
                                selectByMouse: true
                                color: Theme.text
                                font { family: Theme.font; pixelSize: Theme.fs(15) }
                                placeholderText: modelData[1]; placeholderTextColor: Theme.dim
                                text: root.detail[modelData[0]] || ""
                                onEditingFinished: if (page.editable) hop.setGameField(root.openPath, modelData[0], text)
                                background: Rectangle { color: Theme.bg; border { width: parent.activeFocus ? 2 : 0; color: Theme.accent } }
                                EditMenu {}
                            }
                        }
                    }
                    TextField {
                        objectName: "gameInfo_tagline"
                        Layout.fillWidth: true
                        visible: page.editable || text !== ""
                        readOnly: !page.editable
                        maximumLength: 200
                        selectByMouse: true
                        color: Theme.text
                        font { family: Theme.font; pixelSize: Theme.fs(15); italic: true }
                        placeholderText: "tagline"; placeholderTextColor: Theme.dim
                        text: root.detail.tagline || ""
                        onEditingFinished: if (page.editable) hop.setGameField(root.openPath, "tagline", text)
                        background: Rectangle { color: Theme.bg; border { width: parent.activeFocus ? 2 : 0; color: Theme.accent } }
                        EditMenu {}
                    }
                    TextArea {
                        objectName: "gameInfo_overview"
                        Layout.fillWidth: true; Layout.preferredHeight: 90
                        visible: page.editable || text !== ""
                        readOnly: !page.editable
                        wrapMode: TextArea.Wrap
                        selectByMouse: true
                        color: Theme.text
                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                        placeholderText: "overview: what the game is about, in your words"; placeholderTextColor: Theme.dim
                        text: root.detail.overview || ""
                        onActiveFocusChanged: if (!activeFocus && page.editable) hop.setGameField(root.openPath, "overview", text)
                        background: Rectangle { color: Theme.bg; border { width: parent.activeFocus ? 2 : 0; color: Theme.accent } }
                        EditMenu {}
                    }
                    // tags: they sort the shelf and the shelf's search finds them
                    Flow {
                        Layout.fillWidth: true
                        spacing: 6
                        Label { text: "tags"; color: Theme.muted; anchors.verticalCenter: undefined; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        Repeater {
                            model: root.detail.tags || []
                            delegate: AbstractButton {
                                id: myTag
                                required property string modelData
                                objectName: "gameTag_" + modelData
                                implicitHeight: 28
                                implicitWidth: myTagLabel.implicitWidth + 24
                                hoverEnabled: true
                                onClicked: if (page.editable) hop.removeGameTag(root.openPath, modelData)
                                Accessible.name: "tag " + modelData + (page.editable ? ", click to remove" : "")
                                ToolTip.visible: hovered && page.editable; ToolTip.text: "click to remove"
                                background: Rectangle { radius: height / 2; color: myTag.hovered && page.editable ? Theme.hover : "transparent"; border { width: 1; color: Theme.borderSoft } }
                                contentItem: Label { id: myTagLabel; text: "#" + myTag.modelData; color: Theme.text2; verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                            }
                        }
                        TextField {
                            id: newTag
                            objectName: "gameTagAdd"
                            visible: page.editable
                            width: 170; height: 28
                            maximumLength: 30
                            selectByMouse: true
                            color: Theme.text
                            font { family: Theme.font; pixelSize: Theme.fs(13) }
                            placeholderText: "add a tag, press enter"; placeholderTextColor: Theme.dim
                            onAccepted: { hop.addGameTag(root.openPath, text); text = "" }
                            background: Rectangle { radius: height / 2; color: Theme.bg; border { width: newTag.activeFocus ? 2 : 1; color: newTag.activeFocus ? Theme.accent : Theme.borderSoft } }
                            EditMenu {}
                        }
                    }
                }
            }

            // ---- offline reviews: yours alone, kept in this profile, never posted. Every part is optional. ----
            Rectangle {
                id: reviewBox
                objectName: "gameReviewBox"
                Layout.fillWidth: true
                implicitHeight: reviewCol.implicitHeight + 24
                color: Theme.panel
                property int score: root.detail.reviewScore || 0
                property int stars: root.detail.reviewStars || 0
                property string recommend: root.detail.reviewRecommend || ""
                function save(sc, st, rc) { hop.setGameReview(root.openPath, sc, st, rc, reviewText.text) }
                ColumnLayout {
                    id: reviewCol
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                    spacing: 8
                    Label { text: "offline reviews"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17); weight: Font.DemiBold } }
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: "your honest take, only for you: nothing is posted, nobody judges it, and every part is optional."
                        color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 16
                        Row {   // 1 to 10
                            spacing: 6
                            Label { text: "score"; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                            ThemedCombo {
                                objectName: "gameReviewScore"
                                enabled: page.editable
                                width: 90
                                model: ["-"].concat(["1", "2", "3", "4", "5", "6", "7", "8", "9", "10"])
                                currentIndex: reviewBox.score
                                font { family: Theme.font; pixelSize: Theme.fs(15) }
                                onActivated: function (i) { reviewBox.save(i, reviewBox.stars, reviewBox.recommend) }
                            }
                            Label { text: "/ 10"; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        }
                        Row {   // 1 to 5 stars; the same star again takes it back
                            spacing: 2
                            Label { text: "stars"; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter; rightPadding: 6; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                            Repeater {
                                model: 5
                                delegate: AbstractButton {
                                    id: starBtn
                                    required property int index
                                    objectName: "gameReviewStar_" + (index + 1)
                                    enabled: page.editable
                                    width: 30; height: 30
                                    onClicked: reviewBox.save(reviewBox.score, reviewBox.stars === index + 1 ? 0 : index + 1, reviewBox.recommend)
                                    Accessible.name: (index + 1) + " star" + (index ? "s" : "")
                                    contentItem: Label { text: starBtn.index < reviewBox.stars ? "★" : "☆"; color: starBtn.index < reviewBox.stars ? Theme.accent : Theme.muted; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: Theme.fs(22) }
                                    background: Item {}
                                }
                            }
                        }
                        Row {   // recommended or not; clicking the chosen one clears it
                            spacing: 6
                            Repeater {
                                model: [["yes", "recommended"], ["no", "not recommended"]]
                                delegate: AbstractButton {
                                    id: recBtn
                                    required property var modelData
                                    objectName: "gameReviewRecommend_" + modelData[0]
                                    readonly property bool on: reviewBox.recommend === modelData[0]
                                    enabled: page.editable
                                    implicitHeight: 30; implicitWidth: recLabel.implicitWidth + 24
                                    onClicked: reviewBox.save(reviewBox.score, reviewBox.stars, on ? "" : modelData[0])
                                    background: Rectangle { radius: height / 2; color: recBtn.on ? Theme.accent : "transparent"; border { width: recBtn.on ? 0 : 1; color: Theme.borderSoft } }
                                    contentItem: Label { id: recLabel; text: recBtn.modelData[1]; color: recBtn.on ? Theme.ink : Theme.text2; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                                }
                            }
                        }
                    }
                    TextArea {
                        id: reviewText
                        objectName: "gameReviewText"
                        Layout.fillWidth: true; Layout.preferredHeight: 150
                        readOnly: !page.editable
                        wrapMode: TextArea.Wrap
                        selectByMouse: true
                        color: Theme.text
                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                        placeholderText: "write as much as you like …"; placeholderTextColor: Theme.dim
                        text: root.detail.reviewText || ""
                        onActiveFocusChanged: if (!activeFocus && page.editable) reviewBox.save(reviewBox.score, reviewBox.stars, reviewBox.recommend)
                        background: Rectangle { color: Theme.bg; border { width: reviewText.activeFocus ? 2 : 0; color: Theme.accent } }
                        EditMenu {}
                    }
                }
            }
            Label { text: "notes"; color: Theme.muted; visible: page.editable; font { family: Theme.font; pixelSize: Theme.fs(13) } }
            TextArea {
                id: notesEdit
                objectName: "gameNotes"
                visible: page.editable
                Layout.fillWidth: true; Layout.preferredHeight: 130
                wrapMode: TextArea.Wrap
                selectByMouse: true
                color: Theme.text
                font { family: Theme.font; pixelSize: Theme.fs(15) }
                placeholderText: "your own notes: how far you got, which version, a cheat …"; placeholderTextColor: Theme.dim
                text: root.detail.notes || ""
                onActiveFocusChanged: if (!activeFocus) hop.setGameField(root.openPath, "notes", text)
                background: Rectangle { color: Theme.panel; border { width: notesEdit.activeFocus ? 2 : 0; color: Theme.accent } }
                EditMenu {}
            }
            // ---- offline replies, at the very bottom: the conversation stays on this computer ----
            Rectangle {
                id: replyBox
                objectName: "gameReplyBox"
                Layout.fillWidth: true
                implicitHeight: replyCol.implicitHeight + 24
                color: Theme.panel
                ColumnLayout {
                    id: replyCol
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                    spacing: 8
                    Label { text: "offline replies"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17); weight: Font.DemiBold } }
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: "talk about this game here: replies stay in this profile on this computer, nothing is posted or sent."
                        color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                    }
                    Repeater {
                        model: root.detail.replies || []
                        delegate: Rectangle {
                            id: replyItem
                            required property var modelData
                            required property int index
                            objectName: "gameReply_" + index
                            Layout.fillWidth: true
                            implicitHeight: replyInner.implicitHeight + 16
                            color: Theme.bg
                            ColumnLayout {
                                id: replyInner
                                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { visible: replyItem.modelData.ai === true; text: "AI"; color: Theme.ink; leftPadding: 6; rightPadding: 6
                                            font { family: Theme.font; pixelSize: Theme.fs(11); weight: Font.Bold }
                                            background: Rectangle { radius: 8; color: "#ff8fb8" } }
                                    Label { text: replyItem.modelData.by || "me"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13); weight: Font.Medium } }
                                    Label { text: Qt.formatDateTime(new Date(replyItem.modelData.at * 1000), "d MMM yyyy, hh:mm"); color: Theme.muted; Layout.fillWidth: true; font { family: Theme.font; pixelSize: Theme.fs(12) } }
                                    AbstractButton {
                                        objectName: "gameReplyRemove_" + replyItem.index
                                        visible: page.editable
                                        implicitWidth: 60; implicitHeight: 24
                                        onClicked: hop.removeGameReply(root.openPath, replyItem.modelData.id)
                                        Accessible.name: "delete this reply"
                                        contentItem: Label { text: "delete"; color: Theme.muted; horizontalAlignment: Text.AlignRight; font { family: Theme.font; pixelSize: Theme.fs(12) } }
                                        background: Item {}
                                    }
                                }
                                Label { Layout.fillWidth: true; text: replyItem.modelData.text; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                            }
                        }
                    }
                    TextArea {
                        id: replyText
                        objectName: "gameReplyText"
                        visible: page.editable
                        Layout.fillWidth: true; Layout.preferredHeight: 80
                        wrapMode: TextArea.Wrap
                        selectByMouse: true
                        color: Theme.text
                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                        placeholderText: "write a reply …"; placeholderTextColor: Theme.dim
                        background: Rectangle { color: Theme.bg; border { width: replyText.activeFocus ? 2 : 0; color: Theme.accent } }
                        EditMenu {}
                    }
                    PlainButton {
                        objectName: "gameReplyAdd"
                        visible: page.editable
                        text: "reply"; primary: true; implicitHeight: 36
                        enabled: replyText.text.trim() !== ""
                        onClicked: { hop.addGameReply(root.openPath, replyText.text); replyText.text = "" }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: "your title, system, notes and cover are saved in this profile, on this computer only. hop-tunes never opens or runs a game."
                color: Theme.muted; wrapMode: Text.WordWrap
                font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
        }
    }

    // ---- the menu tile's editor: drag the picture, zoom it, or give the tile a picture of your own. Only the menu view uses this. ----
    Popup {
        id: tileEditor
        objectName: "gameTileEditor"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        padding: 16
        width: Math.min(360, root.width - 24)
        property double zoom: 1.0
        property double panX: 0.0
        property double panY: 0.0
        property string note: ""
        readonly property string pic: root.detail.tile ? root.detail.tile : (root.detail.cover ? root.detail.cover : "")
        function openFor() { zoom = root.detail.tileZoom || 1; panX = root.detail.tilePanX || 0; panY = root.detail.tilePanY || 0; note = ""; open() }
        function save() { hop.setGameTileFrame(root.openPath, zoom, panX, panY) }
        onClosed: save()
        background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.border } }
        contentItem: ColumnLayout {
            objectName: "gameTileEditorBody"
            spacing: 10
            Label { text: "menu tile"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(20) } }
            Label {
                text: tileEditor.pic === "" ? "this game has no picture yet: choose one of your own." : "drag the picture to move it, scroll or use the slider to zoom."
                color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Item {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 196; implicitHeight: 280
                Rectangle { anchors.fill: parent; anchors.margins: -2; color: "transparent"; border { width: 2; color: Theme.border } }
                TileArt {
                    id: tileArt
                    objectName: "gameTileEditorArt"
                    anchors.fill: parent
                    source: tileEditor.pic
                    zoom: tileEditor.zoom; panX: tileEditor.panX; panY: tileEditor.panY
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.OpenHandCursor
                    property real lx: 0; property real ly: 0
                    onPressed: function (m) { lx = m.x; ly = m.y }
                    onPositionChanged: function (m) {
                        if (tileArt.spillX > 0) tileEditor.panX = Math.max(-1, Math.min(1, tileEditor.panX - (m.x - lx) / tileArt.spillX))
                        if (tileArt.spillY > 0) tileEditor.panY = Math.max(-1, Math.min(1, tileEditor.panY - (m.y - ly) / tileArt.spillY))
                        lx = m.x; ly = m.y
                    }
                    onWheel: function (w) { tileEditor.zoom = Math.max(1, Math.min(4, tileEditor.zoom + w.angleDelta.y / 1200)) }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: "zoom"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                Slider {
                    objectName: "gameTileZoom"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    from: 1; to: 4; stepSize: 0.05
                    value: tileEditor.zoom
                    onMoved: tileEditor.zoom = value
                    Accessible.name: "zoom"
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                PlainButton { objectName: "gameTileOwn"; text: "my own picture…"; implicitHeight: 36; onClicked: tileDialog.open() }
                PlainButton { objectName: "gameTileOwnRemove"; text: "remove my picture"; implicitHeight: 36; visible: !!root.detail.tile
                              onClicked: { hop.clearGameTile(root.openPath); tileEditor.zoom = 1; tileEditor.panX = 0; tileEditor.panY = 0 } }
                PlainButton { objectName: "gameTileReset"; text: "centre it"; implicitHeight: 36; onClicked: { tileEditor.zoom = 1; tileEditor.panX = 0; tileEditor.panY = 0 } }
                PlainButton { objectName: "gameTileDone"; text: "done"; primary: true; implicitHeight: 36; onClicked: tileEditor.close() }
            }
            Label { visible: tileEditor.note !== ""; text: tileEditor.note; color: Theme.danger; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                    font { family: Theme.font; pixelSize: Theme.fs(14) } }
        }
    }
    FileDialog {
        id: tileDialog
        title: "choose a picture for the menu tile"
        nameFilters: ["pictures (*.png *.jpg *.jpeg *.webp *.bmp)"]
        onAccepted: {
            tileEditor.note = hop.setGameTilePicture(root.openPath, selectedFile)
            tileEditor.zoom = 1; tileEditor.panX = 0; tileEditor.panY = 0
        }
    }

    FileDialog {   // the emulator that plays a system
        id: emulatorDialog
        title: "choose the emulator program"
        onAccepted: { page.emuChoice = { program: selectedFile.toString(), args: [], label: "", kind: "" }; page.emuMsg = "chosen: " + selectedFile.toString().replace("file://", "") }
    }
    FileDialog {   // the program a game starts
        id: programDialog
        title: "choose the program that starts this game"
        onAccepted: page.playMsg = hop.setGameProgram(root.openPath, selectedFile)
    }
    FileDialog {   // programs added to the shelf as games
        id: addProgramsDialog
        title: "choose programs to add as games"
        fileMode: FileDialog.OpenFiles
        onAccepted: root.addNote = hop.addGamesByUrls(selectedFiles)
    }
    // programs dragged from the file manager onto the shelf are added as games (one each)
    DropArea {
        id: shelfDrop
        objectName: "gamesProgramDrop"
        anchors.fill: parent
        enabled: !root.detailOpen && !hop.guest
        onDropped: function (drop) { const paths = Theme.droppedPaths(drop); if (paths.length > 0) root.addNote = hop.addGamesByUrls(paths) }
        Rectangle {
            objectName: "gamesProgramDropHighlight"
            anchors.fill: parent; z: 50
            visible: shelfDrop.containsDrag
            color: "transparent"; border { width: 3; color: Theme.accent }
        }
    }
    FileDialog {
        id: coverDialog
        title: "choose a cover picture"
        nameFilters: ["pictures (*.png *.jpg *.jpeg *.webp *.bmp)"]
        onAccepted: {
            const err = hop.setGameCover(root.openPath, selectedFile)
            page.coverNote = err
        }
    }
    Connections { target: root; function onOpenPathChanged() { page.contentY = 0; page.confirmPlay = false; page.playMsg = ""; page.emuChoice = ({}); page.emuMsg = ""; emuLater.run(function () { emuTemplate.text = page.emu.set === true ? page.emu.template : "" }) } }
    Connections {
        target: hop
        function onGameDetailChanged() { root.detailRev++; page.coverNote = "" }
    }
}
