// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "live on kick": on a game's page, a video box with whoever is live playing that game (most watched first), and a button on each side to
// step to the next one. Nothing plays until the person presses play (unless they turned autoplay on in settings > kick), and nothing is
// asked of Kick until the page is opened. No stream: "no signal".
Item {
    id: root
    objectName: "gameLivePanel"
    property string title: ""            // the game on show
    property bool active: false          // false: this copy is hidden, nothing is asked and nothing plays
    readonly property var kick: hop.kick
    readonly property bool built: hop.netAppsBuilt && kick !== null && kick !== undefined
    readonly property string state: built ? kick.gameLiveState : ""
    readonly property var stream: built ? kick.gameLiveStream : ({})
    property bool wantPlay: false        // the person pressed play on the stream on show
    readonly property bool playing: active && wantPlay && state === "streams" && (stream.playbackUrl || "") !== "" && stream.gone !== true
    implicitHeight: col.implicitHeight

    function look() {
        wantPlay = false
        if (!built || !active || title === "") return
        kick.lookForGameStreams(title)
    }
    onActiveChanged: { if (active) look(); else { wantPlay = false; if (built) kick.leaveGameStreams() } }
    onTitleChanged: if (active) look()
    Component.onCompleted: if (active) look()
    // a different stream: stopped, unless autoplay is on
    Connections {
        target: root.built ? root.kick : null
        function onGameLiveChanged() {
            if (root.kick.gameAutoplay && root.active && root.state === "streams" && root.stream.gone !== true) root.wantPlay = true
        }
    }
    readonly property string streamKey: (stream.slug || "")
    onStreamKeyChanged: if (!(built && kick.gameAutoplay)) wantPlay = false

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top }
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            Label { text: "live on kick"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17); weight: Font.DemiBold } }
            Label {
                objectName: "gameLiveCategory"
                visible: root.state === "streams"
                Layout.fillWidth: true; elide: Text.ElideRight
                text: root.built ? "· " + root.kick.gameLiveCategory : ""
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            AbstractButton {   // the previous stream of this game
                objectName: "gameLivePrev"
                visible: root.state === "streams" && root.kick.gameLiveCount > 1
                implicitWidth: 34; implicitHeight: 34
                Layout.alignment: Qt.AlignVCenter
                onClicked: root.kick.stepGameStream(-1)
                Accessible.name: "previous stream"
                contentItem: Label { text: "‹"; color: parent.hovered ? Theme.accent : Theme.text2; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: Theme.fs(30) }
                background: Item {}
                hoverEnabled: true
            }
            Item {
                id: screen
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(140, (root.width - 2 * 34 - 2 * 6) * 9 / 16)     // 16:9 of the room between the two step buttons
                Layout.minimumWidth: 160
                Rectangle { anchors.fill: parent; color: "#050507"; border { width: 1; color: Theme.line } }
                KickPlayer {
                    id: player
                    anchors.fill: parent
                    visible: root.playing
                    url: root.playing ? root.stream.playbackUrl : ""
                    onRetryRequested: root.kick.stepGameStream(0)
                }
                // the stream's own picture and a play button (nothing is loaded from the stream until it is pressed)
                Item {
                    anchors.fill: parent
                    visible: root.state === "streams" && !root.playing
                    Image {
                        anchors.fill: parent
                        source: root.stream.thumb || ""
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        opacity: 0.55
                    }
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: parent.width - 24
                        spacing: 8
                        Label {
                            Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                            text: root.stream.gone === true ? (root.stream.name + " went offline") : (root.stream.name || "")
                            color: "white"; font { family: Theme.font; pixelSize: Theme.fs(18); weight: Font.DemiBold }
                        }
                        Label {
                            Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                            text: root.stream.title || ""
                            color: "#dddddd"; font { family: Theme.font; pixelSize: Theme.fs(13) }
                        }
                        Label {
                            Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter
                            text: root.stream.viewersText ? root.stream.viewersText + " watching" : ""
                            color: "#dddddd"; font { family: Theme.font; pixelSize: Theme.fs(13) }
                        }
                        PlainButton {
                            objectName: "gameLivePlay"
                            Layout.alignment: Qt.AlignHCenter
                            text: "▶ play"; primary: true; implicitHeight: 38
                            enabled: root.stream.gone !== true && (root.stream.playbackUrl || "") !== ""
                            onClicked: root.wantPlay = true
                        }
                    }
                }
                // nothing to show: no signal
                Label {
                    objectName: "gameLiveState"
                    anchors.centerIn: parent
                    width: parent.width - 30
                    horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
                    visible: root.state !== "streams"
                    color: Theme.muted
                    font { family: Theme.font; pixelSize: Theme.fs(root.state === "none" ? 22 : 14); letterSpacing: root.state === "none" ? 3 : 0 }
                    text: !root.built ? "kick is not part of this build"
                        : root.state === "looking" ? "looking …"
                        : root.state === "none" ? "NO SIGNAL"
                        : root.state === "off" ? "turn kick on in settings > apps to see who is playing this game live"
                        : root.state === "error" ? root.kick.gameLiveText
                        : ""
                }
            }
            AbstractButton {   // the next stream of this game
                objectName: "gameLiveNext"
                visible: root.state === "streams" && root.kick.gameLiveCount > 1
                implicitWidth: 34; implicitHeight: 34
                Layout.alignment: Qt.AlignVCenter
                onClicked: root.kick.stepGameStream(1)
                Accessible.name: "next stream"
                contentItem: Label { text: "›"; color: parent.hovered ? Theme.accent : Theme.text2; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: Theme.fs(30) }
                background: Item {}
                hoverEnabled: true
            }
        }
        RowLayout {   // under the picture: previous, play / stop, next
            Layout.fillWidth: true
            visible: root.state === "streams"
            spacing: 10
            Item { Layout.fillWidth: true }
            PlainButton {
                objectName: "gameLivePrevBelow"
                text: "◁"; implicitWidth: 44; implicitHeight: 36
                enabled: root.kick.gameLiveCount > 1
                onClicked: root.kick.stepGameStream(-1)
                Accessible.name: "previous stream"
            }
            PlainButton {
                objectName: "gameLivePlayToggle"
                text: root.playing ? "■ stop" : "▶ play"; primary: true; implicitWidth: 100; implicitHeight: 36
                enabled: root.playing || (root.stream.gone !== true && (root.stream.playbackUrl || "") !== "")
                onClicked: root.wantPlay = !root.playing
            }
            PlainButton {
                objectName: "gameLiveNextBelow"
                text: "▷"; implicitWidth: 44; implicitHeight: 36
                enabled: root.kick.gameLiveCount > 1
                onClicked: root.kick.stepGameStream(1)
                Accessible.name: "next stream"
            }
            Item { Layout.fillWidth: true }
        }
        Label {
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            visible: root.state === "streams"
            text: (root.kick.gameLiveIndex + 1) + " of " + root.kick.gameLiveCount + " · only the game's title is sent to kick, and a stream never starts by itself unless you turn that on in settings > kick."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(12) }
        }
    }
}
