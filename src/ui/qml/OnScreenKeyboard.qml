// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls

// Hop-tunes' own on-screen keyboard, made for a game controller and for touch (the Steam Deck): big keys along the bottom of the window with what is being
// typed shown above them (the field itself may be hidden behind the keys). It is only shown when hop.keyboard says Hop-tunes' keyboard is the one in use,
// so the system's keyboard (KDE's, Steam's) never comes up with it.
// Controller: d-pad or stick moves over the keys, A types, X deletes, Y is a space, LB and RB move the text cursor, start sends (enter), B closes.
Item {
    id: root
    objectName: "onScreenKeyboard"
    property Item target: null
    property bool opened: false
    property bool shift: false
    property bool caps: false
    property string keyLayer: "abc"          // "abc" | "sym"
    property int selRow: 1
    property real selX: 0.5               // where along the row the highlighted key is (0 to 1)
    readonly property bool multiline: !!target && typeof target.accepted !== "function"
    visible: opened
    z: 200
    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
    height: bar.height + keys.implicitHeight + 24

    readonly property var abcRows: [
        ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"],
        ["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"],
        ["a", "s", "d", "f", "g", "h", "j", "k", "l", "'"],
        [{ k: "shift", t: "⇧", w: 1.5 }, "z", "x", "c", "v", "b", "n", "m", { k: "back", t: "⌫", w: 1.5 }],
        [{ k: "keyLayer", t: "?123", w: 1.5 }, { k: "left", t: "◀", w: 1 }, { k: "space", t: "space", w: 4 }, { k: "right", t: "▶", w: 1 }, { k: "enter", t: "go", w: 2.5 }]
    ]
    readonly property var symRows: [
        ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"],
        ["!", "@", "#", "$", "%", "^", "&", "*", "(", ")"],
        ["-", "_", "=", "+", "[", "]", "{", "}", "\\", "|"],
        [{ k: "keyLayer", t: "abc", w: 1.5 }, ";", ":", "\"", ",", ".", "/", "?", { k: "back", t: "⌫", w: 1.5 }],
        [{ k: "left", t: "◀", w: 1.5 }, "<", { k: "space", t: "space", w: 4 }, ">", { k: "right", t: "▶", w: 1.5 }, { k: "enter", t: "go", w: 1.5 }]
    ]
    readonly property var rows: keyLayer === "abc" ? abcRows : symRows

    function open(field) {
        if (!field) return
        target = field
        const digits = (field.inputMethodHints & (Qt.ImhDigitsOnly | Qt.ImhFormattedNumbersOnly)) !== 0
        keyLayer = digits ? "sym" : "abc"
        shift = false; caps = false
        selRow = digits ? 0 : 1; selX = 0.5
        opened = true
    }
    function close() { opened = false; target = null }
    function keyText(k) {
        const t = typeof k === "string" ? k : k.t
        return (keyLayer === "abc" && typeof k === "string" && (shift || caps)) ? t.toUpperCase() : t
    }
    function widthOf(k) { return typeof k === "string" ? 1 : k.w }
    function colAt(row, x) {   // the key of `row` at fraction x of the row's width
        const r = rows[row]
        let total = 0
        for (let i = 0; i < r.length; ++i) total += widthOf(r[i])
        let acc = 0
        for (let i = 0; i < r.length; ++i) {
            const w = widthOf(r[i])
            if (x * total <= acc + w) return i
            acc += w
        }
        return r.length - 1
    }
    function centreOf(row, col) {
        const r = rows[row]
        let total = 0, acc = 0
        for (let i = 0; i < r.length; ++i) total += widthOf(r[i])
        for (let i = 0; i < col; ++i) acc += widthOf(r[i])
        return (acc + widthOf(r[col]) / 2) / total
    }
    function insertText(t) {
        if (!target) return
        if (target.selectedText.length > 0) target.remove(target.selectionStart, target.selectionEnd)
        target.insert(target.cursorPosition, t)
    }
    function backspace() {
        if (!target) return
        if (target.selectedText.length > 0) target.remove(target.selectionStart, target.selectionEnd)
        else if (target.cursorPosition > 0) target.remove(target.cursorPosition - 1, target.cursorPosition)
    }
    function send() {
        if (!target) return
        if (multiline) { insertText("\n"); return }
        const t = target
        target.accepted()
        if (t === target) close()
    }
    function pressKey(k) {
        if (typeof k === "string") {
            insertText(keyText(k))
            if (shift && !caps) shift = false
            return
        }
        switch (k.k) {
        case "shift": if (shift && !caps) { caps = true } else if (caps) { caps = false; shift = false } else { shift = true } break
        case "back": backspace(); break
        case "space": insertText(" "); break
        case "enter": send(); break
        case "left": if (target) target.cursorPosition = Math.max(0, target.cursorPosition - 1); break
        case "right": if (target) target.cursorPosition = Math.min(target.length, target.cursorPosition + 1); break
        case "keyLayer": keyLayer = keyLayer === "abc" ? "sym" : "abc"; selRow = Math.min(selRow, rows.length - 1); break
        }
    }
    function moveSel(dir) {
        if (dir === "left" || dir === "right") {
            const r = rows[selRow], c = colAt(selRow, selX)
            const n = dir === "left" ? (c + r.length - 1) % r.length : (c + 1) % r.length
            selX = centreOf(selRow, n)
        } else {
            const c = colAt(selRow, selX)
            const x = centreOf(selRow, c)
            selRow = dir === "up" ? (selRow + rows.length - 1) % rows.length : (selRow + 1) % rows.length
            selX = x
        }
    }
    Connections {
        target: hop.gamepad
        enabled: root.opened
        function onPressed(action) {
            switch (action) {
            case "left": case "right": case "up": case "down": root.moveSel(action); break
            case "a": root.pressKey(root.rows[root.selRow][root.colAt(root.selRow, root.selX)]); break
            case "x": root.backspace(); break
            case "y": root.insertText(" "); break
            case "lb": if (root.target) root.target.cursorPosition = Math.max(0, root.target.cursorPosition - 1); break
            case "rb": if (root.target) root.target.cursorPosition = Math.min(root.target.length, root.target.cursorPosition + 1); break
            case "start": root.send(); break
            case "b": case "back": root.close(); break
            }
        }
    }
    Connections {   // the field went away or lost the focus to something else (not to these keys: they never take it)
        target: root.target
        enabled: root.opened && !!root.target
        function onActiveFocusChanged() { if (root.target && !root.target.activeFocus) root.close() }
    }
    onTargetChanged: if (opened && !target) opened = false

    Rectangle { anchors.fill: parent; color: Theme.bgDeep; border { width: 1; color: Theme.line } }
    Item {   // what is being typed
        id: bar
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
        height: 46
        Rectangle { anchors.fill: parent; radius: 8; color: Theme.panel; border { width: 1; color: Theme.border } }
        Label {
            objectName: "oskPreview"
            anchors { left: parent.left; right: closeBtn.left; verticalCenter: parent.verticalCenter; margins: 12 }
            elide: Text.ElideLeft
            color: Theme.text
            font { family: Theme.font; pixelSize: Theme.fs(20) }
            readonly property string raw: root.target ? root.target.text : ""
            readonly property bool secret: !!root.target && root.target.echoMode === TextInput.Password
            text: {
                if (!root.target) return ""
                const shown = secret ? raw.replace(/./g, "•") : raw.replace(/\n/g, " ↵ ")
                const at = Math.min(root.target.cursorPosition, shown.length)
                return shown.length === 0 && root.target.placeholderText ? "" : shown.slice(0, at) + "|" + shown.slice(at)
            }
        }
        Label {
            visible: !!root.target && root.target.text.length === 0 && !!root.target.placeholderText
            anchors { left: parent.left; verticalCenter: parent.verticalCenter; leftMargin: 12 }
            text: root.target ? root.target.placeholderText : ""
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(18) }
        }
        AbstractButton {
            id: closeBtn
            objectName: "oskClose"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: 6 }
            width: 36; height: 36; focusPolicy: Qt.NoFocus
            Accessible.name: "close the keyboard"
            onClicked: root.close()
            background: Rectangle { radius: 18; color: parent.hovered ? Theme.hover : "transparent" }
            contentItem: Label { text: "✕"; color: Theme.text2; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: 18 }
        }
    }
    Column {
        id: keys
        anchors { left: parent.left; right: parent.right; top: bar.bottom; margins: 12; topMargin: 10 }
        spacing: 6
        Repeater {
            model: root.rows.length
            delegate: Row {
                id: keyRow
                required property int index
                readonly property var rowKeys: root.rows[index]
                readonly property real unit: (keys.width - (rowKeys.length - 1) * spacing) / (function () { let t = 0; for (let i = 0; i < rowKeys.length; ++i) t += root.widthOf(rowKeys[i]); return t })()
                spacing: 6
                Repeater {
                    model: keyRow.rowKeys.length
                    delegate: AbstractButton {
                        id: key
                        required property int index
                        readonly property var def: keyRow.rowKeys[index]
                        readonly property bool special: typeof def !== "string"
                        readonly property bool picked: root.selRow === keyRow.index && root.colAt(keyRow.index, root.selX) === index
                        objectName: "oskKey_" + keyRow.index + "_" + index
                        width: root.widthOf(def) * keyRow.unit + (root.widthOf(def) - 1) * 6 * 0
                        height: Math.max(40, Math.min(64, (root.parent ? root.parent.height : 700) * 0.075))
                        focusPolicy: Qt.NoFocus
                        Accessible.name: root.keyText(def)
                        onClicked: { root.selRow = keyRow.index; root.selX = root.centreOf(keyRow.index, index); root.pressKey(def) }
                        background: Rectangle {
                            radius: 8
                            color: key.pressed ? Theme.hover : (key.special ? (key.def.k === "enter" ? Theme.accent : Theme.bar) : Theme.panel)
                            border { width: key.picked ? 3 : 1; color: key.picked ? Theme.accent : Theme.borderSoft }
                        }
                        contentItem: Label {
                            text: root.keyText(key.def)
                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            color: key.special && key.def.k === "enter" ? Theme.ink : ((key.def.k === "shift" && (root.shift || root.caps)) ? Theme.accent : Theme.text)
                            font { family: Theme.font; pixelSize: Theme.fs(key.special && key.def.t.length > 2 ? 17 : 22); weight: Font.Medium }
                        }
                    }
                }
            }
        }
    }
}
