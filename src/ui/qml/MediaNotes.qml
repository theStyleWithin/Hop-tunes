// SPDX-License-Identifier: LicenseRef-REE-2.0
// Offline reviews and replies for a video, ebook, audiobook, picture or podcast: yours alone, kept in this profile on this computer, never sent anywhere.
// kind: "video" | "ebook" | "audiobook" | "picture" | "podcast" | "recomp"; key: the item's path (or id). Reviews show for video, ebook, audiobook and recomp; replies for
// ebook, audiobook, picture, podcast and recomp (a video has its own comments).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: notes
        component ThemedCombo: ComboBox {
        id: cb
        font { family: Theme.font; pixelSize: Theme.fs(15) }
        implicitHeight: 40
        contentItem: Label {
            leftPadding: 12; rightPadding: 30
            text: cb.displayText
            color: Theme.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
            font: cb.font
        }
        indicator: Label { x: cb.width - width - 12; y: (cb.height - height) / 2; text: "\u25BE"; color: Theme.muted; font { pixelSize: Theme.fs(16) } }
        background: Rectangle { color: Theme.panel; border { width: cb.activeFocus || cb.popup.visible ? 2 : 0; color: Theme.accent } }
        delegate: Component {
            ItemDelegate {
                id: dlg
                required property int index
                required property var modelData
                width: cb.width
                highlighted: cb.highlightedIndex === index
                contentItem: Label { text: dlg.modelData; color: dlg.highlighted ? Theme.ink : Theme.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; font: cb.font }
                background: Rectangle { color: dlg.highlighted ? Theme.accent : "transparent" }
            }
        }
        popup: Popup {
            y: cb.height
            width: cb.width
            implicitHeight: Math.min(contentItem.implicitHeight + 2, 320)
            padding: 1
            contentItem: ListView {
                clip: true
                implicitHeight: contentHeight
                model: cb.popup.visible ? cb.delegateModel : null
                currentIndex: cb.highlightedIndex
                ScrollBar.vertical: ScrollBar {}
            }
            background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.border } }
        }
    }

    property string kind: ""
    property string key: ""
    property bool editable: !hop.guest
    readonly property bool hasReview: kind === "video" || kind === "ebook" || kind === "audiobook" || kind === "recomp"
    readonly property bool hasReplies: kind === "ebook" || kind === "audiobook" || kind === "picture" || kind === "podcast" || kind === "recomp"
    property var note: ({})
    function refresh() { note = key === "" ? ({}) : hop.mediaNote(kind, key) }
    onKindChanged: refresh()
    onKeyChanged: refresh()
    Component.onCompleted: refresh()
    Connections { target: hop; function onMediaNotesChanged() { notes.refresh() } }
    visible: key !== "" && (hasReview || hasReplies)
    spacing: 12
    objectName: "mediaNotes"

    Rectangle {   // ---- the review: every part optional ----
        id: reviewBox
        objectName: "mediaReviewBox"
        visible: notes.hasReview
        Layout.fillWidth: true
        implicitHeight: reviewCol.implicitHeight + 24
        color: Theme.panel
        property int score: notes.note.reviewScore || 0
        property int stars: notes.note.reviewStars || 0
        property string recommend: notes.note.reviewRecommend || ""
        function save(sc, st, rc) { hop.setMediaReview(notes.kind, notes.key, sc, st, rc, reviewText.text) }
        ColumnLayout {
            id: reviewCol
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
            spacing: 8
            Label { text: "offline review"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17); weight: Font.DemiBold } }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "your honest take, only for you: nothing is posted, nobody judges it, and every part is optional."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 16
                Row {
                    spacing: 6
                    Label { text: "score"; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                    ThemedCombo {
                        objectName: "mediaReviewScore"
                        enabled: notes.editable
                        width: 90
                        model: ["-"].concat(["1", "2", "3", "4", "5", "6", "7", "8", "9", "10"])
                        currentIndex: reviewBox.score
                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                        onActivated: function (i) { reviewBox.save(i, reviewBox.stars, reviewBox.recommend) }
                    }
                    Label { text: "/ 10"; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                }
                Row {
                    spacing: 2
                    Label { text: "stars"; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter; rightPadding: 6; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                    Repeater {
                        model: 5
                        delegate: AbstractButton {
                            id: starBtn
                            required property int index
                            objectName: "mediaReviewStar_" + (index + 1)
                            enabled: notes.editable
                            width: 30; height: 30
                            onClicked: reviewBox.save(reviewBox.score, reviewBox.stars === index + 1 ? 0 : index + 1, reviewBox.recommend)
                            Accessible.name: (index + 1) + " star" + (index ? "s" : "")
                            contentItem: Label { text: starBtn.index < reviewBox.stars ? "★" : "☆"; color: starBtn.index < reviewBox.stars ? Theme.accent : Theme.muted; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: Theme.fs(20) }
                            background: Item {}
                        }
                    }
                }
                Row {
                    spacing: 6
                    Repeater {
                        model: [["yes", "recommended"], ["no", "not recommended"]]
                        delegate: AbstractButton {
                            id: recBtn
                            required property var modelData
                            objectName: "mediaReviewRecommend_" + modelData[0]
                            readonly property bool on: reviewBox.recommend === modelData[0]
                            enabled: notes.editable
                            implicitHeight: 30; implicitWidth: recLabel.implicitWidth + 24
                            onClicked: reviewBox.save(reviewBox.score, reviewBox.stars, on ? "" : modelData[0])
                            background: Rectangle { radius: height / 2; color: recBtn.on ? Theme.accent : "transparent"; border { width: recBtn.on ? 0 : 1; color: Theme.borderSoft } }
                            contentItem: Label { id: recLabel; text: recBtn.modelData[1]; color: recBtn.on ? Theme.ink : Theme.text2; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                        }
                    }
                }
            }
            TextArea {
                id: reviewText
                objectName: "mediaReviewText"
                Layout.fillWidth: true; Layout.preferredHeight: 150
                readOnly: !notes.editable
                wrapMode: TextArea.Wrap
                selectByMouse: true
                color: Theme.text
                font { family: Theme.font; pixelSize: Theme.fs(15) }
                placeholderText: "write as much as you like …"; placeholderTextColor: Theme.dim
                text: notes.note.reviewText || ""
                onActiveFocusChanged: if (!activeFocus && notes.editable) reviewBox.save(reviewBox.score, reviewBox.stars, reviewBox.recommend)
                background: Rectangle { color: Theme.bg; border { width: reviewText.activeFocus ? 2 : 0; color: Theme.accent } }
                EditMenu {}
            }
        }
    }

    Rectangle {   // ---- the replies: the conversation stays on this computer ----
        id: replyBox
        objectName: "mediaReplyBox"
        visible: notes.hasReplies
        Layout.fillWidth: true
        implicitHeight: replyCol.implicitHeight + 24
        color: Theme.panel
        ColumnLayout {
            id: replyCol
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
            spacing: 8
            Label { text: "offline replies"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17); weight: Font.DemiBold } }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "talk about this here: replies stay in this profile on this computer, nothing is posted or sent."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
            Repeater {
                model: notes.note.replies || []
                delegate: Rectangle {
                    id: replyItem
                    required property int index
                    required property var modelData
                    objectName: "mediaReply_" + index
                    Layout.fillWidth: true
                    color: Theme.bg
                    implicitHeight: replyInner.implicitHeight + 16
                    ColumnLayout {
                        id: replyInner
                        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: replyItem.modelData.by || "me"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13); weight: Font.DemiBold } }
                            Label { text: Qt.formatDateTime(new Date(replyItem.modelData.at * 1000), "d MMM yyyy, hh:mm"); color: Theme.muted; Layout.fillWidth: true; font { family: Theme.font; pixelSize: Theme.fs(12) } }
                            AbstractButton {
                                objectName: "mediaReplyRemove_" + replyItem.index
                                visible: notes.editable
                                implicitWidth: 28; implicitHeight: 28
                                onClicked: hop.removeMediaReply(notes.kind, notes.key, replyItem.modelData.id)
                                Accessible.name: "delete this reply"
                                contentItem: Label { text: "×"; color: Theme.muted; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: Theme.fs(18) }
                                background: Item {}
                            }
                        }
                        Label { Layout.fillWidth: true; text: replyItem.modelData.text; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                    }
                }
            }
            TextArea {
                id: replyText
                objectName: "mediaReplyText"
                visible: notes.editable
                Layout.fillWidth: true; Layout.preferredHeight: 80
                wrapMode: TextArea.Wrap
                selectByMouse: true
                color: Theme.text
                font { family: Theme.font; pixelSize: Theme.fs(15) }
                placeholderText: "write a reply …"; placeholderTextColor: Theme.dim
                background: Rectangle { color: Theme.bg; border { width: replyText.activeFocus ? 2 : 0; color: Theme.accent } }
                EditMenu {}
            }
            PlainButton {
                objectName: "mediaReplyAdd"
                visible: notes.editable
                text: "reply"; primary: true; implicitHeight: 36
                enabled: replyText.text.trim() !== ""
                onClicked: { hop.addMediaReply(notes.kind, notes.key, replyText.text); replyText.text = "" }
            }
        }
    }
}
