// SPDX-License-Identifier: LicenseRef-REE-2.0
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

    property string note: ""                    // the answer to a slash command, said plainly under the chat
    property int editing: -1                    // the message being edited (its place in the list), -1 for none
    function sendNow() {
        if (input.text.trim() === "" || !n) return
        const said = n.command(input.text)       // "" when it is no slash command
        if (said !== "") { root.note = said; input.text = ""; return }
        if (n.busy) return
        root.note = ""
        n.send(input.text)
        input.text = ""
    }
    // talking to notesy: what is said is added to the box (nothing is recorded; settings > voice commands has the rest)
    Connections {
        target: hop
        function onVoiceDictated(text) { if (hop.voiceDictating) input.text = (input.text.trim() === "" ? "" : input.text.trim() + " ") + text }
    }
    onVisibleChanged: if (!visible && hop.voiceDictating) hop.voiceDictating = false
    Component.onDestruction: if (hop.voiceDictating) hop.voiceDictating = false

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
            PlainButton { objectName: "notesyReset"; text: "reset"; implicitHeight: 38; enabled: !!root.n && !root.n.busy; onClicked: resetAsk.visible = true
                          Accessible.description: "wipes the whole chat and everything notesy remembers of it" }
        }

        Rectangle {   // reset asks first: it wipes the whole chat and what she remembers of it
            id: resetAsk
            objectName: "notesyResetAsk"
            visible: false
            Layout.fillWidth: true; Layout.maximumWidth: 640
            implicitHeight: resetCol.implicitHeight + 24
            color: Theme.panel; border { width: 1; color: Theme.danger }
            ColumnLayout {
                id: resetCol
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                spacing: 8
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) }
                        text: "wipe the whole chat? notesy forgets every earlier conversation, and the saved chat on this computer is deleted. this cannot be undone." }
                RowLayout {
                    spacing: 10
                    PlainButton { objectName: "notesyResetYes"; text: "wipe it all"; primary: true; onClicked: { root.n.resetAll(); root.note = "everything is wiped"; resetAsk.visible = false } }
                    PlainButton { objectName: "notesyResetNo"; text: "keep the chat"; onClicked: resetAsk.visible = false }
                }
            }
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
                required property int index
                readonly property bool lastAnswer: index === (root.n ? root.n.messages.length : 0) - 1 && !mine && !modelData.pending && index > 0
                readonly property bool isEditing: root.editing === index
                width: msgList.width
                height: bubble.height + actions.height + 2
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
                        visible: !row.isEditing
                        x: 14; y: 10
                        width: Math.min(row.width * 0.8 - 46 - 28, 600)
                        text: row.mine || row.modelData.text.trim() !== "" ? row.modelData.text.replace(/\n{3,}/g, "\n\n").trim() : "…"
                        wrapMode: Text.Wrap
                        color: row.mine ? Theme.ink : Theme.text
                        font { family: Theme.font; pixelSize: Theme.fs(16) }
                    }
                    TextArea {   // editing in place
                        id: editArea
                        objectName: "notesyEditArea_" + row.index
                        visible: row.isEditing
                        x: 6; y: 4
                        width: Math.min(row.width * 0.8 - 46 - 12, 620)
                        wrapMode: TextArea.Wrap
                        color: row.mine ? Theme.ink : Theme.text
                        font { family: Theme.font; pixelSize: Theme.fs(16) }
                        background: Item { }
                        Keys.onEscapePressed: root.editing = -1
                        onVisibleChanged: if (visible) { text = row.modelData.text; forceActiveFocus(); selectAll() }
                        EditMenu {}
                    }
                    states: State { when: row.isEditing; PropertyChanges { target: bubble; width: Math.min(row.width * 0.8 - 46, 640); height: editArea.implicitHeight + 12 } }
                }
                Row {   // what can be done to this message
                    id: actions
                    objectName: "notesyActions"
                    x: bubble.x + (row.mine ? bubble.width - width : 0)
                    y: bubble.height + 2
                    spacing: 14
                    height: visible ? 22 : 0
                    visible: !!root.n && !root.n.busy && !modelData.pending
                    component Act: Label {
                        id: act
                        signal clicked()
                        color: actHover.hovered ? Theme.text : Theme.dim
                        font { family: Theme.font; pixelSize: Theme.fs(12) }
                        Accessible.role: Accessible.Button; Accessible.name: text
                        HoverHandler { id: actHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: act.clicked() }
                    }
                    Act { objectName: "notesyEdit_" + row.index; visible: !row.isEditing && !(row.index === 0 && !row.mine); text: "edit"; onClicked: root.editing = row.index }
                    Act { objectName: "notesyEditSave_" + row.index; visible: row.isEditing; text: row.mine ? "save and send again" : "save"
                          onClicked: { const i = row.index, t = editArea.text, mine = row.mine; root.editing = -1; if (mine) root.n.editAndResend(i, t); else root.n.editMessage(i, t) } }   // (leave editing first: the list is rebuilt by the call)
                    Act { objectName: "notesyEditSaveOnly_" + row.index; visible: row.isEditing && row.mine; text: "save only"; onClicked: { const i = row.index, t = editArea.text; root.editing = -1; root.n.editMessage(i, t) } }
                    Act { objectName: "notesyEditCancel_" + row.index; visible: row.isEditing; text: "cancel"; onClicked: root.editing = -1 }
                    Act { objectName: "notesyRegenerate_" + row.index; visible: row.lastAnswer && !row.isEditing; text: "answer again"; onClicked: root.n.regenerate() }
                    Act { objectName: "notesyDelete_" + row.index; visible: !row.isEditing; text: "delete"; onClicked: { root.editing = -1; root.n.deleteMessage(row.index) } }
                }
            }
            Connections {
                target: root.n
                function onMessagesChanged() { later.run(msgList.positionViewAtEnd) }
            }
            Later { id: later }
            Component.onCompleted: later.run(positionViewAtEnd)
        }

        Label {
            objectName: "notesyNote"
            visible: root.note !== ""
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: root.note
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }
        Label {
            objectName: "notesyMicProblem"
            visible: hop.voiceDictationProblem !== "" && !hop.voiceDictating
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: "the microphone could not start: " + hop.voiceDictationProblem
            color: Theme.danger; font { family: Theme.font; pixelSize: Theme.fs(14) }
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
                    placeholderText: root.ready ? "say something to notesy…  (/help lists the slash commands)" : "notesy is not ready yet"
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
            MicButton {   // talk to her: what you say is added to the box (nothing is recorded)
                objectName: "notesyMic"
                Layout.preferredWidth: 46; Layout.preferredHeight: 46
                enabled: root.ready
                mode: "dictate"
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
