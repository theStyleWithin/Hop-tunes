// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One song in a list. Double-click / Enter plays, right-click opens the song menu.
// `wide` adds artist and album columns.
ItemDelegate {
    id: row
    property bool wide: true
    property string area: ""                   // the part of the window whose text colour the person may change ("" = always the theme's own)
    property var trackId
    property string title
    property string artist
    property string album
    property int trackNo
    property string duration
    property string path
    property bool hearted: false
    signal play()
    signal menu(Item source, real x, real y)   // right-click / menu key, at that point
    property bool draggable: false             // manual playlists: drag the ≡ handle to reorder
    signal moveRequested(int steps)
    property real dragY: 0
    z: handle.pressed ? 10 : 0
    transform: Translate { y: row.dragY }

    function ink(fallback, strong) { return area === "" ? fallback : Theme.tint(area, fallback, y / 38, strong) }   // the theme's colour, or the person's for this area
    readonly property bool current: hop.player.hasTrack && hop.player.currentTrackId === trackId
    height: Theme.compact ? 56 : 44
    leftPadding: 8; rightPadding: 8
    onDoubleClicked: row.play()
    Keys.onReturnPressed: row.play()
    Keys.onEnterPressed: row.play()
    Keys.onMenuPressed: row.menu(row, 40, row.height)
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.RightButton; onClicked: function (mouse) { row.menu(row, mouse.x, mouse.y) } }
    Accessible.name: title + (artist ? ", " + artist : "")
    ShareTick { x: 4; anchors.verticalCenter: parent.verticalCenter; paths: row.path ? [row.path] : [] }

    background: Rectangle {
        color: row.hovered || (row.ListView.isCurrentItem && row.ListView.view && row.ListView.view.activeFocus) ? Theme.hover : "transparent"
        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.rowLine }
    }
    contentItem: RowLayout {
        spacing: Theme.compact ? 10 : 16
        Label {
            text: row.draggable && (row.hovered || handle.pressed) ? "≡" : (row.current ? "▶" : (row.trackNo > 0 ? row.trackNo : ""))
            Layout.preferredWidth: Theme.compact ? 22 : 28
            color: row.ink(row.current ? Theme.accent : Theme.tabIdle, row.current); font { family: Theme.font; pixelSize: Theme.fs(row.draggable && row.hovered ? 18 : 14) }
            MouseArea {
                id: handle
                enabled: row.draggable
                anchors.fill: parent; anchors.margins: -6
                cursorShape: row.draggable ? Qt.SizeVerCursor : Qt.ArrowCursor
                property real startY: 0
                onPressed: function (m) { startY = mapToItem(null, m.x, m.y).y }
                onPositionChanged: function (m) { row.dragY = mapToItem(null, m.x, m.y).y - startY }
                onReleased: { var steps = Math.round(row.dragY / row.height); row.dragY = 0; if (steps !== 0) row.moveRequested(steps) }
                onCanceled: row.dragY = 0
            }
        }
        ColumnLayout {   // phones: the artist sits under the title
            visible: Theme.compact
            Layout.fillWidth: true
            spacing: 0
            Label { text: row.title; Layout.fillWidth: true; elide: Text.ElideRight
                    color: row.ink(row.current ? Theme.accent : Theme.text, true); font { family: Theme.font; pixelSize: Theme.fs(16) } }
            Label { visible: row.artist !== ""; text: row.artist; Layout.fillWidth: true; elide: Text.ElideRight
                    color: row.ink(Theme.muted, false); font { family: Theme.font; pixelSize: Theme.fs(14) } }
        }
        Label { visible: !Theme.compact; text: row.title; Layout.fillWidth: true; Layout.preferredWidth: 4; elide: Text.ElideRight
                color: row.ink(row.current ? Theme.accent : Theme.text, true); font { family: Theme.font; pixelSize: Theme.fs(16) } }
        Label { visible: row.wide && !Theme.compact; text: row.artist; Layout.fillWidth: true; Layout.preferredWidth: 3; elide: Text.ElideRight
                color: row.ink(Theme.text2, false); font { family: Theme.font; pixelSize: Theme.fs(15) } }
        Label { visible: row.wide && !Theme.compact; text: row.album; Layout.fillWidth: true; Layout.preferredWidth: 3; elide: Text.ElideRight
                color: row.ink(Theme.text2, false); font { family: Theme.font; pixelSize: Theme.fs(15) } }
        HeartButton {
            size: 15
            on: row.hearted
            opacity: row.hearted || row.hovered || Theme.compact ? 1 : 0
            onClicked: hop.toggleHeart(row.path)
        }
        Label { text: row.duration; Layout.preferredWidth: Theme.compact ? 44 : 56; horizontalAlignment: Text.AlignRight
                color: row.ink(Theme.muted, false); font { family: Theme.font; pixelSize: Theme.fs(14) } }
    }
}
