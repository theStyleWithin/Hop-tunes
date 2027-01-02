// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls

// A microphone button. mode "voice" (beside the status box): a click turns voice commands on, mutes them and unmutes them, and the ring flickers
// with the sound the microphone hears, so you can see it is picking you up. mode "dictate" (in the Notesy chat): a click starts and stops
// talking to Notesy; what you say is added to her box. Nothing is recorded in either; the sound is looked at in memory and thrown away.
Item {
    id: root
    property string mode: "voice"
    readonly property bool dictate: mode === "dictate"
    // what it shows: off | listening | muted | problem
    readonly property string st: {
        if (dictate) return hop.voiceDictating ? "listening" : (hop.voiceDictationProblem !== "" ? "problem" : "off")
        if (!hop.voiceEnabled) return "off"
        const s = hop.voiceStatus
        return s === "listening" ? "listening" : s === "muted" ? "muted" : s === "off" ? "off" : "problem"
    }
    readonly property real level: st === "listening" ? Math.min(1, hop.voiceLevel * 3) : 0      // (speech is quiet next to the full scale)
    implicitWidth: 36; implicitHeight: 36
    Accessible.role: Accessible.Button
    Accessible.name: tip.text

    // the glow that flickers with the voice
    Rectangle {
        anchors.centerIn: parent
        width: root.width * (0.9 + 0.35 * root.level); height: width; radius: width / 2
        color: "#ff4d4d"
        opacity: root.st === "listening" ? 0.12 + 0.55 * root.level : 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 90 } }
        Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: 90 } }
    }
    Rectangle {
        id: disc
        anchors.centerIn: parent
        width: Math.min(root.width, root.height) - 6; height: width; radius: width / 2
        color: root.st === "listening" ? "#d0101014" : Theme.panel
        border { width: root.st === "problem" || hov.hovered ? 2 : 1; color: root.st === "listening" ? "#ff4d4d" : root.st === "problem" ? "#f5b518" : (hov.hovered ? Theme.accent : Theme.line) }
        opacity: root.enabled ? 1 : 0.4
    }
    Canvas {   // the microphone, drawn (no font needed); a slash through it when it is off or muted
        id: icon
        anchors.centerIn: parent
        width: 18; height: 20
        property color ink: root.st === "listening" ? "#ffffff" : root.st === "problem" ? "#f5b518" : Theme.dim
        property bool slashed: root.st === "off" || root.st === "muted"
        onInkChanged: requestPaint()
        onSlashedChanged: requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.strokeStyle = ink; c.fillStyle = ink; c.lineWidth = 1.8; c.lineCap = "round"
            c.beginPath(); c.roundedRect ? c.roundedRect(6, 1, 6, 10, 3, 3) : c.rect(6, 1, 6, 10); c.fill()
            c.beginPath(); c.arc(9, 9, 6, 0.15 * Math.PI, 0.85 * Math.PI, false); c.stroke()
            c.beginPath(); c.moveTo(9, 15); c.lineTo(9, 18); c.moveTo(5.5, 18); c.lineTo(12.5, 18); c.stroke()
            if (slashed) { c.strokeStyle = Theme.danger; c.lineWidth = 2; c.beginPath(); c.moveTo(2, 2); c.lineTo(16, 18); c.stroke() }
        }
    }
    HoverHandler { id: hov; cursorShape: Qt.PointingHandCursor }
    TapHandler {
        enabled: root.enabled
        onTapped: {
            if (root.dictate) { hop.voiceDictating = !hop.voiceDictating; return }
            if (root.st === "off") hop.voiceEnabled = true
            else if (root.st === "listening") hop.voiceMuted = true
            else if (root.st === "muted") hop.voiceMuted = false
            else { hop.voiceEnabled = false; hop.voiceEnabled = true }        // a problem: try again
        }
    }
    ToolTip {
        id: tip
        visible: hov.hovered
        delay: 300
        text: root.dictate
              ? (root.st === "listening" ? "listening: say what you want to tell notesy (click to stop)" : root.st === "problem" ? "could not listen: " + hop.voiceDictationProblem
                                                                                                                : "talk to notesy (the microphone is used only while this is on)")
              : (root.st === "listening" ? "listening for “" + hop.voiceWake + "”: click to mute the microphone"
                 : root.st === "muted" ? "microphone muted: click to listen again"
                 : root.st === "problem" ? "voice commands cannot listen: " + hop.voiceStatus + " (settings > voice commands)"
                 : "voice commands are off: click to turn them on")
    }
}
