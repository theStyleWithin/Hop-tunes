import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HopTunes.Emu 1.0

// A game running in the built-in emulator (a libretro core in a helper process): the picture, the keyboard and controller, and a small menu.
// Escape (or the controller's back + start together) opens the menu; closing the game saves the game's own save.
Rectangle {
    id: root
    objectName: "emulatorView"
    color: "black"
    focus: visible
    property bool menuOpen: false
    readonly property var emu: hop.emu

    // keyboard -> a pad: arrows, Z/X/A/S (the four buttons), Q/W (shoulders), Enter (start), Right Shift or Backspace (select)
    readonly property var keyMap: ({})
    function buttonForKey(k) {
        switch (k) {
        case Qt.Key_Up: return "up"
        case Qt.Key_Down: return "down"
        case Qt.Key_Left: return "left"
        case Qt.Key_Right: return "right"
        case Qt.Key_X: return "a"
        case Qt.Key_Z: return "b"
        case Qt.Key_S: return "x"
        case Qt.Key_A: return "y"
        case Qt.Key_Q: return "l"
        case Qt.Key_W: return "r"
        case Qt.Key_Return: case Qt.Key_Enter: return "start"
        case Qt.Key_Shift: case Qt.Key_Backspace: return "select"
        }
        return ""
    }
    Keys.onPressed: function (e) {
        if (e.isAutoRepeat) { e.accepted = true; return }
        if (e.key === Qt.Key_Escape) { root.menuOpen = !root.menuOpen; emu.paused = root.menuOpen; e.accepted = true; return }
        if (e.key === Qt.Key_F5) { emu.saveState(0); e.accepted = true; return }
        if (e.key === Qt.Key_F9) { emu.loadState(0); e.accepted = true; return }
        const b = buttonForKey(e.key)
        if (b !== "") { emu.press(b, true); e.accepted = true }
    }
    Keys.onReleased: function (e) {
        if (e.isAutoRepeat) return
        const b = buttonForKey(e.key)
        if (b !== "") { emu.press(b, false); e.accepted = true }
    }
    // the controller: the Xbox names Hop-tunes uses, as the libretro pad (a = bottom button = libretro B)
    readonly property var padMap: ({ up: "up", down: "down", left: "left", right: "right", a: "b", b: "a", x: "y", y: "x", lb: "l", rb: "r", start: "start", back: "select" })
    Connections {
        target: hop.gamepad
        enabled: root.visible
        function onPressed(a) { if (padMap[a]) emu.press(padMap[a], true) }
        function onReleased(a) { if (padMap[a]) emu.press(padMap[a], false) }
    }
    onVisibleChanged: { hop.gamepad.setListening(visible); if (visible) { forceActiveFocus(); menuOpen = false } }

    EmuScreen {
        id: screen
        anchors.fill: parent
        session: root.emu
        smooth: false
    }

    Label {   // a short line: "state saved"
        id: note
        objectName: "emulatorNote"
        anchors { left: parent.left; bottom: parent.bottom; margins: 14 }
        visible: text !== ""
        text: ""
        color: "white"
        font { family: Theme.font; pixelSize: Theme.fs(16) }
        style: Text.Outline; styleColor: "black"
        Timer { id: noteTimer; interval: 2500; onTriggered: note.text = "" }
    }
    Connections {
        target: root.emu
        function onMessageChanged() { note.text = root.emu.message; noteTimer.restart() }
    }

    Rectangle {   // the game ended by itself: say why, plainly
        objectName: "emulatorEnded"
        anchors.fill: parent
        visible: !root.emu.running && root.emu.endedBecause !== ""
        color: "#000000cc"
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 560)
            spacing: 18
            Label { Layout.fillWidth: true; text: root.emu.endedBecause; wrapMode: Text.Wrap; color: "white"; font.family: Theme.font; font.pixelSize: Theme.fs(18); horizontalAlignment: Text.AlignHCenter }
            PlainButton { Layout.alignment: Qt.AlignHCenter; objectName: "emulatorEndedClose"; text: "back to the games"; onClicked: hop.emuClosed() }
        }
    }

    Rectangle {   // the menu
        objectName: "emulatorMenu"
        visible: root.menuOpen && root.emu.running
        anchors.fill: parent
        color: "#000000b0"
        MouseArea { anchors.fill: parent }
        ColumnLayout {
            anchors.centerIn: parent
            spacing: 10
            Label { Layout.alignment: Qt.AlignHCenter; text: root.emu.title; color: "white"; font { family: Theme.font; pixelSize: Theme.fs(22); bold: true } }
            PlainButton { Layout.alignment: Qt.AlignHCenter; objectName: "emulatorResume"; text: "resume"; onClicked: { root.menuOpen = false; root.emu.paused = false; root.forceActiveFocus() } }
            PlainButton { Layout.alignment: Qt.AlignHCenter; text: "save state (F5)"; onClicked: { root.emu.saveState(0); root.menuOpen = false; root.emu.paused = false; root.forceActiveFocus() } }
            PlainButton { Layout.alignment: Qt.AlignHCenter; text: "load state (F9)"; onClicked: { root.emu.loadState(0); root.menuOpen = false; root.emu.paused = false; root.forceActiveFocus() } }
            PlainButton { Layout.alignment: Qt.AlignHCenter; text: "restart the game"; onClicked: { root.emu.reset(); root.menuOpen = false; root.emu.paused = false; root.forceActiveFocus() } }
            PlainButton { Layout.alignment: Qt.AlignHCenter; objectName: "emulatorQuit"; text: "close the game"; onClicked: hop.emuClosed() }
            Label { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 8; color: "#bbbbbb"; font { family: Theme.font; pixelSize: Theme.fs(13) }
                    text: "keys: arrows move, X Z S A are the buttons, Q W the shoulders, Enter is start, Shift is select" }
        }
    }
}
