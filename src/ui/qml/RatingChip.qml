// SPDX-License-Identifier: LicenseRef-REE-2.0
// A small offline rating for an artist, album or song: stars (1 to 5) and/or a score (1 to 10), yours alone, kept in this profile on this computer.
// Click it to rate; click the same star again to clear it. kind: "artist" | "album" | "song" | "recomp"; key: the shown artist name, the album's ref, or the song's path.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AbstractButton {
    id: chip
    property string kind: "song"
    property string key: ""
    property int rev: 0
    readonly property var note: { rev; return key !== "" ? hop.mediaNote(kind, key) : ({}) }
    readonly property int stars: note.reviewStars || 0
    readonly property int score: note.reviewScore || 0
    readonly property bool editable: !hop.guest && hop.profileReady
    function save(sc, st) { hop.setMediaReview(kind, key, sc, st, note.reviewRecommend || "", note.reviewText || "") }   // (a written review, if there is one, is kept)
    Connections { target: hop; function onMediaNotesChanged() { chip.rev++ } }
    hoverEnabled: true
    implicitHeight: 28; implicitWidth: label.implicitWidth + 16
    enabled: key !== ""
    onClicked: if (editable) pop.open()
    Accessible.name: (stars > 0 || score > 0) ? "rating: " + (stars > 0 ? stars + " of 5 stars" : "") + (score > 0 ? " score " + score + " of 10" : "") : "rate"
    ToolTip.visible: hovered && !pop.visible; ToolTip.delay: 600
    ToolTip.text: editable ? "rate it: stars and a score, only for you" : "sign in to a profile to rate"
    background: Rectangle { color: chip.hovered ? Theme.hover : "transparent"; border { width: 1; color: (chip.stars > 0 || chip.score > 0) ? Theme.accent : Theme.line } }
    contentItem: Label {
        id: label
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        text: (chip.stars > 0 || chip.score > 0) ? (chip.stars > 0 ? "★ " + chip.stars : "") + (chip.stars > 0 && chip.score > 0 ? " · " : "") + (chip.score > 0 ? chip.score + "/10" : "") : "☆ rate"
        color: (chip.stars > 0 || chip.score > 0) ? Theme.accent : Theme.muted
        font { family: Theme.font; pixelSize: Theme.fs(13) }
    }
    Popup {
        id: pop
        objectName: "ratingPopup"
        y: chip.height + 4
        padding: 12
        modal: false
        background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.line } }
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: "stars"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } }
            Row {
                spacing: 2
                Repeater {
                    model: 5
                    delegate: AbstractButton {
                        id: star
                        required property int index
                        objectName: "ratingStar_" + (index + 1)
                        width: 34; height: 34
                        onClicked: chip.save(chip.score, chip.stars === index + 1 ? 0 : index + 1)
                        Accessible.name: (index + 1) + " star" + (index ? "s" : "")
                        contentItem: Label { text: star.index < chip.stars ? "★" : "☆"; color: star.index < chip.stars ? Theme.accent : Theme.muted
                                             horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: Theme.fs(24) }
                    }
                }
            }
            Label { text: "score out of 10"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } }
            Flow {
                Layout.preferredWidth: 5 * 36
                spacing: 2
                Repeater {
                    model: 10
                    delegate: AbstractButton {
                        id: sc
                        required property int index
                        objectName: "ratingScore_" + (index + 1)
                        width: 34; height: 30
                        onClicked: chip.save(chip.score === index + 1 ? 0 : index + 1, chip.stars)
                        Accessible.name: "score " + (index + 1)
                        background: Rectangle { color: chip.score === sc.index + 1 ? Theme.accent : (sc.hovered ? Theme.hover : "transparent"); border { width: 1; color: Theme.line } }
                        contentItem: Label { text: sc.index + 1; color: chip.score === sc.index + 1 ? Theme.ink : Theme.text; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                             font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    }
                }
            }
            PlainButton {
                objectName: "ratingClear"
                text: "clear rating"; implicitHeight: 32
                enabled: chip.stars > 0 || chip.score > 0
                onClicked: { chip.save(0, 0); pop.close() }
            }
        }
    }
}
