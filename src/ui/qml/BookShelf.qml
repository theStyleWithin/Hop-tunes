// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A bookshelf: things stand on their spines on wooden planks, some lean out showing part of their front cover. Used for the games shelf and for the
// person's recomps (items: [{ path, title, systemName, systemColor, cover, icon }], as GameListModel::shelfItems() and RecompClient::shelfItems() give).
// The root is the list of shelves itself.
ListView {
    id: books
    property var items: []
    property string pre: "game"               // names the parts for tests: gamesBookshelf, gameShelfRow_N, gameSpine_N (recomps: recompsBookshelf ...)
    property string hoverTitle: ""            // the spine under the pointer: its full title is shown above the shelves
    signal opened(string path)
    objectName: pre + "sBookshelf"
    Later { id: shelvesLater }
    readonly property color woodTop: "#8a6240"
    readonly property color woodMid: "#6b4a33"
    readonly property color woodLow: "#4a3322"
    property var shelves: []                  // [{ items: [{ idx, path, title, systemName, systemColor, cover, w, h, lean, shade }] }], packed to the shelf's width
    readonly property real spineBase: Theme.compact ? 28 : 34
    readonly property real spineTall: Theme.compact ? 150 : 190
    readonly property real leanAngle: 8       // degrees the leaning ones tip over
    readonly property real coverTurn: 58      // degrees the front cover of a leaning one is turned away from you (so only part of it shows)
    function hashOf(s) { let h = 5381; for (let i = 0; i < s.length; ++i) h = ((h << 5) + h + s.charCodeAt(i)) | 0; return Math.abs(h) }
    function rebuildShelves() {
        if (!visible || books.width < 60) { shelves = []; return }
        const items = books.items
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
    Timer { id: reshelve; interval: 40; onTriggered: books.rebuildShelves() }
    onItemsChanged: reshelve.restart()
    onVisibleChanged: reshelve.restart()
    clip: true
    model: books.shelves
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
            height: books.shelfH
            objectName: books.pre + "ShelfRow_" + index

            Rectangle {   // the back of the case
                anchors { fill: parent; leftMargin: 0; rightMargin: 0 }
                color: "#241912"
            }
            Rectangle { id: railL; x: 0; width: books.railW; height: parent.height; color: books.woodMid }
            Rectangle { id: railR; x: parent.width - books.railW; width: books.railW; height: parent.height; color: books.woodMid }
            Rectangle {   // the plank the games stand on
                id: plank
                x: 0; width: parent.width
                y: parent.height - 26
                height: 12
                gradient: Gradient {
                    GradientStop { position: 0.0; color: books.woodTop }
                    GradientStop { position: 0.35; color: books.woodMid }
                    GradientStop { position: 1.0; color: books.woodLow }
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
                x: books.railW + 6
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
                                origin { x: book.modelData.sw + book.modelData.coverW * Math.cos(books.coverTurn * Math.PI / 180); y: book.modelData.h }
                                angle: book.modelData.lean ? books.leanAngle : 0
                            }

                            // the front cover of a leaning game: turned away, so only part of it shows
                            Item {
                                visible: book.modelData.lean
                                x: book.modelData.sw; y: 0
                                width: book.modelData.coverW; height: book.modelData.h
                                transform: Rotation {
                                    origin { x: 0; y: book.modelData.h / 2 }
                                    axis { x: 0; y: 1; z: 0 }
                                    angle: books.coverTurn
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
                            objectName: books.pre + "Spine_" + book.modelData.idx
                            x: 0; width: book.modelData.w
                            y: stand.y; height: book.modelData.h
                            hoverEnabled: true
                            onHoveredChanged: books.hoverTitle = hovered ? book.modelData.title + "  ·  " + book.modelData.systemName : (books.hoverTitle.indexOf(book.modelData.title) === 0 ? "" : books.hoverTitle)
                            onClicked: books.opened(book.modelData.path)
                            Accessible.name: book.modelData.title + ", " + book.modelData.systemName
                            Accessible.role: Accessible.Button
                            background: Item {}
                        }
                    }
                }
            }
        }
    }
