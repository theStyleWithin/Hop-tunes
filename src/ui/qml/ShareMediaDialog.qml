// SPDX-License-Identifier: LicenseRef-REE-2.0
// "Copy or move to another profile" for songs, albums, artists, videos, pictures, ebooks, audiobooks and podcasts. Opened by hop.requestShare(kind, paths, label).
// Copy = a second name for the same file (a hard link: no extra disk space); move = the file goes into the other profile's own folder. Never to a profile with a PIN.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dlg
    objectName: "shareMediaDialog"
    property string kind: ""
    property var paths: []
    property string label: ""
    property string mode: "copy"           // "copy" | "move"
    property string result: ""
    property bool needsConfirm: false
    property string pendingProfile: ""
    property bool finished: false

    modal: true; focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 40 : 440, 460)
    padding: 16
    background: Rectangle { color: Theme.bg; border { width: 1; color: Theme.border } radius: 6 }

    Connections {
        target: hop
        function onShareRequested(kind, paths, label) {
            dlg.kind = kind; dlg.paths = paths; dlg.label = label
            dlg.result = ""; dlg.needsConfirm = false; dlg.finished = false; dlg.mode = "copy"
            dlg.open()
        }
    }

    function run(profileId, real) {
        const r = hop.shareMedia(kind, paths, profileId, mode === "copy", real)
        needsConfirm = r.needsConfirm === true
        pendingProfile = needsConfirm ? profileId : ""
        if (needsConfirm) result = r.message
        else if (r.ok) { finished = true; result = (r.done > 0 ? r.done + " file" + (r.done === 1 ? "" : "s") + (mode === "copy" ? " copied" : " moved") : "") + (r.already > 0 ? (r.done > 0 ? ", " : "") + r.already + " already there" : "") }
        else result = r.message || "that did not work"
    }

    contentItem: ColumnLayout {
        spacing: 10
        Label {
            Layout.fillWidth: true; elide: Text.ElideRight
            text: dlg.label
            color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(18); weight: Font.DemiBold }
        }
        Row {
            spacing: 8
            Repeater {
                model: [["copy", "copy to…"], ["move", "move to…"]]
                delegate: AbstractButton {
                    id: modeBtn
                    required property var modelData
                    objectName: "shareMode_" + modelData[0]
                    readonly property bool on: dlg.mode === modelData[0]
                    implicitHeight: 32; implicitWidth: modeLabel.implicitWidth + 28
                    enabled: !dlg.finished
                    onClicked: { dlg.mode = modelData[0]; dlg.result = ""; dlg.needsConfirm = false }
                    background: Rectangle { radius: height / 2; color: modeBtn.on ? Theme.accent : "transparent"; border { width: modeBtn.on ? 0 : 1; color: Theme.borderSoft } }
                    contentItem: Label { id: modeLabel; text: modeBtn.modelData[1]; color: modeBtn.on ? Theme.ink : Theme.text2; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                }
            }
        }
        Label {
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: dlg.mode === "copy" ? "a copy is a second name for the same file on this drive: it takes no extra space, and the original stays where it is."
                                      : "a move puts the file in the other profile's own folder: it leaves your library (it is still one file, nothing is duplicated)."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        Repeater {
            model: dlg.opened ? hop.gameMoveTargets() : []
            delegate: Button {
                required property var modelData
                objectName: "shareTo_" + modelData.name
                Layout.fillWidth: true
                enabled: !dlg.finished
                readonly property bool censor: modelData.hidden && hop.blurHiddenProfiles
                text: modelData.name + (modelData.hidden ? "  (hidden)" : "")
                onClicked: dlg.run(modelData.id, false)
                contentItem: Label { text: parent.text; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.fs(16) }
                                     layer.enabled: parent.censor; layer.textureSize: Qt.size(Math.max(1, Math.round(width / 12)), 2); layer.smooth: true }
                background: Rectangle { implicitHeight: 40; color: parent.hovered ? Theme.hover : Theme.panel }
            }
        }
        Label {
            visible: dlg.opened && hop.gameMoveTargets().length === 0
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: "there is no other profile without a PIN to hand this to."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }
        Label {
            objectName: "shareResult"
            visible: dlg.result !== ""
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: dlg.result
            color: dlg.needsConfirm ? Theme.text : Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }
        Button {
            objectName: "shareRealCopy"
            visible: dlg.needsConfirm
            text: dlg.mode === "copy" ? "copy for real" : "copy for real, then remove the originals"
            onClicked: dlg.run(dlg.pendingProfile, true)
            contentItem: Label { text: parent.text; color: Theme.ink; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(15) } }
            background: Rectangle { implicitHeight: 38; color: Theme.accent; radius: 4 }
        }
        Button {
            objectName: "shareClose"
            Layout.alignment: Qt.AlignRight
            text: dlg.finished ? "done" : "cancel"
            onClicked: dlg.close()
            contentItem: Label { text: parent.text; color: Theme.text2; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(15) } }
            background: Rectangle { implicitWidth: 90; implicitHeight: 36; color: parent.hovered ? Theme.hover : "transparent" }
        }
    }
}
