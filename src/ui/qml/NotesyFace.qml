// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick

// Notesy as she looks in Musy Note: a round, chubby golden music note with big shiny eyes, rosy cheeks, tiny wings and little orange
// feet. She blinks now and then, bobs gently, and flaps her wings while she is typing. (The same drawing as the game's note.)
Canvas {
    id: cv
    property real size: 80
    property string mood: "wink"       // wink | happy | beam | scared
    property bool flapping: false      // her wings go up and down (she is thinking)
    property bool animate: true        // blinking and bobbing (a small avatar in a list stays still)
    property bool blink: false
    property int wing: 0
    readonly property real rad: size * 0.217
    width: size; height: size
    transform: Translate { y: cv.animate && !Theme.reduceMotion ? cv.bob : 0 }
    property real bob: 0
    onMoodChanged: requestPaint()
    onBlinkChanged: requestPaint()
    onWingChanged: requestPaint()
    onSizeChanged: requestPaint()
    SequentialAnimation on bob {
        running: cv.animate && !Theme.reduceMotion && cv.visible
        loops: Animation.Infinite
        NumberAnimation { to: -cv.size * 0.03; duration: 900; easing.type: Easing.InOutSine }
        NumberAnimation { to: cv.size * 0.01; duration: 900; easing.type: Easing.InOutSine }
    }
    Timer { interval: 2800; running: cv.animate && cv.visible; repeat: true; onTriggered: { cv.blink = true; blinkOff.start() } }
    Timer { id: blinkOff; interval: 130; onTriggered: cv.blink = false }
    Timer {
        interval: 230; running: cv.flapping && cv.visible; repeat: true
        onTriggered: cv.wing = cv.wing === 1 ? -1 : 1
        onRunningChanged: if (!running) cv.wing = 0
    }
    onPaint: {
        const g = getContext("2d")
        g.reset()
        const cx = width / 2, cy = height * 0.56, r = rad
        const body = "#ffc93c"
        const dark = "#2b2140"
        // soft glow
        const glow = g.createRadialGradient(cx, cy, r * 0.8, cx, cy, r * 2.1)
        glow.addColorStop(0, Qt.rgba(1, 0.9, 0.4, 0.30)); glow.addColorStop(1, Qt.rgba(1, 0.9, 0.4, 0))
        g.fillStyle = glow; g.beginPath(); g.arc(cx, cy, r * 2.1, 0, 6.2832); g.fill()
        // wings: two little pale ovals, up when flapping up, down when flapping down
        const wa = wing > 0 ? -0.9 : (wing < 0 ? 0.55 : -0.25)
        for (const side of [-1, 1]) {
            g.save()
            g.translate(cx + side * r * 0.95, cy + r * 0.05)
            g.rotate(side * wa)
            g.fillStyle = "#f4f8fc"; g.strokeStyle = "#b8c7d6"; g.lineWidth = Math.max(1, r * 0.05)
            g.beginPath(); g.ellipse(side > 0 ? 0 : -r * 0.95, -r * 0.3, r * 0.95, r * 0.62); g.fill(); g.stroke()
            g.restore()
        }
        // the stem and the flag
        g.strokeStyle = body; g.fillStyle = body; g.lineWidth = r * 0.3; g.lineCap = "round"
        g.beginPath(); g.moveTo(cx + r * 0.78, cy - r * 0.55); g.lineTo(cx + r * 0.78, cy - r * 2.0); g.stroke()
        g.beginPath()
        g.moveTo(cx + r * 0.78, cy - r * 2.0)
        g.bezierCurveTo(cx + r * 1.7, cy - r * 1.95, cx + r * 1.95, cy - r * 1.3, cx + r * 1.4, cy - r * 0.75)
        g.bezierCurveTo(cx + r * 1.55, cy - r * 1.35, cx + r * 1.25, cy - r * 1.6, cx + r * 0.78, cy - r * 1.6)
        g.closePath(); g.fill()
        // little orange feet
        g.fillStyle = "#ff9a3c"
        g.beginPath(); g.ellipse(cx - r * 0.78, cy + r * 0.82, r * 0.62, r * 0.36); g.fill()
        g.beginPath(); g.ellipse(cx + r * 0.16, cy + r * 0.82, r * 0.62, r * 0.36); g.fill()
        // the round body with a little shine and a darker rim
        const bg = g.createRadialGradient(cx - r * 0.35, cy - r * 0.4, r * 0.15, cx, cy, r * 1.05)
        bg.addColorStop(0, Qt.lighter(body, 1.35)); bg.addColorStop(0.7, body); bg.addColorStop(1, Qt.darker(body, 1.25))
        g.fillStyle = bg
        g.beginPath(); g.arc(cx, cy, r, 0, 6.2832); g.fill()
        g.strokeStyle = Qt.darker(body, 1.3); g.globalAlpha = 0.5; g.lineWidth = Math.max(1, r * 0.05)
        g.beginPath(); g.arc(cx, cy, r, 0, 6.2832); g.stroke(); g.globalAlpha = 1
        // rosy cheeks
        g.fillStyle = "#ff7aa2"; g.globalAlpha = 0.6
        g.beginPath(); g.ellipse(cx - r * 0.82, cy + r * 0.18, r * 0.34, r * 0.22); g.fill()
        g.beginPath(); g.ellipse(cx + r * 0.48, cy + r * 0.18, r * 0.34, r * 0.22); g.fill()
        g.globalAlpha = 1
        // eyes
        const ex = r * 0.36, ey = cy - r * 0.08
        const closed = function (x) { g.strokeStyle = dark; g.lineWidth = r * 0.1; g.lineCap = "round"; g.beginPath(); g.arc(x, ey + r * 0.04, r * 0.17, 3.4, 6.0); g.stroke() }
        const open = function (x, big) {
            g.fillStyle = dark
            g.beginPath(); g.ellipse(x - r * 0.2 * big, ey - r * 0.27 * big, r * 0.4 * big, r * 0.54 * big); g.fill()
            g.fillStyle = "#ffffff"                                  // a big and a small sparkle
            g.beginPath(); g.arc(x - r * 0.07, ey - r * 0.14 * big, r * 0.12 * big, 0, 6.2832); g.fill()
            g.beginPath(); g.arc(x + r * 0.08, ey + r * 0.12 * big, r * 0.055 * big, 0, 6.2832); g.fill()
        }
        const big = mood === "scared" ? 1.22 : 1.0
        if (blink) { closed(cx - ex); closed(cx + ex) }
        else if (mood === "wink") { open(cx - ex, 1.0); closed(cx + ex) }      // the wink: one eye shut
        else { open(cx - ex, big); open(cx + ex, big) }
        // the mouth
        g.strokeStyle = dark; g.fillStyle = dark; g.lineWidth = r * 0.1; g.lineCap = "round"
        const my = cy + r * 0.36
        if (mood === "scared") {
            g.beginPath(); g.ellipse(cx - r * 0.1, my - r * 0.08, r * 0.2, r * 0.26); g.fill()
        } else if (mood === "wink" || mood === "beam") {                 // an open happy smile with a little pink tongue
            g.beginPath(); g.moveTo(cx - r * 0.28, my - r * 0.08); g.quadraticCurveTo(cx, my + r * 0.4, cx + r * 0.28, my - r * 0.08); g.closePath(); g.fill()
            g.fillStyle = "#ff8fb0"
            g.beginPath(); g.ellipse(cx - r * 0.1, my + r * 0.12, r * 0.2, r * 0.1); g.fill()
        } else {
            g.beginPath(); g.moveTo(cx - r * 0.2, my - r * 0.02); g.quadraticCurveTo(cx, my + r * 0.2, cx + r * 0.2, my - r * 0.02); g.stroke()
        }
    }
    Component.onCompleted: requestPaint()
}
