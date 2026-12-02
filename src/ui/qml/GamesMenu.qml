// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls

// The games "menu" view: the same pages of glass tiles as the apps tab (five across and three down on a computer, three across on a phone, page dots
// on top), with each game's cover standing in its glass and its name underneath. It shows what the shelf's search and system chips let through.
Item {
    id: root
    objectName: "gamesMenu"
    signal openGame(string path)

    readonly property string look: Theme.light ? "light" : "dark"
    readonly property color labelColor: look === "light" ? "#26282b" : "#e9e9ec"
    readonly property color labelDim: look === "light" ? "#6c7075" : "#9a9aa2"

    property var items: []                                   // what the shelf shows now: [{ path, title, systemName, systemColor, cover, icon }]
    function refresh() { items = hop.games.shelfItems(); if (page >= pageCount) goTo(Math.max(0, pageCount - 1)) }
    Component.onCompleted: refresh()
    Timer { id: later; interval: 40; onTriggered: root.refresh() }
    Connections {
        target: hop.games
        function onCountChanged() { later.restart() }
        function onModelReset() { later.restart() }
    }

    readonly property int cols: Theme.compact ? 3 : 5
    readonly property int rows: 3
    readonly property int perPage: cols * rows
    readonly property int pageCount: Math.max(1, Math.ceil(items.length / perPage))
    property int page: 0
    readonly property real dotsH: pageCount > 1 ? 40 : 8
    readonly property real cellW: width / cols
    readonly property real cellH: Math.max(1, (height - dotsH) / rows)
    readonly property real tileSide: Math.max(48, Math.min(132, cellW - 20, cellH - 56))
    function goTo(i) { page = Math.max(0, Math.min(pageCount - 1, i)); pages.positionViewAtIndex(page, ListView.Beginning) }

    Rectangle {
        anchors.fill: parent
        radius: 18
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.light ? "#f6f7f5" : "#1b1c20" }
            GradientStop { position: 1.0; color: Theme.light ? "#e8ebe8" : "#27282d" }
        }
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
        model: root.pageCount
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
                        readonly property var game: at < root.items.length ? root.items[at] : null
                        width: root.cellW; height: root.cellH
                        Loader {
                            active: slot.game !== null
                            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: Math.max(0, (parent.height - (root.tileSide + 52)) / 2) }
                            sourceComponent: AbstractButton {
                                id: tile
                                readonly property var g: slot.game
                                objectName: "gameTile_" + slot.at
                                width: root.tileSide; height: root.tileSide + 52
                                hoverEnabled: true
                                focusPolicy: Qt.StrongFocus
                                Accessible.name: g.title + ", " + g.systemName
                                Accessible.role: Accessible.Button
                                onClicked: root.openGame(g.path)
                                Keys.onReturnPressed: clicked()
                                Keys.onEnterPressed: clicked()
                                Keys.onSpacePressed: clicked()
                                contentItem: Item {
                                    Item {
                                        id: glass
                                        width: root.tileSide; height: root.tileSide
                                        scale: tile.pressed ? 0.96 : (tile.hovered || tile.activeFocus ? 1.05 : 1.0)
                                        Behavior on scale { NumberAnimation { duration: Theme.reduceMotion ? 0 : 140; easing.type: Easing.OutQuad } }
                                        GlassSquare { anchors.fill: parent; look: root.look }
                                        Image {   // the cover, standing in the glass like a game case
                                            id: art
                                            anchors.centerIn: parent
                                            width: tile.g.cover !== "" ? root.tileSide * 0.56 : root.tileSide * 0.62
                                            height: tile.g.cover !== "" ? root.tileSide * 0.8 : root.tileSide * 0.62
                                            visible: status === Image.Ready
                                            source: tile.g.cover !== "" ? tile.g.cover : tile.g.icon
                                            sourceSize.width: width * 2; sourceSize.height: height * 2
                                            fillMode: tile.g.cover !== "" ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                                            asynchronous: true; cache: false; smooth: true
                                        }
                                        Rectangle {   // a game without a picture: its system's colour and its first letter
                                            visible: !art.visible
                                            anchors.centerIn: parent
                                            width: root.tileSide * 0.56; height: root.tileSide * 0.8
                                            color: tile.g.systemColor
                                            Label { anchors.centerIn: parent; text: tile.g.title.charAt(0).toUpperCase(); color: "white"
                                                    font { family: Theme.font; pixelSize: Math.round(root.tileSide * 0.3); weight: Font.Medium } }
                                        }
                                        Rectangle {
                                            anchors.fill: parent; anchors.margins: -4; radius: root.tileSide * 0.2
                                            color: "transparent"; border { width: 2; color: Theme.accent }
                                            visible: tile.activeFocus
                                        }
                                    }
                                    Label {
                                        anchors { top: glass.bottom; topMargin: 10; horizontalCenter: parent.horizontalCenter }
                                        width: root.tileSide + 8
                                        horizontalAlignment: Text.AlignHCenter
                                        elide: Text.ElideRight
                                        text: tile.g.title
                                        color: root.labelColor
                                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                                    }
                                    Label {
                                        anchors { top: glass.bottom; topMargin: 30; horizontalCenter: parent.horizontalCenter }
                                        width: root.tileSide + 8
                                        horizontalAlignment: Text.AlignHCenter
                                        elide: Text.ElideRight
                                        text: tile.g.systemName
                                        color: root.labelDim
                                        font { family: Theme.font; pixelSize: Theme.fs(11) }
                                    }
                                }
                                background: Item {}
                            }
                        }
                    }
                }
            }
        }
    }
}
