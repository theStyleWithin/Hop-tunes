// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick

// A little drawn crown (no emoji font needed): the mark of a game the person has beaten.
Canvas {
    id: crown
    property color fill: "#f2c94c"
    property color edge: "#8a6a10"
    implicitWidth: 22; implicitHeight: 16
    onFillChanged: requestPaint()
    onWidthChanged: requestPaint()
    onPaint: {
        const c = getContext("2d"), w = width, h = height
        c.clearRect(0, 0, w, h)
        c.beginPath()
        c.moveTo(w * 0.06, h * 0.92); c.lineTo(w * 0.02, h * 0.22); c.lineTo(w * 0.28, h * 0.52)
        c.lineTo(w * 0.5, h * 0.06); c.lineTo(w * 0.72, h * 0.52); c.lineTo(w * 0.98, h * 0.22); c.lineTo(w * 0.94, h * 0.92)
        c.closePath()
        c.fillStyle = crown.fill; c.fill()
        c.lineWidth = 1; c.strokeStyle = crown.edge; c.stroke()
    }
}
