// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls

// Big picture mode's home screen: big tiles you can reach from the couch with a controller. Games you played lately first, then the ways into the
// rest of Hop-tunes. The d-pad moves, A opens, start comes back here from anywhere.
Item {
    id: root
    objectName: "bigPictureHome"
    signal go(string where)                     // "games" "music" "videos" "apps" "settings" "leave"
    signal playGame(string path)
    property var recent: []
    function refresh() { recent = hop.recentGames(8) }
    Later { id: later }
    onVisibleChanged: if (visible) { refresh(); later.run(function () { root.focusFirst() }) }
    Component.onCompleted: refresh()
    function focusFirst() { if (recentRepeater.count > 0) recentRepeater.itemAt(0).forceActiveFocus(Qt.TabFocusReason); else tiles.itemAt(0).forceActiveFocus(Qt.TabFocusReason) }
    Connections { target: hop; function onGameDetailChanged() { root.refresh() } }

    Rectangle { anchors.fill: parent; color: Theme.bgDeep }
    readonly property real tile: Math.max(76, Math.min(190, (width - 112 - 5 * 20) / 6))

    Flickable {
        anchors.fill: parent
        contentHeight: col.implicitHeight + 80
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 56; topMargin: 44 }
            spacing: 34
            Row {
                spacing: 18
                Label { text: "hop-tunes"; color: Theme.strong; font { family: Theme.font; pixelSize: 54; weight: Font.Light } }
                Label { anchors.baseline: undefined; anchors.verticalCenter: parent.verticalCenter; text: "big picture"; color: Theme.dim; font { family: Theme.font; pixelSize: 24 } }
            }
            Column {
                visible: root.recent.length > 0
                spacing: 14
                Label { text: "continue playing"; color: Theme.text2; font { family: Theme.font; pixelSize: 26 } }
                Row {
                    spacing: 20
                    Repeater {
                        id: recentRepeater
                        model: root.recent
                        delegate: AbstractButton {
                            id: gt
                            required property var modelData
                            required property int index
                            objectName: "bigRecent_" + index
                            focusPolicy: Qt.StrongFocus
                            width: root.tile; height: root.tile + 54
                            onClicked: root.playGame(modelData.path)
                            Keys.onReturnPressed: clicked()
                            Accessible.name: modelData.title
                            background: Item {}
                            contentItem: Item {
                                Item {
                                    id: gl
                                    width: root.tile; height: root.tile
                                    scale: gt.activeFocus || gt.hovered ? 1.06 : 1
                                    Behavior on scale { NumberAnimation { duration: Theme.reduceMotion ? 0 : 120 } }
                                    GlassSquare { anchors.fill: parent }
                                    Rectangle {
                                        anchors.centerIn: parent; width: root.tile * 0.56; height: root.tile * 0.8; color: gt.modelData.systemColor
                                        Label { anchors.centerIn: parent; text: gt.modelData.title.charAt(0).toUpperCase(); color: "white"; font { family: Theme.font; pixelSize: root.tile * 0.3 } }
                                    }
                                    Image {
                                        anchors.centerIn: parent; width: root.tile * 0.56; height: root.tile * 0.8
                                        fillMode: Image.PreserveAspectCrop; asynchronous: true
                                        source: gt.modelData.tile !== "" ? gt.modelData.tile : (gt.modelData.cover !== "" ? gt.modelData.cover : gt.modelData.icon)
                                        sourceSize.width: width * 2; sourceSize.height: height * 2
                                        visible: status === Image.Ready
                                    }
                                }
                                Label {
                                    anchors { top: gl.bottom; topMargin: 12; horizontalCenter: parent.horizontalCenter }
                                    width: root.tile + 10; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                                    text: gt.modelData.title; color: Theme.text; font { family: Theme.font; pixelSize: 20 }
                                }
                            }
                        }
                    }
                }
            }
            Column {
                spacing: 14
                Label { text: "go to"; color: Theme.text2; font { family: Theme.font; pixelSize: 26 } }
                Row {
                    spacing: 20
                    Repeater {
                        id: tiles
                        model: [
                            { id: "games", label: "games", glyph: "▶" },
                            { id: "music", label: "music", glyph: "♫" },
                            { id: "videos", label: "videos", glyph: "▣" },
                            { id: "apps", label: "apps", glyph: "❖" },
                            { id: "settings", label: "settings", glyph: "⚙" },
                            { id: "leave", label: "leave", glyph: "✕" }
                        ]
                        delegate: AbstractButton {
                            id: bt
                            required property var modelData
                            objectName: "bigTile_" + modelData.id
                            focusPolicy: Qt.StrongFocus
                            width: root.tile; height: root.tile + 54
                            onClicked: root.go(modelData.id)
                            Keys.onReturnPressed: clicked()
                            Accessible.name: modelData.label
                            background: Item {}
                            contentItem: Item {
                                Item {
                                    id: bg
                                    width: root.tile; height: root.tile
                                    scale: bt.activeFocus || bt.hovered ? 1.06 : 1
                                    Behavior on scale { NumberAnimation { duration: Theme.reduceMotion ? 0 : 120 } }
                                    GlassSquare { anchors.fill: parent }
                                    Label { anchors.centerIn: parent; text: bt.modelData.glyph; color: Theme.accent; font { pixelSize: root.tile * 0.4 } }
                                }
                                Label {
                                    anchors { top: bg.bottom; topMargin: 12; horizontalCenter: parent.horizontalCenter }
                                    width: root.tile + 10; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                                    text: bt.modelData.label; color: Theme.text; font { family: Theme.font; pixelSize: 20 }
                                }
                            }
                        }
                    }
                }
            }
            Label {
                text: "d-pad moves  ·  A opens  ·  B goes back  ·  start comes back here  ·  LB and RB switch the main page"
                color: Theme.dim; font { family: Theme.font; pixelSize: 17 }
            }
        }
    }
}
