// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Adding a games folder: say what it is (so Hop-tunes does not guess), see what would be found, then add it. A mis-click is caught here.
Popup {
    id: root
    objectName: "gamesFolderConfirm"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    padding: 18
    width: Math.min(460, parent ? parent.width - 24 : 460)

    property url folder
    property string kind: "auto"
    readonly property var info: root.opened || root.visible ? hop.previewGamesFolder(folder, kind) : ({ sentence: "", ok: false })
    function show(url) { folder = url; kind = "auto"; open() }

    background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.border } }
    contentItem: ColumnLayout {
        spacing: 12
        Label { text: "add this games folder"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(20) } }
        Label { text: root.info.path || ""; color: Theme.muted; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true; Layout.minimumWidth: 0; font { family: Theme.font; pixelSize: Theme.fs(13) } }
        Label { text: "what is in it?"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } }
        PillRow {
            Layout.fillWidth: true
            namePrefix: "gamesFolderKind_"
            items: [["let hop-tunes see", "auto"], ["a steam library", "steam"], ["roms and discs", "roms"]]
            current: root.kind
            onPicked: function (v) { root.kind = v }
        }
        Label {
            objectName: "gamesFolderSummary"
            text: root.info.sentence || ""
            color: root.info.ok ? Theme.text2 : "#ffb347"
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
            font { family: Theme.font; pixelSize: Theme.fs(16) }
        }
        Label {
            visible: root.kind === "steam"
            text: "only Steam and GOG games are looked for: nothing that looks like a ROM is shelved."
            color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8
            PlainButton { objectName: "gamesFolderCancel"; text: "cancel"; onClicked: root.close() }
            PlainButton {
                objectName: "gamesFolderAdd"
                text: "add this folder"; primary: true
                enabled: !!root.info.ok
                onClicked: { hop.addGamesFolderAs(root.folder, root.kind); root.close() }
            }
        }
    }
}
