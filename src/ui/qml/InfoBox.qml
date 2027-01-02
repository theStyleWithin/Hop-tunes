// SPDX-License-Identifier: LicenseRef-REE-2.0
// A box of facts about an artist or an album that the person types in (nothing is looked up or sent anywhere), like the info box of a movie:
// artist: biography, year, band members, genres. album: release, label, overview, genres. Kept in this profile on this computer.
// kind: "artist" | "album"; key: the artist's shown name, or the album's ref.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: box
    property string kind: "artist"
    property string key: ""
    property string heading: "info"
    property bool open: false
    property int rev: 0
    readonly property bool editable: !hop.guest && hop.profileReady
    readonly property var fields: kind === "artist"
        ? [{ k: "year", label: "year (formed or first active)", multi: false }, { k: "members", label: "band members", multi: false },
           { k: "genres", label: "genres", multi: false }, { k: "bio", label: "biography", multi: true }]
        : [{ k: "release", label: "release (date or year)", multi: false }, { k: "label", label: "label", multi: false },
           { k: "genres", label: "genres", multi: false }, { k: "overview", label: "overview", multi: true }]
    readonly property var info: { rev; return key !== "" ? hop.musicInfo(kind, key) : ({}) }
    readonly property string summary: {
        const i = info, parts = []
        if (kind === "artist") { if (i.year) parts.push(i.year); if (i.members) parts.push(i.members); if (i.genres) parts.push(i.genres) }
        else { if (i.release) parts.push(i.release); if (i.label) parts.push(i.label); if (i.genres) parts.push(i.genres) }
        return parts.join(" · ")
    }
    Connections { target: hop; function onMusicInfoChanged() { box.rev++ } }
    objectName: kind + "InfoBox"
    visible: key !== ""
    Layout.fillWidth: true
    implicitHeight: col.implicitHeight + 16
    color: Theme.panel

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
        spacing: 8
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            AbstractButton {
                id: head
                objectName: box.kind + "InfoToggle"
                Layout.fillWidth: true; implicitHeight: 30
                onClicked: box.open = !box.open
                Accessible.name: box.heading + (box.open ? ", open" : ", closed")
                contentItem: RowLayout {
                    spacing: 8
                    Label { text: box.open ? "▾" : "▸"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    Label { text: box.heading; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16); weight: Font.DemiBold } }
                    Label { visible: !box.open && box.summary !== ""; text: box.summary; Layout.fillWidth: true; elide: Text.ElideRight; color: Theme.muted
                            font { family: Theme.font; pixelSize: Theme.fs(13) } }
                    Item { visible: box.open || box.summary === ""; Layout.fillWidth: true }
                }
                background: Item {}
            }
            RatingChip { kind: box.kind; key: box.key; objectName: box.kind + "Rating" }
        }
        Repeater {
            model: box.open ? box.fields : []
            delegate: ColumnLayout {
                id: fld
                required property var modelData
                readonly property string stored: box.info[modelData.k] || ""
                Layout.fillWidth: true; spacing: 3
                onStoredChanged: if (!(modelData.multi ? area.activeFocus : line.activeFocus)) { if (modelData.multi) area.text = stored; else line.text = stored }
                Label { text: fld.modelData.label; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(12) } }
                TextField {
                    id: line
                    objectName: box.kind + "Info_" + fld.modelData.k
                    visible: !fld.modelData.multi
                    Layout.fillWidth: true
                    readOnly: !box.editable
                    selectByMouse: true
                    color: Theme.text; placeholderTextColor: Theme.dim
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                    Component.onCompleted: text = fld.stored
                    onEditingFinished: if (box.editable) hop.setMusicInfo(box.kind, box.key, fld.modelData.k, text)
                    onActiveFocusChanged: if (!activeFocus && box.editable && !fld.modelData.multi) hop.setMusicInfo(box.kind, box.key, fld.modelData.k, text)
                    background: Rectangle { color: Theme.bg; border { width: line.activeFocus ? 2 : 0; color: Theme.accent } }
                    EditMenu {}
                }
                TextArea {
                    id: area
                    objectName: box.kind + "Info_" + fld.modelData.k
                    visible: fld.modelData.multi
                    Layout.fillWidth: true; Layout.preferredHeight: 110
                    readOnly: !box.editable
                    wrapMode: TextArea.Wrap
                    selectByMouse: true
                    color: Theme.text; placeholderTextColor: Theme.dim
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                    Component.onCompleted: text = fld.stored
                    onActiveFocusChanged: if (!activeFocus && box.editable && fld.modelData.multi) hop.setMusicInfo(box.kind, box.key, fld.modelData.k, text)
                    background: Rectangle { color: Theme.bg; border { width: area.activeFocus ? 2 : 0; color: Theme.accent } }
                    EditMenu {}
                }
            }
        }
    }
}
