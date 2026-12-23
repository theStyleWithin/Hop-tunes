// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// The games "menu" view: the same pages of glass tiles as the apps tab (five across and three down on a computer, three across on a phone, page dots
// on top), with each game's cover standing in its glass and its name underneath. It can be arranged the way the apps tab can: a mouse drags a game at
// once, a touch screen long-presses first; drop it on any spot (also on another page), on another game to swap, or on a folder to file it there.
// The arrangement is kept in the person's profile (hop.gamesLayout). While the search or a system chip narrows the shelf, the menu shows just what
// matches, in the arranged order, and cannot be rearranged (the arrangement is of all the games).
Item {
    id: root
    objectName: "gamesMenu"
    signal openGame(string path)

    // "" = the games shelf; "library" | "installed" = the person's own recomps (the same menu, over their own lists, with their own arrangement and look)
    property string section: ""
    property bool favOnly: false                                // recomps: only the ones with the star
    onFavOnlyChanged: if (recomp) later.restart()
    property string query: ""                                  // recomps: what the page's search box narrows to
    readonly property bool recomp: section !== ""
    readonly property string noun: recomp ? "recomp" : "game"
    readonly property string bgId: recomp ? hop.recompsBackground : hop.gamesBackground
    readonly property int dimPct: recomp ? hop.recompsDim : hop.gamesDim
    readonly property int tileStep: recomp ? hop.recompsTileSize : hop.gamesTileSize
    readonly property string schemeName: !recomp ? "games" : (section === "installed" ? "recompsInstalled" : "recompsLibrary")
    function setBg(id) { if (recomp) hop.setRecompsBackground(id); else root.setBg(id) }
    function setDim(v) { if (recomp) hop.recompsDim = v; else hop.gamesDim = v }
    function setTile(v) { if (recomp) hop.recompsTileSize = v; else hop.gamesTileSize = v }
    function allList() { return recomp ? hop.recomps.shelfItems(section, "") : hop.games.allItems() }
    function shownList() { return recomp ? hop.recomps.shelfItems(section, query, favOnly) : hop.games.shelfItems() }
    onQueryChanged: if (recomp) later.restart()

    // a picture of the person's own can be behind the menu (the same pictures as the apps tab, chosen separately): then the glass and the labels follow how bright it is
    readonly property var customPicture: {
        const l = hop.appsBackgrounds
        for (let i = 0; i < l.length; ++i) if (l[i].id === root.bgId) return l[i]
        return null
    }
    readonly property bool custom: customPicture !== null
    readonly property real effectiveLuma: custom ? customPicture.luma * (1 - root.dimPct / 100) : (Theme.light ? 1 : 0)
    readonly property string look: custom ? (effectiveLuma >= 0.5 ? "light" : "dark") : (Theme.light ? "light" : "dark")
    readonly property color labelColor: look === "light" ? "#26282b" : "#e9e9ec"
    readonly property color labelDim: look === "light" ? "#6c7075" : "#9a9aa2"

    // ---- what there is ----
    property var all: []                                     // every game: [{ id, path, title, systemName, systemColor, cover, icon, tile, zoom, panX, panY }]
    property var byId: ({})
    property var shown: []                                   // what the shelf's filters let through, in the arranged order
    readonly property bool filtered: shown.length !== all.length
    readonly property var layout: recomp ? hop.recompLayout(section) : hop.gamesLayout
    Binding { target: root.layout; property: "form"; value: Theme.compact ? "phone" : "wide" }   // the wide and the phone layouts are kept apart
    function refresh() {
        const a = root.allList()
        const m = ({})
        for (let i = 0; i < a.length; ++i) m[a[i].id] = a[i]
        all = a; byId = m
        if (a.length > 0 && (recomp || !hop.gamesStatus.scanning)) layout.setKnownApps(a.map(function (g) { return g.id }))   // (a game that is gone leaves the layout; an empty shelf leaves it alone)
        const s = root.shownList()
        if (s.length === a.length) { shown = a; syncPages(); return }
        // narrowed: the matching games in the order of the arrangement (a game in a folder follows the folder)
        const want = ({})
        for (let i = 0; i < s.length; ++i) want[s[i].id] = true
        const out = []
        const used = ({})
        const top = layout.usedSlots()
        for (let sl = 0; sl < top; ++sl) {
            const it = layout.itemAt(sl)
            if (it.indexOf("app:") === 0) { const id = it.substring(4); if (want[id] && !used[id]) { used[id] = true; out.push(byId[id]) } }
            else if (it.indexOf("folder:") === 0) {
                const f = folderById(it.substring(7))
                if (f) for (let k = 0; k < f.members.length; ++k) { const id = f.members[k]; if (want[id] && !used[id]) { used[id] = true; out.push(byId[id]) } }
            }
        }
        for (let i = 0; i < s.length; ++i) if (!used[s[i].id]) out.push(s[i])
        shown = out
        syncPages()
    }
    Component.onCompleted: refresh()
    Timer { id: later; interval: 40; onTriggered: root.refresh() }
    Connections {
        target: root.recomp ? null : hop.games
        function onCountChanged() { later.restart() }
        function onModelReset() { later.restart() }
    }
    Connections {
        target: root.recomp ? hop.recomps : null
        function onLibraryChanged() { later.restart() }
        function onInstallChanged() { later.restart() }
    }
    Connections {
        target: root.layout
        function onChanged() { if (root.filtered) later.restart() }
        function onReloaded() { later.restart() }       // a profile's arrangement was loaded: report which games exist
    }
    Connections {
        target: (!root.recomp && hop.games) ? hop : null
        function onGamesStatusChanged() { later.restart() }   // (the shelf is only compared with the arrangement when the scan has finished)
    }
    function gameById(id) { return byId[id] || null }
    function folderById(id) { const l = layout.folders; for (let i = 0; i < l.length; ++i) if (l[i].id === id) return l[i]; return null }

    property string openFolder: ""                           // the id of the folder that is open ("" = the main grid)
    readonly property var openFolderData: { layout.revision; return openFolder === "" ? null : folderById(openFolder) }
    onOpenFolderDataChanged: if (openFolder !== "" && openFolderData === null) { openFolder = "" }   // (a folder that was deleted)
    property bool arranging: false                           // touch screens: a long press arranges (then a drag moves a tile); a mouse can always drag
    property string menuItem: ""                             // what the open context menu is for ("app:<id>", "folder:<id>")
    property string renaming: ""                             // the folder being renamed

    // what is in slot i of the page being shown: "app:<id>", "folder:<id>" or "" (free)
    function itemAtSlot(i) {
        layout.revision
        if (filtered) return i < shown.length ? "app:" + shown[i].id : ""
        if (openFolder === "") return layout.itemAt(i)
        const f = openFolderData
        if (!f) return ""
        const k = f.cells.indexOf(i)                          // each app has its own spot in the folder (free spots stay free)
        return k >= 0 ? (f.members[k].indexOf("folder:") === 0 ? f.members[k] : "app:" + f.members[k]) : ""   // (a folder inside a folder is a member named "folder:<id>")
    }
    readonly property int usedSlots: {
        layout.revision
        if (filtered) return shown.length
        return openFolder === "" ? layout.usedSlots() : (openFolderData ? (openFolderData.cells.length > 0 ? Math.max.apply(null, openFolderData.cells) + 1 : 0) : 0)
    }
    // "3 games", or "3 games, 2 folders" when folders sit inside it
    function folderCount(f) {
        let folders = 0
        for (let i = 0; i < f.members.length; ++i) if (f.members[i].indexOf("folder:") === 0) ++folders
        const games = f.members.length - folders
        const g = games === 1 ? "1 " + root.noun : games + " " + root.noun + "s"
        return folders === 0 ? g : (games === 0 ? "" : g + ", ") + (folders === 1 ? "1 folder" : folders + " folders")
    }
    function openTheFolder(id) { openFolder = id; goTo(0) }
    readonly property string parentFolder: { layout.revision; return openFolder === "" ? "" : layout.parentOf(openFolder) }   // the folder this one sits in ("" = the main grid)
    function closeFolder() { openFolder = parentFolder; goTo(0) }   // one level up
    function goBack() { if (themesPanel.opened) { themesPanel.opened = false; return true } if (renaming !== "") { renaming = ""; return true } if (arranging) { arranging = false; return true } if (openFolder !== "") { closeFolder(); return true } return false }
    readonly property bool canArrange: !filtered

    // tile size 1x, 2x, 3x: a bigger tile means fewer on a page (computer 5x3, 4x2, 4x1; phone 3x3, 2x2, 1x1)
    readonly property int sizeStep: Math.max(1, Math.min(3, root.tileStep))
    readonly property int cols: Theme.compact ? [3, 2, 1][sizeStep - 1] : [5, 4, 4][sizeStep - 1]
    readonly property int rows: [3, 2, 1][sizeStep - 1]
    readonly property int perPage: cols * rows
    readonly property int maxPages: Math.floor(layout.maxSlots / perPage)
    readonly property int pageCount: Math.min(maxPages, Math.max(1, Math.ceil(usedSlots / perPage)) + ((arranging || dragActive) && canArrange && openFolder === "" ? 1 : 0))
    property int page: 0
    ListModel { id: pageModel }   // (not a plain number: a number as a model rebuilds every page when it changes, which would destroy the tile being dragged)
    function syncPages() {
        while (pageModel.count < pageCount) pageModel.append({})
        while (pageModel.count > pageCount) pageModel.remove(pageModel.count - 1)
    }
    onPageCountChanged: { syncPages(); if (page >= pageCount) goTo(Math.max(0, pageCount - 1)) }
    readonly property real dotsH: 40
    readonly property real cellW: width / cols
    readonly property real cellH: Math.max(1, (height - dotsH) / rows)
    readonly property real tileSide: Math.max(48, Math.min(132 * [1, 1.4, 1.8][sizeStep - 1], cellW - 20, cellH - 56))
    function goTo(i) { page = Math.max(0, Math.min(pageCount - 1, i)); pages.positionViewAtIndex(page, ListView.Beginning) }

    // ---- dragging: a tile follows the pointer, the spot under it is lit, and it is dropped where the pointer is let go ----
    property string dragItem: ""                             // "app:<id>" or "folder:<id>" while a drag is going on
    readonly property bool dragActive: dragItem !== ""
    property real dragX: 0
    property real dragY: 0
    property var dragSource: undefined         // the drag handler holding the mouse: if it ends or is destroyed mid-drag the drag is cancelled (never stuck)
    readonly property int hoverSlot: dragActive ? slotAt(dragX, dragY) : -1
    readonly property string hoverItem: hoverSlot >= 0 ? itemAtSlot(hoverSlot) : ""
    function slotAt(px, py) {
        if (py < dotsH) return -1                      // (above the grid: the page dots)
        const c = Math.max(0, Math.min(cols - 1, Math.floor(px / cellW))), r = Math.max(0, Math.min(rows - 1, Math.floor((py - dotsH) / cellH)))   // the walls: past an edge is the nearest spot
        return page * perPage + r * cols + c
    }
    function dotAt(px, py) {   // the page dot under the pointer, or -1
        for (let i = 0; i < pageCount; ++i) {
            let d = null
            for (let k = 0; k < dots.children.length; ++k) if (dots.children[k].objectName === "gamesMenuDot_" + i) d = dots.children[k]
            if (!d) continue
            const p = d.mapToItem(root, 0, 0)
            if (px >= p.x - 10 && px <= p.x + d.width + 10 && py >= p.y - 10 && py <= p.y + d.height + 10) return i
        }
        return -1
    }
    function beginDrag(item, scenePos) {
        if (!canArrange) return
        const p = root.mapFromItem(null, scenePos.x, scenePos.y)
        dragX = Math.max(0, Math.min(width, p.x)); dragY = Math.max(0, Math.min(height, p.y))
        dragItem = item
        edgeTimer.stop()
    }
    function dragMove(scenePos) {
        const p = root.mapFromItem(null, scenePos.x, scenePos.y)
        dragX = Math.max(0, Math.min(width, p.x)); dragY = Math.max(0, Math.min(height, p.y))
        const nearEdge = dragY > dotsH && (dragX < 36 || dragX > width - 36)
        if (nearEdge) { if (!edgeTimer.running) edgeTimer.start() } else edgeTimer.stop()
    }
    function endDrag() {
        const item = dragItem
        edgeTimer.stop()
        if (item === "") return
        drop(item)
        dragItem = ""
        dragSource = undefined
    }
    function cancelDrag() {   // nothing moves: the tile stays where it was
        edgeTimer.stop()
        dragItem = ""
        dragSource = undefined
    }
    function drop(item) {
        if (openFolder !== "") {   // inside a folder: onto "all games" takes the game out; onto another spot of the folder reorders
            const id = item.indexOf("folder:") === 0 ? item : item.substring(4)     // (a member is a game id, or "folder:<id>")
            if (backButton.contains(backButton.mapFromItem(root, dragX, dragY))) {
                if (parentFolder !== "") layout.addToFolder(parentFolder, id)       // up one level, into the folder around this one
                else layout.removeFromFolder(id, layout.freeSlotNear(0))
                return
            }
            const s = hoverSlot
            const there = s >= 0 ? itemAtSlot(s) : ""
            if (there.indexOf("folder:") === 0 && there !== item && layout.addToFolder(there.substring(7), id)) return   // onto a folder in here: filed in it
            if (s >= 0) layout.moveInFolder(openFolder, id, s)
            return
        }
        let slot = hoverSlot
        if (slot < 0) { const dot = dotAt(dragX, dragY); if (dot >= 0) slot = layout.freeSlotNear(dot * perPage) }   // dropped on a page dot: the first free spot near that page
        if (slot < 0) return                                                                                        // let go over nothing: it stays where it was
        const target = layout.itemAt(slot)
        if (target.indexOf("folder:") === 0 && target !== item && layout.addToFolder(target.substring(7), item.indexOf("app:") === 0 ? item.substring(4) : item)) return   // (a folder can be dropped on a folder too)
        layout.moveItem(item, slot)
    }
    Timer {   // holding a tile near the left or right edge turns the page
        id: edgeTimer
        interval: 650; repeat: true
        onTriggered: { if (root.dragX < 36) root.goTo(root.page - 1); else if (root.dragX > root.width - 36) root.goTo(root.page + 1) }
    }
    Timer {   // safety net: if the handler that holds the mouse is gone or let go without telling us, the drag ends instead of sticking
        interval: 250; repeat: true
        running: root.dragActive && root.dragSource !== undefined
        onTriggered: { const h = root.dragSource; if (h === null || (h !== undefined && !h.active)) root.cancelDrag() }
    }
    Shortcut { sequence: "Escape"; enabled: root.dragActive; onActivated: root.cancelDrag() }   // Escape drops nothing
    Connections {   // switching to another window mid-drag cancels it
        target: root.Window.window
        ignoreUnknownSignals: true
        function onActiveChanged() { if (root.Window.window && !root.Window.window.active) root.cancelDrag() }
    }

    // ---- a new folder, a game's menu ----
    function newFolder(slot, withGame) {
        const id = openFolder !== "" ? layout.createFolderIn(openFolder, "folder") : layout.createFolder("folder", slot === undefined ? -1 : slot)
        if (id !== "") {
            if (withGame) layout.addToFolder(id, withGame)
            renaming = id
        }
        return id
    }
    function openTileMenu(item, pos) {
        menuItem = item
        if (item.indexOf("folder:") === 0) folderMenu.popup(pos.x, pos.y)
        else gameMenu.popup(pos.x, pos.y)
    }
    function activate(item) {
        if (item.indexOf("folder:") === 0) { openTheFolder(item.substring(7)); return }
        const g = gameById(item.substring(4))
        if (g) openGame(g.path)
    }

    Rectangle {   // the backdrop: the theme's frosted look, or the person's own picture
        objectName: "gamesMenuBackdrop"
        anchors.fill: parent
        radius: 18
        clip: true
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.light ? "#f6f7f5" : "#1b1c20" }
            GradientStop { position: 1.0; color: Theme.light ? "#e8ebe8" : "#27282d" }
        }
        Image {
            objectName: "gamesMenuBackdropPicture"
            anchors.fill: parent
            visible: root.custom
            source: root.custom ? root.customPicture.url : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true; cache: false; smooth: true
            sourceSize.width: Math.max(16, Math.min(3000, Math.max(width, height) * 1.5))   // a big photo is shrunk while it loads, not kept at full size
        }
        Rectangle { anchors.fill: parent; visible: root.custom; color: "black"; opacity: root.dimPct / 100 }   // the dimming
    }
    Rectangle {   // (a light strip behind the dots on a dark look, so the grey ones can be seen)
        visible: root.look === "dark" && root.pageCount > 1
        anchors { horizontalCenter: dots.horizontalCenter; verticalCenter: dots.verticalCenter }
        width: dots.width + 14; height: dots.height + 14; radius: 3; color: "#eceef0"
    }
    Row {
        id: dots
        objectName: "gamesMenuDots"
        visible: root.pageCount > 1
        anchors { top: parent.top; topMargin: 14; horizontalCenter: parent.horizontalCenter }
        spacing: 12
        Repeater {
            model: root.pageCount
            delegate: Rectangle {
                required property int index
                objectName: "gamesMenuDot_" + index
                width: 14; height: 14; radius: 3
                color: index === root.page ? "#12a0f4" : "#b9bdc0"
                Accessible.name: "page " + (index + 1)
                MouseArea { anchors.fill: parent; anchors.margins: -8; onClicked: root.goTo(index) }
            }
        }
    }

    // a game's glass: its cover (or its own tile picture) on the glass, or its system's colour and first letter
    component GameFace: Item {
        id: gf
        property var g: null
        property real side: 132
        width: side; height: side
        GlassSquare { anchors.fill: parent; look: root.look }
        TileArt {
            id: art
            anchors.centerIn: parent
            width: gf.side * 0.56 + (fit ? gf.side * 0.06 : 0)
            height: gf.side * 0.8 - (fit ? gf.side * 0.18 : 0)
            fit: !!gf.g && gf.g.tile === "" && gf.g.cover === ""
            visible: ready && !!gf.g
            source: gf.g ? (gf.g.tile !== "" ? gf.g.tile : (gf.g.cover !== "" ? gf.g.cover : gf.g.icon)) : ""
            zoom: gf.g ? gf.g.zoom : 1; panX: gf.g ? gf.g.panX : 0; panY: gf.g ? gf.g.panY : 0
        }
        Rectangle {
            visible: !!gf.g && !art.ready
            anchors.centerIn: parent
            width: gf.side * 0.56; height: gf.side * 0.8
            color: gf.g ? gf.g.systemColor : "transparent"
            Label { anchors.centerIn: parent; text: gf.g ? gf.g.title.charAt(0).toUpperCase() : ""; color: "white"
                    font { family: Theme.font; pixelSize: Math.round(gf.side * 0.3); weight: Font.Medium } }
        }
    }
    // a folder: glass (tinted by its colour) with the first covers in it
    component FolderFace: Item {
        id: ff
        property var folder: null
        property real side: 132
        width: side; height: side
        GlassSquare { anchors.fill: parent; look: root.look }
        Rectangle {
            anchors.fill: parent; anchors.margins: ff.side * 0.04; radius: ff.side * 0.17
            color: ff.folder && ff.folder.color !== "" ? ff.folder.color : "transparent"; opacity: 0.35
        }
        Grid {
            anchors.centerIn: parent
            columns: 2; spacing: ff.side * 0.05
            Repeater {
                model: ff.folder ? Math.min(4, ff.folder.members.length) : 0
                delegate: Item {
                    id: mini
                    required property int index
                    readonly property var g: ff.folder ? root.gameById(ff.folder.members[index]) : null
                    width: ff.side * 0.34; height: ff.side * 0.34
                    Rectangle { anchors.fill: parent; radius: 6; color: mini.g ? mini.g.systemColor : "#888"; clip: false
                        Label { anchors.centerIn: parent; text: mini.g ? mini.g.title.charAt(0).toUpperCase() : ""; color: "white"; font { family: Theme.font; pixelSize: Math.round(ff.side * 0.14) } } }
                    Image {
                        anchors.fill: parent; fillMode: Image.PreserveAspectCrop; asynchronous: true
                        source: mini.g ? (mini.g.tile !== "" ? mini.g.tile : (mini.g.cover !== "" ? mini.g.cover : mini.g.icon)) : ""
                        sourceSize.width: width * 2; sourceSize.height: height * 2
                        visible: status === Image.Ready
                    }
                }
            }
        }
    }

    // one tile on the grid: a game or a folder. Click opens it; a right click opens its menu; a drag moves it (touch: long press, then drag)
    component GridTile: AbstractButton {
        id: tile
        property var g: null
        property var folder: null
        readonly property string itemName: g ? "app:" + g.id : (folder ? "folder:" + folder.id : "")
        property int at: 0
        property real side: 132
        objectName: g ? "gameTile_" + at : (folder ? "gameFolder_" + folder.id : "")
        width: side; height: side + 52
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        opacity: root.dragItem === itemName ? 0.25 : 1
        Accessible.name: g ? g.title + ", " + g.systemName : (folder ? "folder " + folder.name : "")
        onClicked: { if (root.arranging) return; root.activate(itemName) }
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Keys.onSpacePressed: clicked()
        readonly property bool dropHover: root.dragActive && root.hoverItem === itemName && !!folder && root.dragItem !== "" && root.dragItem !== itemName
        contentItem: Item {
            Item {
                id: glass
                width: tile.side; height: tile.side
                scale: tile.pressed ? 0.96 : (tile.hovered || tile.activeFocus || tile.dropHover ? 1.05 : 1.0)
                Behavior on scale { NumberAnimation { duration: Theme.reduceMotion ? 0 : 140; easing.type: Easing.OutQuad } }
                GameFace { anchors.fill: parent; visible: !!tile.g; g: tile.g; side: tile.side }
                FolderFace { anchors.fill: parent; visible: !!tile.folder; folder: tile.folder; side: tile.side }
                Rectangle {   // keyboard focus ring, and the ring on a folder a game is about to be dropped into
                    anchors.fill: parent; anchors.margins: -4; radius: tile.side * 0.2
                    color: "transparent"; border { width: 2; color: Theme.accent }
                    visible: tile.activeFocus || tile.dropHover
                }
                SequentialAnimation on rotation {   // arranging: the tiles shiver a little (not with reduced motion)
                    running: root.arranging && !Theme.reduceMotion && root.dragItem !== tile.itemName
                    loops: Animation.Infinite
                    NumberAnimation { to: 1.6; duration: 110 } NumberAnimation { to: -1.6; duration: 220 } NumberAnimation { to: 0; duration: 110 }
                    onRunningChanged: if (!running) glass.rotation = 0
                }
            }
            Label {
                anchors { top: glass.bottom; topMargin: 10; horizontalCenter: parent.horizontalCenter }
                width: tile.side + 8
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: tile.g ? tile.g.title : (tile.folder ? tile.folder.name : "")
                color: root.labelColor
                font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            Label {
                anchors { top: glass.bottom; topMargin: 30; horizontalCenter: parent.horizontalCenter }
                width: tile.side + 8
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: tile.g ? tile.g.systemName : (tile.folder ? root.folderCount(tile.folder) : "")
                color: root.labelDim
                font { family: Theme.font; pixelSize: Theme.fs(11) }
            }
        }
        background: Item {}
        // the mouse drags at once; a touch screen drags while arranging (a long press starts that)
        DragHandler {
            id: mouseDrag
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            enabled: root.canArrange
            target: null; dragThreshold: 8
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            onActiveChanged: { if (active) { root.beginDrag(tile.itemName, centroid.scenePosition); root.dragSource = mouseDrag } else root.endDrag() }
            onCentroidChanged: if (active) root.dragMove(centroid.scenePosition)
        }
        DragHandler {
            id: touchDrag
            acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Stylus
            enabled: root.arranging && root.canArrange
            target: null; dragThreshold: 4
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            onActiveChanged: { if (active) { root.beginDrag(tile.itemName, centroid.scenePosition); root.dragSource = touchDrag } else root.endDrag() }
            onCentroidChanged: if (active) root.dragMove(centroid.scenePosition)
        }
        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            enabled: root.canArrange
            longPressThreshold: 0.5
            onLongPressed: root.arranging = true
        }
        MouseArea {   // a right click: the tile's menu
            anchors.fill: parent; acceptedButtons: Qt.RightButton
            onClicked: function (m) { const p = tile.mapToItem(root, m.x, m.y); root.openTileMenu(tile.itemName, Qt.point(p.x, p.y)) }
        }
    }

    ListView {
        id: pages
        objectName: "gamesMenuPages"
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: root.dotsH; bottom: parent.bottom }
        orientation: ListView.Horizontal
        snapMode: ListView.SnapOneItem
        highlightRangeMode: ListView.StrictlyEnforceRange
        highlightMoveDuration: Theme.reduceMotion ? 0 : 220
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: !root.arranging && !root.dragActive
        cacheBuffer: Math.max(1, root.pageCount) * Math.max(1, width)   // every page stays built, so the page of the tile being held is never torn down by a page turn
        model: pageModel
        currentIndex: root.page
        onCurrentIndexChanged: if (currentIndex !== root.page && !moving) root.page = currentIndex
        onMovementEnded: root.page = currentIndex
        delegate: Item {
            id: pageItem
            required property int index
            width: pages.width; height: pages.height
            Grid {
                anchors.centerIn: parent
                columns: root.cols
                Repeater {
                    model: root.perPage
                    delegate: Item {
                        id: slot
                        required property int index
                        readonly property int at: pageItem.index * root.perPage + index
                        readonly property string slotItem: { root.layout.revision; root.openFolder; root.all; root.shown; return root.itemAtSlot(at) }
                        readonly property var game: slotItem.indexOf("app:") === 0 ? root.gameById(slotItem.substring(4)) : null
                        readonly property var folder: slotItem.indexOf("folder:") === 0 ? root.folderById(slotItem.substring(7)) : null
                        readonly property bool free: game === null && folder === null
                        readonly property bool showFree: free && root.canArrange   // free spots always show (a game moved into a folder leaves its empty tile behind, as on the apps page)
                        width: root.cellW; height: root.cellH
                        Item {   // a free spot: faded empty glass (it is where a tile can be dropped)
                            visible: slot.showFree
                            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: Math.max(0, (parent.height - (root.tileSide + 52)) / 2) }
                            width: root.tileSide; height: root.tileSide
                            opacity: 0.55
                            GlassSquare { anchors.fill: parent; look: root.look }
                        }
                        MouseArea {   // a right click on a free spot: a new folder there
                            anchors.fill: parent; acceptedButtons: Qt.RightButton; enabled: slot.free && root.canArrange && root.openFolder === ""
                            onClicked: function (m) { const p = slot.mapToItem(root, m.x, m.y); emptyMenu.slot = slot.at; emptyMenu.popup(p.x, p.y) }
                        }
                        Loader {
                            active: !slot.free
                            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: Math.max(0, (parent.height - (root.tileSide + 52)) / 2) }
                            sourceComponent: GridTile { g: slot.game; folder: slot.folder; at: slot.at; side: root.tileSide }
                        }
                    }
                }
            }
        }
    }

    Rectangle {   // the spot under a dragged tile is lit
        objectName: "gamesMenuDropHighlight"
        visible: root.dragActive && root.hoverSlot >= 0
        x: (root.hoverSlot % root.perPage % root.cols) * root.cellW + 6
        y: root.dotsH + Math.floor((root.hoverSlot % root.perPage) / root.cols) * root.cellH + 6
        width: root.cellW - 12; height: root.cellH - 12; radius: 16
        color: "transparent"; border { width: 2; color: Theme.accent }
        opacity: 0.8
    }
    Item {   // the tile that follows the pointer
        id: dragProxy
        objectName: "gamesMenuDragProxy"
        z: 60
        visible: root.dragActive
        width: root.tileSide; height: root.tileSide
        x: Math.max(0, Math.min(root.width - width, root.dragX - width / 2)); y: Math.max(0, Math.min(root.height - height, root.dragY - height / 2))   // the walls: the tile never leaves the page
        opacity: 0.92; scale: 1.08
        GameFace { anchors.fill: parent; visible: root.dragItem.indexOf("app:") === 0; g: root.dragItem.indexOf("app:") === 0 ? root.gameById(root.dragItem.substring(4)) : null; side: root.tileSide }
        FolderFace { anchors.fill: parent; visible: root.dragItem.indexOf("folder:") === 0; folder: root.dragItem.indexOf("folder:") === 0 ? root.folderById(root.dragItem.substring(7)) : null; side: root.tileSide }
    }

    // ---- a folder is open: its name and the way back (dropping a game on it takes the game out) ----
    Rectangle {
        id: folderHeader
        objectName: "gamesMenuFolderHeader"
        visible: root.openFolder !== ""
        anchors { left: parent.left; top: parent.top; margins: 8 }
        height: 36; width: backRow.implicitWidth + 28; radius: 18
        color: backButton.hovered ? (root.look === "light" ? "#fff" : "#2b2c31") : (root.look === "light" ? "#d9ffffff" : "#cc2b2c31")
        border { width: 1; color: root.look === "light" ? "#b8bcc0" : "#4a4b52" }
        Row {
            id: backRow
            anchors.centerIn: parent; spacing: 8
            Label { text: root.parentFolder !== "" && root.folderById(root.parentFolder) ? "‹ " + root.folderById(root.parentFolder).name : "‹ all " + root.noun + "s"; color: root.labelColor; font { family: Theme.font; pixelSize: Theme.fs(14) } anchors.verticalCenter: parent.verticalCenter }
            Label { objectName: "gamesMenuFolderTitle"; text: root.openFolderData ? "· " + root.openFolderData.name : ""; color: root.labelDim; elide: Text.ElideRight
                    width: Math.min(implicitWidth, root.width * (Theme.compact ? 0.25 : 0.4)); font { family: Theme.font; pixelSize: Theme.fs(14) } anchors.verticalCenter: parent.verticalCenter }
        }
        AbstractButton {
            id: backButton
            objectName: "gamesMenuFolderBack"
            anchors.fill: parent; hoverEnabled: true; focusPolicy: Qt.NoFocus
            Accessible.name: "back to all " + root.noun + "s"
            onClicked: root.closeFolder()
            background: Item {}
        }
    }

    Keys.onEscapePressed: function (e) { e.accepted = root.goBack() }

    WheelHandler {   // the mouse wheel (or a trackpad) turns the page
        property real cooldown: 0
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: function (e) {
            const now = Date.now()
            if (now < cooldown) return
            const d = Math.abs(e.angleDelta.y) >= Math.abs(e.angleDelta.x) ? e.angleDelta.y : e.angleDelta.x
            if (d === 0) return
            cooldown = now + 350
            root.goTo(root.page + (d < 0 ? 1 : -1))
        }
    }

    // ---- the buttons at the top right: arranging, a new folder ----
    Row {
        id: topButtons
        anchors { top: parent.top; right: parent.right; topMargin: 10; rightMargin: 14 }
        spacing: 8
        component TopButton: AbstractButton {
            id: tb
            property string label: ""
            hoverEnabled: true; focusPolicy: Qt.NoFocus
            implicitHeight: 30; implicitWidth: tbLabel.implicitWidth + 24
            Accessible.name: tb.label
            background: Rectangle { radius: 15; color: tb.hovered ? (root.look === "light" ? "#fff" : "#2b2c31") : (root.look === "light" ? "#d9ffffff" : "#992b2c31")
                                    border { width: 1; color: root.look === "light" ? "#b8bcc0" : "#4a4b52" } }
            contentItem: Label { id: tbLabel; text: tb.label; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                 color: root.labelColor; font { family: Theme.font; pixelSize: Theme.fs(13) } }
        }
        TopButton {
            objectName: "gamesMenuArrangeDone"
            visible: root.arranging
            label: "done"
            onClicked: root.arranging = false
        }
        TopButton {
            objectName: "gamesMenuArrange"
            visible: !root.arranging && root.openFolder === "" && root.canArrange && Theme.compact
            label: "arrange"
            onClicked: root.arranging = true
        }
        TopButton {
            objectName: "gamesMenuFolderRename"
            visible: root.openFolder !== "" && !root.arranging
            label: "rename folder"
            onClicked: root.renaming = root.openFolder
        }
        TopButton {
            objectName: "gamesMenuThemes"
            visible: !root.arranging && root.openFolder === ""
            label: Theme.compact ? "themes" : "custom themes"
            onClicked: themesPanel.opened = !themesPanel.opened
        }
        TopButton {
            objectName: "gamesMenuSaveScheme"
            visible: !root.arranging && root.openFolder === "" && !hop.guest
            property bool done: false
            label: done ? "scheme saved" : (Theme.compact ? "save" : "scheme save")
            onClicked: { const why = hop.saveScheme(root.schemeName); if (why === "") { done = true; schemeDone.restart() } else hop.voiceNote(why) }
            Timer { id: schemeDone; interval: 2200; onTriggered: parent.done = false }
        }
        TopButton {
            objectName: "gamesMenuNewFolder"
            visible: !root.arranging && root.canArrange
            label: root.openFolder !== "" ? (Theme.compact ? "+ subfolder" : "new subfolder") : (Theme.compact ? "+ folder" : "new folder")
            onClicked: root.newFolder()
        }
    }

    // ---- custom themes: a picture of your own behind the menu ----
    FileDialog {
        id: pictureDialog
        title: "choose a picture"
        nameFilters: ["pictures (*.png *.jpg *.jpeg *.webp *.bmp)"]
        onAccepted: themesPanel.message = root.recomp ? hop.addRecompsBackground(selectedFile) : hop.addGamesBackground(selectedFile)
    }
    Rectangle {
        id: themesPanel
        objectName: "gamesMenuThemesPanel"
        property bool opened: false
        property string message: ""
        visible: opened
        z: 70
        anchors { top: topButtons.bottom; right: parent.right; topMargin: 8; rightMargin: 14 }
        width: Math.min(root.width - 28, 460)
        height: Math.min(root.height - 70, panelColumn.implicitHeight + 28)
        radius: 14
        color: Theme.light ? "#f4ffffff" : "#f2202226"
        border { width: 1; color: Theme.light ? "#c9ccd0" : "#3a3b42" }
        focus: opened
        Keys.onEscapePressed: opened = false
        MouseArea { anchors.fill: parent }   // (nothing under the panel hears the mouse)
        Flickable {
            anchors { fill: parent; margins: 14 }
            contentHeight: panelColumn.implicitHeight; clip: true
            boundsBehavior: Flickable.StopAtBounds
            ColumnLayout {
                id: panelColumn
                width: parent.width; spacing: 10
                Label { text: "custom themes"; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(20); weight: Font.Light } }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                    text: "put one of your own pictures behind the " + root.noun + "s. it is the same set of pictures as the apps tab (a resized copy kept in your profile on this computer, up to 12); each page picks its own. nothing is uploaded or shared."
                }
                Flow {
                    Layout.fillWidth: true; spacing: 10
                    Rectangle {   // the theme's own look
                        objectName: "gamesThemeDefault"
                        width: 120; height: 68; radius: 8; clip: true
                        color: Theme.light ? "#eef0ee" : "#202126"
                        border { width: root.bgId === "" ? 3 : 1; color: root.bgId === "" ? Theme.accent : Theme.border }
                        Label { anchors.centerIn: parent; text: "the theme's own"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(12) } }
                        MouseArea { anchors.fill: parent; onClicked: root.setBg("") }
                    }
                    Repeater {
                        model: hop.appsBackgrounds
                        delegate: Rectangle {
                            required property var modelData
                            objectName: "gamesTheme_" + modelData.id
                            width: 120; height: 68; radius: 8; clip: true; color: Theme.panel
                            border { width: root.bgId === modelData.id ? 3 : 1; color: root.bgId === modelData.id ? Theme.accent : Theme.border }
                            Image { anchors.fill: parent; anchors.margins: 1; source: modelData.url; fillMode: Image.PreserveAspectCrop; asynchronous: true; cache: false; sourceSize.width: 240 }
                            MouseArea { anchors.fill: parent; onClicked: root.setBg(modelData.id) }
                            AbstractButton {
                                objectName: "gamesThemeRemove_" + modelData.id
                                anchors { top: parent.top; right: parent.right; margins: 4 }
                                width: 22; height: 22; focusPolicy: Qt.NoFocus; Accessible.name: "remove this picture (also from the apps tab)"
                                onClicked: hop.removeAppsBackground(modelData.id)
                                background: Rectangle { radius: 11; color: "#cc000000" }
                                contentItem: Label { text: "\u00d7"; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: 16 }
                            }
                        }
                    }
                }
                RowLayout {
                    spacing: 10
                    PlainButton { objectName: "gamesThemeAdd"; text: "add a picture"; primary: true; implicitHeight: 38; onClicked: pictureDialog.open() }
                    PlainButton { text: "close"; implicitHeight: 38; onClicked: themesPanel.opened = false }
                }
                Label { objectName: "gamesThemeMessage"; visible: themesPanel.message !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap
                        color: Theme.danger; text: themesPanel.message; font { family: Theme.font; pixelSize: Theme.fs(13) } }

                RowLayout {
                    spacing: 10
                    Label { text: "tile size"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    Repeater {
                        model: 3
                        delegate: PlainButton {
                            required property int index
                            objectName: "gamesSize_" + (index + 1)
                            text: (index + 1) + "x"
                            primary: root.tileStep === index + 1
                            implicitHeight: 34; implicitWidth: 56
                            onClicked: root.setTile(index + 1)
                        }
                    }
                    Label { objectName: "gamesSizeInfo"; Layout.fillWidth: true; color: Theme.muted; wrapMode: Text.WordWrap; font { family: Theme.font; pixelSize: Theme.fs(13) }
                            text: root.perPage + " per page" }
                }
                RowLayout {
                    visible: root.custom; Layout.fillWidth: true; spacing: 10
                    Label { text: "dim"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    Slider {
                        objectName: "gamesDimSlider"
                        Layout.fillWidth: true; from: 0; to: 60; stepSize: 5; snapMode: Slider.SnapAlways
                        value: root.dimPct
                        onMoved: root.setDim(Math.round(value))
                    }
                    Label { text: root.dimPct + "%"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } Layout.preferredWidth: 38 }
                }
            }
        }
    }

    // ---- menus ----
    component MenuRow: MenuItem {
        contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
        background: Rectangle { implicitHeight: 36; implicitWidth: 240; color: parent.highlighted ? Theme.hover : "transparent" }
    }
    Menu {
        id: gameMenu
        background: Rectangle { implicitWidth: 240; color: Theme.panel; border { width: 1; color: Theme.line } }
        MenuRow { objectName: "gamesMenuOpen"; text: "open"; onTriggered: root.activate(root.menuItem) }
        MenuRow {
            objectName: "gamesMenuNewFolderWith"
            visible: root.canArrange && root.openFolder === ""
            height: visible ? implicitHeight : 0
            text: "put in a new folder"
            onTriggered: root.newFolder(root.layout.slotOf(root.menuItem), root.menuItem.substring(4))
        }
        MenuRow {
            objectName: "gamesMenuMoveToFolder"
            visible: root.canArrange && root.layout.folders.length > 0
            height: visible ? implicitHeight : 0
            text: "move to a folder…"
            onTriggered: moveList.open()
        }
        MenuRow {
            objectName: "gamesMenuTakeOut"
            visible: root.canArrange && root.layout.folderOf(root.menuItem.substring(4)) !== ""
            height: visible ? implicitHeight : 0
            text: "take out of its folder"
            onTriggered: root.layout.removeFromFolder(root.menuItem.substring(4), root.layout.freeSlotNear(0))
        }
    }
    Menu {
        id: folderMenu
        background: Rectangle { implicitWidth: 240; color: Theme.panel; border { width: 1; color: Theme.line } }
        MenuRow { objectName: "gamesMenuFolderOpen"; text: "open"; onTriggered: root.openTheFolder(root.menuItem.substring(7)) }
        MenuRow { objectName: "gamesMenuFolderEdit"; text: "rename…"; onTriggered: root.renaming = root.menuItem.substring(7) }
        MenuRow { objectName: "gamesMenuFolderDelete"; text: "remove folder (its games and folders stay)"; onTriggered: root.layout.deleteFolder(root.menuItem.substring(7)) }
    }
    Menu {
        id: emptyMenu
        property int slot: 0
        background: Rectangle { implicitWidth: 240; color: Theme.panel; border { width: 1; color: Theme.line } }
        MenuRow { objectName: "gamesMenuEmptyNewFolder"; text: "new folder here"; onTriggered: root.newFolder(emptyMenu.slot) }
    }

    // "move to a folder…": the folders to pick from
    Popup {
        id: moveList
        objectName: "gamesMenuMoveList"
        modal: true; focus: true
        anchors.centerIn: parent
        width: Math.min(root.width - 40, 320); padding: 12
        background: Rectangle { radius: 12; color: Theme.panel; border { width: 1; color: Theme.line } }
        Column {
            width: parent.width; spacing: 6
            Label { text: "move to which folder?"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium } }
            Repeater {
                model: root.layout.folders
                delegate: AbstractButton {
                    required property var modelData
                    objectName: "gamesMenuMoveTo_" + modelData.id
                    width: parent.width; height: 38
                    hoverEnabled: true
                    background: Rectangle { radius: 8; color: parent.hovered ? Theme.hover : "transparent" }
                    contentItem: Label { text: modelData.name; color: Theme.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; leftPadding: 8
                                         font { family: Theme.font; pixelSize: Theme.fs(15) } }
                    onClicked: { root.layout.addToFolder(modelData.id, root.menuItem.substring(4)); moveList.close() }
                }
            }
        }
    }
    // naming a folder
    Popup {
        id: renameBox
        objectName: "gamesMenuRenameBox"
        modal: true; focus: true
        visible: root.renaming !== ""
        anchors.centerIn: parent
        width: Math.min(root.width - 40, 340); padding: 14
        onOpened: { const f = root.folderById(root.renaming); nameField.text = f ? f.name : ""; nameField.forceActiveFocus(); nameField.selectAll() }
        onClosed: root.renaming = ""
        background: Rectangle { radius: 12; color: Theme.panel; border { width: 1; color: Theme.line } }
        Column {
            width: parent.width; spacing: 10
            Label { text: "folder name"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium } }
            TextField {
                id: nameField
                objectName: "gamesMenuFolderName"
                width: parent.width; maximumLength: 40
                color: Theme.text; selectByMouse: true
                font { family: Theme.font; pixelSize: Theme.fs(15) }
                onAccepted: okButton.clicked()
                EditMenu {}
            }
            Row {
                spacing: 8; anchors.right: parent.right
                AbstractButton {
                    id: okButton
                    objectName: "gamesMenuFolderNameOk"
                    implicitWidth: 80; implicitHeight: 34; hoverEnabled: true
                    background: Rectangle { radius: 17; color: parent.hovered ? Theme.accent : Qt.darker(Theme.accent, 1.15) }
                    contentItem: Label { text: "ok"; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    onClicked: { if (nameField.text.trim() !== "") root.layout.renameFolder(root.renaming, nameField.text); renameBox.close() }
                }
            }
        }
    }
}
