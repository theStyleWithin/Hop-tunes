// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Settings > appearance > colours and background: a colour (or a moving rainbow) for the text in each part of the window, and what is behind the
// window (the theme's own dark, a colour, a gradient, or a picture of your own). The apps page and the games menu keep their own pictures: those
// are painted over this one.
ColumnLayout {
    id: root
    objectName: "lookSettings"
    spacing: 10

    readonly property var areas: [["sections", "section names"], ["tabs", "tabs"], ["subtabs", "small tabs"], ["artists", "artist list"], ["details", "albums & songs"], ["player", "player bar"]]
    readonly property var colours: ["#ffffff", "#d0d0d6", "#8a8a93", "#ff5c5c", "#ff8a4c", "#ffc857", "#f2e94e", "#a6e22e", "#4cd964", "#2ee6a6", "#4fd1c5", "#5ac8fa",
                                    "#4c8dff", "#7a5cff", "#b06cff", "#ff6cf0", "#ff4f9a", "#ff9aa2", "#ffd6a5", "#fdffb6", "#caffbf", "#9bf6ff", "#a0c4ff", "#bdb2ff"]
    readonly property var solids: ["#000000", "#0b0b0d", "#1a1033", "#0d2438", "#10291f", "#2b1018", "#2a2010", "#3a3a42", "#f4f4f6", "#fff4e0", "#e6f0ff"]
    readonly property var gradients: ["grad:#0f2027,#2c5364", "grad:#41295a,#2f0743", "grad:#1d4350,#a43931", "grad:#232526,#414345", "grad:#134e5e,#71b280",
                                      "grad:#f12711,#f5af19", "grad:#ff9a9e,#fad0c4", "grad:#a18cd1,#fbc2eb"]
    property string pickArea: ""
    property string message: ""

    component Swatch: Rectangle {
        id: sw
        property bool on: false
        property color fillA: "transparent"
        property color fillB: fillA
        property string tip: ""
        property bool blocked: false          // the hard rule: this one would not show (or would hide text), so it is greyed out and refused
        signal chosen()
        opacity: blocked ? 0.3 : 1
        width: 28; height: 28; radius: 14
        gradient: Gradient { GradientStop { position: 0; color: sw.fillA } GradientStop { position: 1; color: sw.fillB } }
        border { width: sw.on ? 3 : 1; color: sw.on ? Theme.accent : Theme.border }
        Accessible.role: Accessible.Button
        Accessible.name: sw.tip + (sw.blocked ? " (would not show)" : "")
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: sw.chosen() }
        ToolTip.visible: hov.hovered && sw.tip !== ""; ToolTip.text: sw.tip; ToolTip.delay: 400
        HoverHandler { id: hov }
    }

    Label {
        objectName: "lookProblem"
        visible: hop.lookProblem !== ""
        Layout.fillWidth: true; wrapMode: Text.WordWrap; text: hop.lookProblem
        color: Theme.danger; font { family: Theme.font; pixelSize: 15 }
    }
    Label { text: "colours"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
    Label {
        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: 14 }
        text: "pick a colour for the text in each part of the window, a moving rainbow, fire or blue fire. “theme” goes back to the normal look."
    }
    Repeater {
        model: root.areas
        delegate: ColumnLayout {
            id: area
            required property var modelData
            readonly property string key: modelData[0]
            readonly property string current: hop.textColors[key] === undefined ? "" : hop.textColors[key]
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: area.modelData[1]
                color: Theme.tint(area.key, Theme.text, 0)
                font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 }
            }
            Flow {
                Layout.fillWidth: true; spacing: 6
                PlainButton {
                    objectName: "colorTheme_" + area.key
                    text: "theme"; primary: area.current === ""; implicitHeight: 28; implicitWidth: 64
                    onClicked: hop.setTextColor(area.key, "")
                }
                Repeater {
                    model: root.colours
                    delegate: Swatch {
                        required property string modelData
                        objectName: "colorSwatch_" + area.key + "_" + modelData.substring(1)
                        fillA: modelData; tip: modelData
                        blocked: { hop.textColors; hop.mainBackground; hop.mainDim; hop.theme; return !hop.textColorAllowed(area.key, modelData) }
                        on: area.current === modelData
                        onChosen: hop.setTextColor(area.key, modelData)
                    }
                }
                Rectangle {   // the moving rainbow
                    id: rb
                    objectName: "colorRainbow_" + area.key
                    width: 64; height: 28; radius: 14
                    border { width: area.current === "rainbow" ? 3 : 1; color: area.current === "rainbow" ? Theme.accent : Theme.border }
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.00; color: "#ff5c5c" }
                        GradientStop { position: 0.17; color: "#ffc857" }
                        GradientStop { position: 0.34; color: "#a6e22e" }
                        GradientStop { position: 0.51; color: "#2ee6a6" }
                        GradientStop { position: 0.68; color: "#4c8dff" }
                        GradientStop { position: 0.85; color: "#b06cff" }
                        GradientStop { position: 1.00; color: "#ff4f9a" }
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: "rainbow"
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: hop.setTextColor(area.key, "rainbow") }
                    Label { anchors.centerIn: parent; text: "rainbow"; color: "#111"; font { family: Theme.font; pixelSize: 12; weight: Font.Medium } }
                }
                Rectangle {   // a moving fire
                    objectName: "colorFire_" + area.key
                    width: 64; height: 28; radius: 14
                    border { width: area.current === "fire" ? 3 : 1; color: area.current === "fire" ? Theme.accent : Theme.border }
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: "#b3120b" }
                        GradientStop { position: 0.35; color: "#ff5a1f" }
                        GradientStop { position: 0.7; color: "#ff9d1f" }
                        GradientStop { position: 1.0; color: "#ffe45c" }
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: "fire"
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: hop.setTextColor(area.key, "fire") }
                    Label { anchors.centerIn: parent; text: "fire"; color: "#111"; font { family: Theme.font; pixelSize: 12; weight: Font.Medium } }
                }
                Rectangle {   // a moving blue fire
                    objectName: "colorBluefire_" + area.key
                    width: 78; height: 28; radius: 14
                    border { width: area.current === "bluefire" ? 3 : 1; color: area.current === "bluefire" ? Theme.accent : Theme.border }
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: "#0b2a9e" }
                        GradientStop { position: 0.35; color: "#1f6bff" }
                        GradientStop { position: 0.7; color: "#37c8ff" }
                        GradientStop { position: 1.0; color: "#d4f6ff" }
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: "blue fire"
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: hop.setTextColor(area.key, "bluefire") }
                    Label { anchors.centerIn: parent; text: "blue fire"; color: "#111"; font { family: Theme.font; pixelSize: 12; weight: Font.Medium } }
                }
                PlainButton {
                    objectName: "colorCustom_" + area.key
                    text: "any colour…"; implicitHeight: 28
                    onClicked: { root.pickArea = area.key; colourDialog.selectedColor = area.current.indexOf("#") === 0 ? area.current : "#4fd1c5"; colourDialog.open() }
                }
            }
        }
    }
    PlainButton { objectName: "colorsReset"; text: "all text back to the theme"; implicitHeight: 34; onClicked: hop.resetTextColors() }
    ColorDialog {
        id: colourDialog
        title: "pick a colour"
        onAccepted: if (root.pickArea !== "") hop.setTextColor(root.pickArea, selectedColor.toString())
    }

    // ---- what is behind the window ----
    Label { text: "background"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
    Label {
        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: 14 }
        text: "what is behind everything: the normal dark, a colour, a gradient, or a picture of your own (a resized copy is kept in your profile on this computer; nothing is uploaded). the apps page and the games menu keep their own pictures and are drawn on top of this."
    }
    Flow {
        Layout.fillWidth: true; spacing: 6
        PlainButton { objectName: "bgTheme"; text: "theme"; primary: hop.mainBackground === ""; implicitHeight: 28; implicitWidth: 64; onClicked: hop.setMainBackground("") }
        Repeater {
            model: root.solids
            delegate: Swatch {
                required property string modelData
                objectName: "bgSolid_" + modelData.substring(1)
                fillA: modelData; tip: modelData
                blocked: { hop.textColors; hop.mainDim; hop.theme; return !hop.backgroundAllowed(modelData) }
                on: hop.mainBackground === modelData
                onChosen: hop.setMainBackground(modelData)
            }
        }
        Repeater {
            model: root.gradients
            delegate: Swatch {
                required property string modelData
                objectName: "bgGradient_" + index
                required property int index
                fillA: modelData.substring(5).split(",")[0]; fillB: modelData.substring(5).split(",")[1]; tip: "gradient"
                blocked: { hop.textColors; hop.mainDim; hop.theme; return !hop.backgroundAllowed(modelData) }
                on: hop.mainBackground === modelData
                onChosen: hop.setMainBackground(modelData)
            }
        }
        PlainButton {
            objectName: "bgCustom"
            text: "any colour…"; implicitHeight: 28
            onClicked: { root.pickArea = ""; bgDialog.open() }
        }
    }
    Flow {
        Layout.fillWidth: true; spacing: 10
        Repeater {
            model: hop.appsBackgrounds
            delegate: Rectangle {
                required property var modelData
                objectName: "bgPhoto_" + modelData.id
                width: 120; height: 68; radius: 8; clip: true; color: Theme.panel
                border { width: hop.mainBackground === "photo:" + modelData.id ? 3 : 1; color: hop.mainBackground === "photo:" + modelData.id ? Theme.accent : Theme.border }
                Image { anchors.fill: parent; anchors.margins: 1; source: modelData.url; fillMode: Image.PreserveAspectCrop; asynchronous: true; cache: false; sourceSize.width: 240 }
                MouseArea { anchors.fill: parent; onClicked: hop.setMainBackground("photo:" + modelData.id) }
            }
        }
    }
    RowLayout {
        spacing: 10
        PlainButton { objectName: "bgAddPicture"; text: "add a picture"; primary: true; implicitHeight: 38; onClicked: bgPictureDialog.open() }
    }
    Label { objectName: "bgMessage"; visible: root.message !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.danger; text: root.message; font { family: Theme.font; pixelSize: 13 } }
    RowLayout {
        visible: hop.mainBackground.indexOf("photo:") === 0; Layout.fillWidth: true; spacing: 10
        Label { text: "dim"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) } }
        Slider {
            objectName: "mainDimSlider"
            Layout.fillWidth: true; from: 0; to: 60; stepSize: 5; snapMode: Slider.SnapAlways
            value: hop.mainDim
            onMoved: hop.mainDim = Math.round(value)
        }
        Label { text: hop.mainDim + "%"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } Layout.preferredWidth: 38 }
    }
    FileDialog {
        id: bgPictureDialog
        title: "choose a picture for the background"
        nameFilters: ["pictures (*.png *.jpg *.jpeg *.webp *.bmp)"]
        onAccepted: root.message = hop.addMainBackground(selectedFile)
    }
    ColorDialog {
        id: bgDialog
        title: "pick a background colour"
        onAccepted: hop.setMainBackground(selectedColor.toString())
    }
}
