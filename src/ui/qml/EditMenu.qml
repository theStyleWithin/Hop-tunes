// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls

// Put one inside any TextField or TextArea (`EditMenu {}`): a right click (or a long press with a finger) opens cut, copy, paste, select all and clear,
// a tap with a finger asks for Hop-tunes' keyboard when that is the one in use, and the field joins the keyboard policy (hop.keyboard) so the
// system's keyboard does not pop up on top of it.
Item {
    id: em
    anchors.fill: parent
    readonly property Item field: parent
    readonly property bool canEdit: !!field && !field.readOnly
    function openAt(x, y) {
        if (!field) return
        field.forceActiveFocus()
        menu.popup(em, x, y)
    }
    Component.onCompleted: if (field) hop.keyboard.attach(field)

    TapHandler {   // a right click
        acceptedButtons: Qt.RightButton
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: function (point) { em.openAt(point.position.x, point.position.y) }
    }
    TapHandler {   // a long press with a finger
        acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Stylus
        longPressThreshold: 0.6
        onLongPressed: em.openAt(point.position.x, point.position.y)
    }
    TapHandler {   // a short tap with a finger: Hop-tunes' keyboard (only when it is the one in use)
        acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Stylus
        onTapped: { if (em.field) { em.field.forceActiveFocus(); hop.keyboard.show(em.field) } }
    }

    Menu {
        id: menu
        objectName: "editMenu"
        background: Rectangle { implicitWidth: 200; color: Theme.panel; border { width: 1; color: Theme.line } }
        component Row: MenuItem {
            contentItem: Label { text: parent.text; color: parent.enabled ? Theme.text : Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(15) } leftPadding: 6 }
            background: Rectangle { implicitHeight: 34; color: parent.highlighted ? Theme.hover : "transparent" }
        }
        Row { objectName: "editMenuCut"; text: "cut"; enabled: em.canEdit && !!em.field && em.field.selectedText.length > 0 && em.field.echoMode !== TextInput.Password; onTriggered: em.field.cut() }
        Row { objectName: "editMenuCopy"; text: "copy"; enabled: !!em.field && em.field.selectedText.length > 0 && em.field.echoMode !== TextInput.Password; onTriggered: em.field.copy() }
        Row { objectName: "editMenuPaste"; text: "paste"; enabled: em.canEdit && !!em.field && em.field.canPaste; onTriggered: em.field.paste() }
        Row { objectName: "editMenuSelectAll"; text: "select all"; enabled: !!em.field && em.field.length > 0; onTriggered: em.field.selectAll() }
        Row { objectName: "editMenuClear"; text: "clear"; enabled: em.canEdit && !!em.field && em.field.length > 0; onTriggered: { em.field.selectAll(); em.field.remove(0, em.field.length) } }
    }
}
