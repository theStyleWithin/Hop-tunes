// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick

// With a controller you need to see what is selected: a ring around whatever has the focus, drawn over everything. It is only there while the
// controller is what was used last (a mouse or a keyboard hides it).
Item {
    id: root
    property Item win: null                      // the window's content item
    property Item focusItem: null
    readonly property bool wanted: hop.padNav.lastInput === "pad" && !!focusItem && focusItem.visible && focusItem !== win
    visible: wanted
    z: 150
    enabled: false
    function place() {
        const f = root.focusItem
        if (!root.wanted || !win) return
        const p = f.mapToItem(win, 0, 0)
        ring.x = p.x - 5; ring.y = p.y - 5; ring.width = f.width + 10; ring.height = f.height + 10
    }
    Timer { interval: 60; repeat: true; running: root.wanted; triggeredOnStart: true; onTriggered: root.place() }
    Rectangle {
        id: ring
        objectName: "padFocusRing"
        radius: 10; color: "transparent"
        border { width: 3; color: Theme.accent }
        Rectangle { anchors.fill: parent; anchors.margins: -2; radius: 12; color: "transparent"; border { width: 1; color: "#80000000" } }
    }
}
