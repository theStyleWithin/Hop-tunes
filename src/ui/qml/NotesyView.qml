// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The AI tab: a plain chat window with Notesy, who runs on this computer (settings > AI). Nothing typed here leaves the device.
Item {
    id: root
    objectName: "notesyView"
    signal openSettings()

    readonly property var n: hop.notesy
    readonly property string state: n ? n.state : "nomodel"
    readonly property bool ready: state === "idle" || state === "loading" || state === "thinking"
    readonly property string status: state === "thinking" ? "typing…" : state === "loading" ? "waking up…"
                                   : state === "idle" ? "ready · " + n.modelName
                                   : state === "noengine" ? "needs her engine program" : "needs a model"

    function sendNow() {
        if (input.text.trim() === "" || !n || n.busy) return
        n.send(input.text)
        input.text = ""
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            NotesyFace {   // her, as in Musy Note: she flaps her wings while she is typing and blinks now and then
                objectName: "notesyFace"
                size: 92
                mood: root.state === "thinking" || root.state === "loading" ? "beam" : "wink"
                flapping: root.state === "thinking" || root.state === "loading"
                Layout.preferredWidth: 92; Layout.preferredHeight: 92
            }
            ColumnLayout {
                spacing: 0
                Label { text: "notesy"; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(26); weight: Font.Light } }
                Label { objectName: "notesyStatus"; text: root.status; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) } }
            }
            Item { Layout.fillWidth: true }
            PlainButton { objectName: "notesyNewChat"; text: "new chat"; implicitHeight: 38; enabled: !!root.n && !root.n.busy; onClicked: root.n.newChat() }
        }

        Rectangle {   // she cannot chat yet: what is missing
            objectName: "notesyNeeds"
            visible: !root.ready
            Layout.fillWidth: true; Layout.maximumWidth: 640
            implicitHeight: needCol.implicitHeight + 24
            color: Theme.panel
            ColumnLayout {
                id: needCol
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                spacing: 8
                Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: root.state === "noengine" ? "hi! i have a model, but i still need my engine program (llama-server) to think with. you can set it up in the AI settings."
                                                    : "hi! i’m notesy, but i don’t have a model to think with yet. you can download one (or use one you already have) in the AI settings."
                    color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) }
                }
                PlainButton { objectName: "notesyOpenSettings"; text: "open the AI settings"; primary: true; onClicked: root.openSettings() }
            }
        }

        ListView {
            id: msgList
            objectName: "notesyMessages"
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            spacing: 8
            model: root.n ? root.n.messages : []
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: Item {
                id: row
                required property var modelData
                readonly property bool mine: modelData.role === "user"
                width: msgList.width
                height: bubble.height
                NotesyFace {   // a small still picture of her beside each of her messages
                    visible: !row.mine
                    size: 44; animate: false; mood: "happy"
                    x: 0; y: Math.max(0, bubble.height / 2 - 22)
                }
                Rectangle {
                    id: bubble
                    objectName: "notesyBubble"
                    x: row.mine ? row.width - width - 14 : 46
                    width: Math.min(row.width * 0.8 - 46, Math.max(60, msgText.implicitWidth + 28))
                    height: msgText.implicitHeight + 20
                    radius: 14
                    color: row.mine ? Theme.accent : Theme.panel
                    Label {
                        id: msgText
                        x: 14; y: 10
                        width: Math.min(row.width * 0.8 - 46 - 28, 600)
                        text: row.mine || row.modelData.text.trim() !== "" ? row.modelData.text.replace(/\n{3,}/g, "\n\n").trim() : "…"
                        wrapMode: Text.Wrap
                        color: row.mine ? Theme.ink : Theme.text
                        font { family: Theme.font; pixelSize: Theme.fs(16) }
                    }
                }
            }
            Connections {
                target: root.n
                function onMessagesChanged() { Qt.callLater(msgList.positionViewAtEnd) }
            }
            Component.onCompleted: Qt.callLater(positionViewAtEnd)
        }

        Label {
            objectName: "notesyError"
            visible: !!root.n && root.n.error !== ""
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: root.n ? root.n.error : ""
            color: Theme.danger; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(140, Math.max(46, input.implicitHeight))
                TextArea {
                    id: input
                    objectName: "notesyInput"
                    placeholderText: root.ready ? "say something to notesy…" : "notesy is not ready yet"
                    enabled: root.ready
                    wrapMode: TextArea.Wrap
                    color: Theme.text; placeholderTextColor: Theme.dim
                    font { family: Theme.font; pixelSize: Theme.fs(16) }
                    background: Rectangle { color: Theme.panel; border { width: input.activeFocus ? 2 : 0; color: Theme.accent } }
                    Keys.onPressed: function (e) {
                        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !(e.modifiers & Qt.ShiftModifier)) { root.sendNow(); e.accepted = true }
                    }
                    EditMenu {}
                }
            }
            PlainButton {
                objectName: "notesySend"
                visible: !root.n || !root.n.busy
                text: "send"; primary: true; implicitHeight: 46
                enabled: root.ready && input.text.trim() !== ""
                onClicked: root.sendNow()
            }
            PlainButton {
                objectName: "notesyStop"
                visible: !!root.n && root.n.busy
                text: "stop"; implicitHeight: 46
                onClicked: root.n.stopReply()
            }
        }
    }
}
