// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// settings: this profile (name, colour, picture, PIN, remove) and the folders it watches.
Item {
    id: root
    signal back()
    signal addFolderRequested()
    signal addVideoFolderRequested()
    signal addVideoCategoryFolderRequested(string category)
    signal addSectionFolderRequested(string kind)
    signal addGamesFolderRequested()
    property string aiMsg: ""
    // scroll the page to the AI section (the layout is made fresh first, and again once it settles, so the place is right)
    function showAi() { aiScroll(); aiScrollAgain.restart() }
    function aiScroll() { settingsFlick.contentY = Math.max(0, Math.min(settingsFlick.contentHeight - settingsFlick.height, aiHeader.mapToItem(settingsFlick.contentItem, 0, 0).y - 8)) }
    Timer { id: aiScrollAgain; interval: 150; onTriggered: root.aiScroll() }

    property string profileMsg: ""
    property var invite: ({})          // the invite code just made (sharing)
    property bool showNetHelp: false
    property bool confirmRemove: false
    // eject / export: "" idle, "export" or "eject" while a saved file is being shown
    property string keepMode: ""
    property var keepResult: null
    property bool haveFile: false

    // A settings row: label and control side by side; on phones it is a rounded card with the control under its label.
    // a drop-down in the app's own colours (the stock one is a bright box in the dark theme)
    component ThemedCombo: ComboBox {
        id: cb
        font { family: Theme.font; pixelSize: Theme.fs(15) }
        implicitHeight: 40
        contentItem: Label {
            leftPadding: 12; rightPadding: 30
            text: cb.displayText
            color: Theme.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
            font: cb.font
        }
        indicator: Label { x: cb.width - width - 12; y: (cb.height - height) / 2; text: "\u25BE"; color: Theme.muted; font { pixelSize: Theme.fs(16) } }
        background: Rectangle { color: Theme.panel; border { width: cb.activeFocus || cb.popup.visible ? 2 : 0; color: Theme.accent } }
        delegate: Component {
            ItemDelegate {
                id: dlg
                required property int index
                required property var modelData
                width: cb.width
                highlighted: cb.highlightedIndex === index
                contentItem: Label { text: dlg.modelData; color: dlg.highlighted ? Theme.ink : Theme.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; font: cb.font }
                background: Rectangle { color: dlg.highlighted ? Theme.accent : "transparent" }
            }
        }
        popup: Popup {
            y: cb.height
            width: cb.width
            implicitHeight: Math.min(contentItem.implicitHeight + 2, 320)
            padding: 1
            contentItem: ListView {
                clip: true
                implicitHeight: contentHeight
                model: cb.popup.visible ? cb.delegateModel : null
                currentIndex: cb.highlightedIndex
                ScrollBar.vertical: ScrollBar {}
            }
            background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.border } }
        }
    }

    component SRow: Rectangle {
        id: sr
        property real spacing: 16
        default property alias content: sg.data
        color: Theme.compact ? Theme.panel : "transparent"
        radius: 12
        Layout.fillWidth: Theme.compact
        implicitWidth: sg.implicitWidth + (Theme.compact ? 28 : 0)
        implicitHeight: sg.implicitHeight + (Theme.compact ? 28 : 0)
        GridLayout {
            id: sg
            anchors { fill: parent; margins: Theme.compact ? 14 : 0 }
            columns: Theme.compact ? 1 : 99
            columnSpacing: sr.spacing
            rowSpacing: 8
        }
    }

    // Segmented choice: one of a few options, the chosen one filled with the accent.
    component Choice: Row {
        id: ch
        property var options: []     // [[value, label], …]
        property var value
        signal picked(var v)
        spacing: 0
        Layout.fillWidth: Theme.compact
        Layout.minimumWidth: 0
        Layout.preferredWidth: Theme.compact ? 100 : -1
        Repeater {
            model: ch.options
            delegate: Component {   // explicit: Qt 6.4 does not wrap delegates inside inline components
            AbstractButton {
                id: ob
                required property var modelData
                readonly property bool on: ch.value === modelData[0]
                objectName: "choice_" + modelData[0]
                hoverEnabled: true
                onClicked: ch.picked(modelData[0])
                Accessible.name: modelData[1]
                Accessible.checked: on
                contentItem: Label {
                    text: ob.modelData[1]; color: ob.on ? Theme.ink : Theme.text
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
                width: Theme.compact ? Math.floor(ch.width / Math.max(1, ch.options.length)) : implicitWidth
                background: Rectangle {
                    implicitWidth: Math.max(90, ob.contentItem.implicitWidth + 28); implicitHeight: Theme.compact ? 44 : 40
                    radius: Theme.compact ? 22 : 0
                    color: ob.on ? Theme.accent : (ob.hovered ? Theme.hover : "transparent")
                    border { width: 1; color: ob.on ? Theme.accent : (Theme.compact ? Theme.borderSoft : Theme.border) }
                }
            }
            }
        }
    }

    FileDialog {
        id: keepDialog
        title: root.keepMode === "eject" ? "save your profile before it goes" : "save a copy of your profile"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        currentFile: "file://" + hop.suggestedExportName()
        nameFilters: ["hop-tunes profile (*.json)"]
        onAccepted: { root.haveFile = false; root.keepResult = hop.exportProfileTo(selectedFile) }
        onRejected: if (!root.keepResult || !root.keepResult.ok) root.keepMode = ""
    }

    FileDialog {
        id: aiEngineDialog
        title: "choose the engine program (llama-server)"
        onAccepted: root.aiMsg = hop.notesy.setEnginePath(selectedFile)
    }
    FolderPick {
        id: aiFolderPick
        objectName: "aiFolderPick"
        title: "choose a folder with models"
        onAccepted: root.aiMsg = hop.notesy.addFolder(selectedFolder)
    }

    FileDialog {
        id: avatarDialog
        title: "choose a picture"
        nameFilters: ["pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"]
        onAccepted: root.profileMsg = hop.setProfileAvatar(selectedFile)
    }

    Flickable {
        objectName: "settingsFlick"
        id: settingsFlick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        contentWidth: width
        flickableDirection: Flickable.VerticalFlick
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { }

    ColumnLayout {
        id: col
        // forceLayout() exists from Qt 6.5. A Timer owned by this column does the deferred call: Qt.callLater(col.relayout) kept a
        // reference to the column that could fire after the page was destroyed (a window resized while a test or a page was torn down),
        // and on Qt 6.4 it logged "first argument not a function" and was the likely cause of the sporadic crashes seen in CI.
        readonly property bool canRelayout: typeof col.forceLayout === "function"
        Timer { id: relayoutTimer; interval: 0; onTriggered: if (col.canRelayout) col.forceLayout() }
        function relayout() { if (canRelayout) relayoutTimer.restart() }
        onWidthChanged: relayout()
        Connections { target: Theme; function onCompactChanged() { col.relayout() } }
        width: settingsFlick.width - 2 * Theme.pad
        x: Theme.pad; y: 28
        spacing: 18

        RowLayout {   // phones: settings is a page under profile
            visible: Theme.compact
            AbstractButton {
                objectName: "settingsBack"
                implicitHeight: 44
                onClicked: root.back()
                Accessible.name: "back to profile"
                background: Item {}
                contentItem: Label { text: "‹  profile"; color: Theme.accent; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: 18 } }
            }
        }
        Label { visible: Theme.compact; text: "settings"; color: Theme.strong; font { family: Theme.font; pixelSize: 46; weight: Font.Light } }
        SRow {   // phones and tablets: how you move around (the bottom bar or the side drawer)
            visible: Window.window !== null && Window.window.mobileNav === true
            Label { text: "navigation"; color: Theme.text; font { family: Theme.font; pixelSize: 20 } }
            Label { text: "choose how you move around"; color: Theme.muted; font { family: Theme.font; pixelSize: 14 } Layout.topMargin: -6 }
            Choice {
                objectName: "navStyleChoice"
                options: [["bar", "bottom bar"], ["drawer", "side drawer"]]
                value: hop.navStyle
                onPicked: function (v) { hop.navStyle = v }
            }
        }
        SRow {   // phones: how videos open (the rotate button in the player turns one video either way)
            visible: Theme.compact
            Label { text: "video player"; color: Theme.text; font { family: Theme.font; pixelSize: 20 } }
            Label { text: "orientation: how videos open"; color: Theme.muted; font { family: Theme.font; pixelSize: 14 } Layout.topMargin: -6 }
            Choice {
                objectName: "videoOrientationChoice"
                options: [["portrait", "portrait"], ["auto", "auto"], ["landscape", "landscape"]]
                value: hop.videoOrientation
                onPicked: function (v) { hop.videoOrientation = v }
            }
        }
        SRow {
            visible: Window.window !== null && Window.window.mobileNav === true
            Label { text: "on tablets"; color: Theme.text; font { family: Theme.font; pixelSize: 20 } }
            Label { text: "screens wider than 600 dp show a side rail or a permanent drawer, whichever you pick above"
                    color: Theme.muted; font { family: Theme.font; pixelSize: 14 }
                    wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.topMargin: -6 }
        }

        // ---- profile ------------------------------------------------------------
        Label { text: hop.guest ? "guest mode" : "profile"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } }
        Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
            visible: hop.guest
            text: "guest mode keeps no history and saves nothing. switch profile to create your own."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
        }
        GridLayout {   // phones: the picture sits above the name
            visible: !hop.guest
            Layout.fillWidth: true
            columns: Theme.compact ? 1 : 2
            columnSpacing: 24; rowSpacing: 12
            AbstractButton {
                id: avatarBtn
                hoverEnabled: true
                onClicked: avatarDialog.open()
                Accessible.name: "change profile picture"
                contentItem: ProfileAvatar { profile: hop.profile; size: Theme.compact ? 80 : 112; border { width: avatarBtn.hovered ? 3 : 0; color: Theme.strong } }
                background: Item { }
                ToolTip.visible: hovered; ToolTip.delay: 500; ToolTip.text: "change picture"
            }
            ColumnLayout {
                spacing: 12
                Layout.fillWidth: true
                RowLayout {
                    spacing: 12
                    Layout.fillWidth: true
                    TextField {
                        id: nameEdit
                        Layout.fillWidth: true; Layout.maximumWidth: 300; Layout.minimumWidth: 0
                        text: hop.profile.name || ""
                        maximumLength: 40
                        color: Theme.text
                        font { family: Theme.font; pixelSize: Theme.fs(20) }
                        implicitWidth: Theme.compact ? 120 : 300
                        Accessible.name: "profile name"
                        background: Rectangle { implicitHeight: 46; color: Theme.panel; border { width: nameEdit.activeFocus ? 2 : 1; color: nameEdit.activeFocus ? Theme.accent : Theme.line } }
                        onAccepted: root.profileMsg = hop.renameProfile(text)
                        EditMenu {}
                    }
                    PlainButton { text: "rename"; enabled: nameEdit.text.trim() !== "" && nameEdit.text !== hop.profile.name; onClicked: root.profileMsg = hop.renameProfile(nameEdit.text) }
                }
                Flow {
                    spacing: 10
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 100
                    Repeater {
                        model: hop.accents
                        delegate: AbstractButton {
                            required property string modelData
                            width: 32; height: 32
                            onClicked: root.profileMsg = hop.setProfileAccent(modelData)
                            Accessible.name: "colour " + modelData
                            background: Rectangle { color: modelData; border { width: Theme.accent === modelData ? 3 : 0; color: Theme.strong } }
                        }
                    }
                    Item { width: 14; height: 1 }
                    PlainButton { visible: !!hop.profile.avatar; text: "remove picture"; onClicked: root.profileMsg = hop.setProfileAvatar("") }
                }
            }
        }

        // PIN
        Item {
            visible: !hop.guest
            Layout.fillWidth: true; Layout.minimumWidth: 0
            implicitWidth: 100; implicitHeight: pinCol.implicitHeight
        ColumnLayout {
            id: pinCol
            width: parent.width
            spacing: 10
            Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                text: hop.profile.hasPin ? "this profile is locked with a PIN." : "no PIN. anyone using this computer account can open this profile."
                color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(16) }
            }
            GridLayout {
                columns: Theme.compact ? 1 : 4
                columnSpacing: 12; rowSpacing: 10
                Layout.fillWidth: true
                PinField { id: curPin; visible: !!hop.profile.hasPin; hint: "current PIN" }
                PinField { id: newPin; hint: hop.profile.hasPin ? "new PIN" : "new PIN (4–8 digits)" }
                PinField { id: newPin2; hint: "repeat PIN" }
                PlainButton {
                    text: hop.profile.hasPin ? "change PIN" : "set PIN"
                    enabled: newPin.text.length >= 4 && (!hop.profile.hasPin || curPin.text.length >= 4)
                    onClicked: {
                        if (newPin.text !== newPin2.text) { root.profileMsg = "the two PINs don't match"; return }
                        root.profileMsg = hop.setProfilePin(curPin.text, newPin.text)
                        if (root.profileMsg === "") { root.profileMsg = "PIN saved"; curPin.text = newPin.text = newPin2.text = "" }
                    }
                }
                PlainButton {
                    visible: !!hop.profile.hasPin
                    text: "remove PIN"
                    enabled: curPin.text.length >= 4
                    onClicked: {
                        root.profileMsg = hop.setProfilePin(curPin.text, "")
                        if (root.profileMsg === "") { root.profileMsg = "PIN removed"; curPin.text = "" }
                    }
                }
            }
            Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                text: "a PIN is a privacy curtain, not a lock: anyone who can use this computer account can still read hop-tunes files."
                color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
        }
        }
        Label { visible: root.profileMsg !== ""; text: root.profileMsg; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) } }

        // ---- keep your profile: export a copy, or eject it from this device -------------
        ColumnLayout {
            visible: !hop.guest
            Layout.fillWidth: true; Layout.minimumWidth: 0
            Layout.topMargin: 24
            spacing: 10
            Label { text: "take your profile with you"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } }
            Label {
                text: "a profile file holds your name, colour, picture, settings, playlists, hearts, history, pins and resume points. not your music, not your PIN. import it on any device, in any version, from the profile picker."
                color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Flow {
                Layout.fillWidth: true; spacing: 12
                visible: root.keepMode === ""
                PlainButton { objectName: "exportProfile"; text: "save a copy…"; onClicked: { root.keepMode = "export"; root.keepResult = null; keepDialog.open() } }
                PlainButton { objectName: "ejectProfile"; text: "eject profile…"; danger: true; onClicked: { root.keepMode = "eject"; root.keepResult = null; root.haveFile = false; keepDialog.open() } }
            }
            Label {
                objectName: "keepFailed"
                visible: root.keepMode !== "" && !!root.keepResult && !root.keepResult.ok
                text: root.keepResult ? root.keepResult.error : ""
                color: Theme.danger; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            Label {
                objectName: "keepSaved"
                visible: root.keepMode !== "" && !!root.keepResult && root.keepResult.ok
                text: root.keepResult && root.keepResult.ok
                      ? "saved and checked: " + root.keepResult.where + " (" + Math.max(1, Math.round(root.keepResult.bytes / 1024)) + " KB). keep it somewhere safe."
                      : ""
                color: Theme.text; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            Label {
                visible: root.keepMode === "eject" && !!root.keepResult && root.keepResult.ok
                text: "ejecting removes \u201c" + (hop.profile.name || "") + "\u201d from this device: its settings, playlists and history. your music files are not touched."
                color: Theme.text2; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            PlainButton {
                objectName: "haveTheFile"
                visible: root.keepMode === "eject" && !!root.keepResult && root.keepResult.ok
                text: (root.haveFile ? "\u2611 " : "\u2610 ") + "I have the file and it is safe"
                onClicked: root.haveFile = !root.haveFile
            }
            Flow {
                Layout.fillWidth: true; spacing: 12
                visible: root.keepMode !== ""
                PlainButton {
                    objectName: "confirmEject"
                    visible: root.keepMode === "eject" && !!root.keepResult && root.keepResult.ok
                    enabled: root.haveFile
                    text: "eject"; danger: true
                    onClicked: { var m = hop.ejectProfile(root.haveFile); root.keepMode = ""; root.keepResult = null; root.profileMsg = m }
                }
                PlainButton { visible: root.keepMode === "eject" && (!root.keepResult || !root.keepResult.ok); text: "try again"; onClicked: keepDialog.open() }
                PlainButton { text: root.keepMode === "eject" ? "cancel, keep my profile" : "done"; onClicked: { root.keepMode = ""; root.keepResult = null; root.haveFile = false } }
            }
        }


        // ---- playback (spec §5) ------------------------------------------------------
        Label { text: "playback"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
        SRow {
            spacing: 16
            Label { text: "crossfade"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Slider {
                id: xfade
                objectName: "crossfadeSlider"
                from: 0; to: 12; stepSize: 1; snapMode: Slider.SnapAlways
                implicitWidth: 260
                value: hop.player.crossfadeMs / 1000
                onMoved: hop.player.crossfadeMs = Math.round(value) * 1000
                Accessible.name: "crossfade seconds"
                background: Rectangle {
                    x: xfade.leftPadding; y: xfade.topPadding + xfade.availableHeight / 2 - height / 2
                    width: xfade.availableWidth; height: 4; color: Theme.track
                    Rectangle { width: xfade.visualPosition * parent.width; height: parent.height; color: Theme.accent }
                }
                handle: Rectangle {
                    x: xfade.leftPadding + xfade.visualPosition * (xfade.availableWidth - width)
                    y: xfade.topPadding + xfade.availableHeight / 2 - height / 2
                    width: 16; height: 16; radius: 8; color: Theme.text
                }
            }
            Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                text: hop.player.crossfadeMs === 0 ? "off (gapless)" : Math.round(hop.player.crossfadeMs / 1000) + " s"
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) } Layout.preferredWidth: 110
            }
        }
        Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
            text: "songs from one album always play gapless, without a fade."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        SRow {
            spacing: 16
            Label { text: "even volume"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                enabled: hop.player.replayGainAvailable
                options: [[0, "off"], [1, "per song"], [2, "per album"]]
                value: hop.player.replayGainMode
                onPicked: function (v) { hop.player.replayGainMode = v }
            }
            Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: hop.player.replayGainMode !== 0
                text: "pre-amp " + (hop.player.replayGainPreamp > 0 ? "+" : "") + hop.player.replayGainPreamp.toFixed(0) + " dB"
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            PlainButton { visible: hop.player.replayGainMode !== 0; text: "−"; implicitWidth: 44; onClicked: hop.player.replayGainPreamp = hop.player.replayGainPreamp - 1 }
            PlainButton { visible: hop.player.replayGainMode !== 0; text: "+"; implicitWidth: 44; onClicked: hop.player.replayGainPreamp = hop.player.replayGainPreamp + 1 }
        }
        Label {
            text: hop.player.replayGainAvailable
                  ? "uses the ReplayGain tags in your files so songs play at a similar loudness. \u201cper album\u201d keeps an album's own quiet and loud parts. takes effect from the next song."
                  : "even volume needs GStreamer's replaygain plugin (gst-plugins-good)."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 760
        }

        // ---- appearance (spec §4.5) ---------------------------------------------------
        Label { text: "appearance"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
        SRow {
            spacing: 16
            Label { text: "theme"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "themeChoice"
                options: hop.systemThemeAvailable ? [["dark", "dark"], ["light", "light"], ["system", "match system"]] : [["dark", "dark"], ["light", "light"]]
                value: hop.theme
                onPicked: function (v) { hop.theme = v }
            }
        }
        SRow {   // the sound tap behind the visualizer and the games can be switched off: music never depends on it
            objectName: "visualizerGamesRow"
            visible: hop.player.analysisAvailable
            spacing: 16
            Label { text: "visualizer & games"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Label { visible: Theme.compact || hop.analysisSafeMode; Layout.fillWidth: true; wrapMode: Text.WordWrap; Layout.topMargin: Theme.compact ? -6 : 0
                    text: hop.analysisSafeMode ? "switched off: the app stopped unexpectedly while it was on. turn it back on if you want to try again."
                                               : "listens to the song for the visualizer and the games. if you ever have a playback problem, switch it off."
                    color: hop.analysisSafeMode ? Theme.danger : Theme.muted; font { family: Theme.font; pixelSize: 14 } }
            Choice {
                objectName: "visualizerGamesChoice"
                options: [["vgOn", "on"], ["vgOff", "off"]]
                value: hop.gameSettings.visualizerGames && !hop.analysisSafeMode ? "vgOn" : "vgOff"
                onPicked: function (v) { hop.setGameSetting("visualizerGames", v === "vgOn") }
            }
        }
        SRow {   // a game controller: starting a song opens Now playing
            objectName: "autoNowPlayingRow"
            spacing: 16
            Label { text: "controller"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Label { visible: Theme.compact; text: "when a game controller is connected, starting a song opens Now playing"; color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true
                    font { family: Theme.font; pixelSize: 14 } Layout.topMargin: -6 }
            Choice {
                objectName: "autoNowPlayingChoice"
                options: [["controllerOpen", "open Now playing"], ["controllerStay", "stay where I am"]]
                value: hop.gameSettings.autoNowPlaying ? "controllerOpen" : "controllerStay"
                onPicked: function (v) { hop.setGameSetting("autoNowPlaying", v === "controllerOpen") }
            }
        }
        SRow {
            spacing: 16
            Label { text: "motion"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                options: [[false, "animate"], [true, "reduce motion"]]
                value: hop.reduceMotion
                onPicked: function (v) { hop.reduceMotion = v }
            }
        }
        LookSettings { Layout.fillWidth: true }
        Label {
            visible: hop.guest
            text: "guest mode does not keep these settings."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }

        // ---- video settings ----------------------------------------------------------
        Label { text: "video settings"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
        SRow {
            spacing: 16
            Label { text: "viewing style"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "videoStyleChoice"
                options: [["window", "window"], ["theater", "theater"], ["fullscreen", "fullscreen"]]
                value: hop.videoViewStyle
                onPicked: function (v) { hop.videoViewStyle = v }
            }
        }
        Label {
            text: hop.videoViewStyle === "window" ? "the video sits beside a list of your other videos, with the movie's details underneath."
                : hop.videoViewStyle === "theater" ? "a wide video across the window, with the details and your other videos underneath."
                : "the video fills the whole screen."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
        }
        SRow {
            spacing: 16
            Layout.topMargin: 8
            Label { text: "livestream chat"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "videoChatChoice"
                options: [[false, "off"], [true, "on"]]
                value: hop.videoChat
                onPicked: function (v) { hop.videoChat = v }
            }
        }
        RowLayout {
            visible: hop.videoChat
            spacing: 16
            Label { text: "chat look"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "videoChatLookChoice"
                options: [["clean", "clean"], ["lively", "lively"]]
                value: hop.videoChatLook
                onPicked: function (v) { hop.videoChatLook = v }
            }
        }
        Label {
            text: "a pretend live chat beside the video, as if you were watching a stream. nothing is streamed and nobody in it is real: the chatters are generated on your computer, react to the details you filled in on the movie's page, and answer when you type. clean is plain and tidy; lively adds colours, badges and emote chips."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
        }
        SRow {
            spacing: 16
            Layout.topMargin: 8
            Label { text: "comments"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "videoCommentsChoice"
                options: [["off", "off"], ["mine", "only mine"], ["populated", "populated"]]
                value: hop.videoComments
                onPicked: function (v) { hop.videoComments = v }
            }
        }
        Label {
            text: "a comments section under the video (window and theater only). off hides it completely. only mine is a box where you can write comments, as many as you like, and nobody ever answers. populated adds made-up commenters and replies, who also answer what you write after a little while. nobody is real; only your own comments are saved."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
        }
        Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
            text: "while watching: t switches to theater, f to fullscreen, c shows or hides the chat, esc steps back."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }

        // ---- apps settings -----------------------------------------------------------
        Label { text: "apps settings"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
        SRow {
            objectName: "appsRow"
            spacing: 16
            Label { text: "apps"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "appsEnabledChoice"
                options: [["appsOff", "off"], ["appsOn", "show the apps tab"]]
                value: hop.appsEnabled ? "appsOn" : "appsOff"
                onPicked: function (v) { hop.appsEnabled = v === "appsOn" }
            }
        }
        SRow {   // the little description that pops up on an app's tile
            objectName: "appHintsRow"
            visible: hop.appsEnabled
            spacing: 16
            Label { text: "descriptions"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "appHintsChoice"
                options: [["hintsOn", "show"], ["hintsOff", "hide"]]
                value: hop.appHints ? "hintsOn" : "hintsOff"
                onPicked: function (v) { hop.appHints = v === "hintsOn" }
            }
        }
        Label {
            visible: hop.appsEnabled
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "the short line that pops up when you hover over (or hold your finger on) an app's tile, like what kick is and that it uses the internet. hide it once you know your way around."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "apps are small programs that are part of hop-tunes and open inside its window. they are off until you switch them on here, so a fresh hop-tunes shows every other tab and stays exactly as quiet as before. an app that needs the internet says so and asks you first."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }

        SRow {   // apps that use the internet: each one asks, and can be switched off here
            objectName: "kickNetRow"
            visible: hop.netAppsBuilt && hop.appsEnabled
            spacing: 16
            Label { text: "kick"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "kickNetChoice"
                options: [["kickNetOff", "not allowed to use the internet"], ["kickNetOn", "allowed"]]
                value: hop.netAllowedApps.indexOf("kick") >= 0 ? "kickNetOn" : "kickNetOff"
                onPicked: function (v) { hop.setAppNetAllowed("kick", v === "kickNetOn") }
            }
        }
        Label {
            visible: hop.netAppsBuilt && hop.appsEnabled
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "kick contacts kick.com, web.kick.com, images.kick.com, stream.kick.com, files.kick.com, clips.kick.com and live-video.net, only while the kick app is open. your follow and block lists stay on this computer (in this profile) and are never sent anywhere."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        SRow {   // apps that use the internet: each one asks, and can be switched off here
            objectName: "deviantArtNetRow"
            visible: hop.netAppsBuilt && hop.appsEnabled
            spacing: 16
            Label { text: "deviantart"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "deviantArtNetChoice"
                options: [["daNetOff", "not allowed to use the internet"], ["daNetOn", "allowed"]]
                value: hop.netAllowedApps.indexOf("deviantart") >= 0 ? "daNetOn" : "daNetOff"
                onPicked: function (v) { hop.setAppNetAllowed("deviantart", v === "daNetOn") }
            }
        }
        Label {
            visible: hop.netAppsBuilt && hop.appsEnabled
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "deviantart contacts backend.deviantart.com and the artwork picture host (wixmp.com), only while the deviantart app is open. your blocked artists and words and favourites stay on this computer (in this profile) and are never sent anywhere."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        SRow {
            objectName: "archiveNetRow"
            visible: hop.netAppsBuilt && hop.appsEnabled
            spacing: 16
            Label { text: "internet archive"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "archiveNetChoice"
                options: [["iaNetOff", "not allowed to use the internet"], ["iaNetOn", "allowed"]]
                value: hop.netAllowedApps.indexOf("archive") >= 0 ? "iaNetOn" : "iaNetOff"
                onPicked: function (v) { hop.setAppNetAllowed("archive", v === "iaNetOn") }
            }
        }
        Label {
            visible: hop.netAppsBuilt && hop.appsEnabled
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "the internet archive app contacts archive.org and its file servers (like ia800000.us.archive.org), only while it is open. music and films are streamed and books are read from memory: nothing is saved. your favourites stay on this computer (in this profile) and are never sent anywhere."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        SRow {   // phones: ask before opening a stream that was tapped
            objectName: "kickAskRow"
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.kick && Theme.compact
            spacing: 16
            Label { text: "opening a stream"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "kickAskChoice"
                options: [["kickAskYes", "ask first"], ["kickAskNo", "open right away"]]
                value: hop.kick && hop.kick.askBeforeOpening ? "kickAskYes" : "kickAskNo"
                onPicked: function (v) { hop.kick.askBeforeOpening = (v === "kickAskYes") }
            }
        }
        Label {
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.kick && Theme.compact
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "on a phone, tapping a stream in the kick app asks \u201cwatch this stream?\u201d first, so a slip of the finger while you scroll does not open one."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        SRow {   // the live panel on a game's page: never plays by itself unless this is on
            objectName: "kickGameAutoplayRow"
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.kick
            spacing: 16
            Label { text: "games page"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "kickGameAutoplayChoice"
                options: [["kickGameAutoplayOff", "play when I press play"], ["kickGameAutoplayOn", "autoplay"]]
                value: hop.kick && hop.kick.gameAutoplay ? "kickGameAutoplayOn" : "kickGameAutoplayOff"
                onPicked: function (v) { hop.kick.gameAutoplay = (v === "kickGameAutoplayOn") }
            }
        }
        Label {
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.kick
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "a game\u2019s page shows who is live on kick playing that game. it only starts the stream when you press play. autoplay starts the one on show by itself (and the next one when you step to it)."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        SRow {   // only English streams, always (also on the streams page)
            objectName: "kickEnglishRow"
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.kick
            spacing: 16
            Label { text: "kick language"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "kickEnglishChoice"
                options: [["kickEngAll", "all languages"], ["kickEngOnly", "english only"]]
                value: hop.kick && hop.kick.englishOnly ? "kickEngOnly" : "kickEngAll"
                onPicked: function (v) { hop.kick.englishOnly = (v === "kickEngOnly") }
            }
        }
        Label {
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.kick
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "english only keeps the streams list to English streams, whatever else you choose there. it is saved in this profile. searching for a streamer by name, your follow list and your playlists are your own choices and are not filtered."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        ColumnLayout {   // the category chips under kick's search box: yours, or kick's popular ones
            objectName: "kickCategoriesBox"
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.kick
            Layout.fillWidth: true; Layout.maximumWidth: 640; spacing: 6
            RowLayout {
                spacing: 12
                Label { text: "kick categories"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                Label { objectName: "kickCategoriesSummary"; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                        text: hop.kick && hop.kick.categoriesCustom ? (hop.kick.chips.length === 0 ? "your own list: empty" : "your own list: " + hop.kick.chips.length + " categories") : "kick\u2019s popular ones" }
            }
            Repeater {
                model: hop.kick && hop.kick.categoriesCustom ? hop.kick.chips : []
                delegate: RowLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true; spacing: 6
                    Label { text: modelData.name.toLowerCase(); color: Theme.text; Layout.fillWidth: true; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                    Button { objectName: "kickCatSettingsUp_" + modelData.id; text: "up"; enabled: index > 0; onClicked: hop.kick.movePinnedCategory(modelData.id, -1) }
                    Button { objectName: "kickCatSettingsDown_" + modelData.id; text: "down"; enabled: index < hop.kick.chips.length - 1; onClicked: hop.kick.movePinnedCategory(modelData.id, 1) }
                    Button { objectName: "kickCatSettingsRemove_" + modelData.id; text: "remove"; onClicked: hop.kick.unpinCategory(modelData.id) }
                }
            }
            Button { objectName: "kickCatSettingsReset"; visible: hop.kick && hop.kick.categoriesCustom; text: "back to kick\u2019s popular ones"; onClicked: hop.kick.resetCategories() }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                text: "these are the chips under the search box in the kick app (not a fan of one of kick\u2019s popular ones? swap it). to add a category, open the kick app and press edit at the end of the chips: finding categories needs the internet, so it only works inside the app. kept in this profile."
            }
        }
        ColumnLayout {   // the kick lists
            objectName: "kickListsBox"
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.kick && (hop.kick.blocked.length > 0 || hop.kick.following.length > 0)
            Layout.fillWidth: true; Layout.maximumWidth: 640; spacing: 6
            Label { visible: hop.kick && hop.kick.following.length > 0; text: "kick: following " + (hop.kick ? hop.kick.following.length : 0) + " channels"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } }
            Label { visible: hop.kick && hop.kick.blocked.length > 0; text: "kick: blocked streamers"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } Layout.topMargin: 6 }
            Repeater {
                model: hop.kick ? hop.kick.blocked : []
                delegate: RowLayout {
                    required property string modelData
                    Layout.fillWidth: true
                    Label { text: modelData; color: Theme.text; Layout.fillWidth: true; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                    Button { objectName: "kickUnblock_" + modelData; text: "unblock"; onClicked: hop.kick.unblock(modelData) }
                }
            }
            RowLayout {
                spacing: 10
                Button { objectName: "kickClearBlocked"; visible: hop.kick && hop.kick.blocked.length > 0; text: "unblock everyone"; onClicked: hop.kick.clearBlocked() }
            }
        }

        ColumnLayout {   // offline kick: the room set aside for downloads and recordings (same idea as a posting limit: you choose it, any time)
            id: offlineBox
            objectName: "offlineBox"
            visible: hop.netAppsBuilt && hop.appsEnabled && hop.offline
            Layout.fillWidth: true; Layout.maximumWidth: 640; spacing: 8
            property string moveMsg: ""
            Label { text: "kick offline storage"; color: Theme.text; Layout.topMargin: 8; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } }
            Label {
                objectName: "offlineSummary"
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: hop.offline && !hop.offline.available ? Theme.danger : Theme.text2
                text: hop.offline ? hop.offline.summary : ""
                font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Rectangle {   // the meter
                objectName: "offlineMeter"
                Layout.fillWidth: true; height: 8; color: Theme.line; radius: 4
                Rectangle { width: Math.max(hop.offline && hop.offline.usedBytes > 0 ? 4 : 0, parent.width * (hop.offline ? hop.offline.fraction : 0)); height: parent.height; radius: 4
                            color: hop.offline && hop.offline.nearLimit ? Theme.danger : Theme.accent }
            }
            Label { text: "set aside up to:"; color: Theme.muted; Layout.topMargin: 6; font { family: Theme.font; pixelSize: Theme.fs(14) } }
            RowLayout {
                spacing: 10; Layout.fillWidth: true
                TextField {
                    id: limitEdit
                    objectName: "offlineLimitEdit"
                    Layout.preferredWidth: 110; implicitHeight: 42; selectByMouse: true
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    validator: DoubleValidator { bottom: 0; decimals: 2; notation: DoubleValidator.StandardNotation }
                    property bool useGB: hop.offline ? hop.offline.limitMB >= 1024 && hop.offline.limitMB % 1024 === 0 : true
                    text: hop.offline ? String(useGB ? hop.offline.limitMB / 1024 : hop.offline.limitMB) : ""
                    color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) }
                    Accessible.name: "offline storage limit"
                    background: Rectangle { color: Theme.panel; border { width: limitEdit.activeFocus ? 2 : 1; color: limitEdit.activeFocus ? Theme.accent : Theme.line } }
                    onAccepted: offlineBox.applyLimit()
                    EditMenu {}
                }
                Choice {
                    id: unitChoice
                    objectName: "offlineUnit"
                    options: [["offlineMB", "MB"], ["offlineGB", "GB"]]
                    value: limitEdit.useGB ? "offlineGB" : "offlineMB"
                    onPicked: function (v) { limitEdit.useGB = (v === "offlineGB") }
                }
                PlainButton { objectName: "offlineSetLimit"; text: "set limit"; implicitHeight: 42; onClicked: offlineBox.applyLimit() }
            }
            function applyLimit() {
                const n = Number(limitEdit.text.replace(",", "."))
                if (!(n > 0) || !hop.offline.setLimitMB(n * (limitEdit.useGB ? 1024 : 1))) offlineBox.moveMsg = "the smallest limit is 50 MB."
                else offlineBox.moveMsg = ""
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                text: "downloads and recordings in the kick app are kept in their own folder inside hop-tunes (not as loose video files). nothing is ever deleted to make room: at the limit, or when the drive is nearly full, new downloads pause and you decide. you can change the limit any time."
            }
            Label { text: "where it is kept:"; color: Theme.muted; Layout.topMargin: 6; font { family: Theme.font; pixelSize: Theme.fs(14) } }
            Label {
                objectName: "offlineWhere"
                Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                text: hop.offline ? (hop.offline.location === "" ? "hop-tunes' own folder (" + hop.offline.folder + ")" : hop.offline.folder) : ""
            }
            RowLayout {
                spacing: 10
                PlainButton { objectName: "offlineChoose"; text: "choose a drive or folder"; implicitHeight: 42; onClicked: offlineFolder.open() }
                PlainButton { objectName: "offlineDefault"; visible: hop.offline && hop.offline.location !== ""; text: "back to the default"; implicitHeight: 42
                              onClicked: offlineBox.moveMsg = hop.offline.moveToLocation("") }
            }
            Label { objectName: "offlineMessage"; visible: offlineBox.moveMsg !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.danger; text: offlineBox.moveMsg
                    font { family: Theme.font; pixelSize: Theme.fs(14) } }
            FolderPick {
                id: offlineFolder
                title: "choose where offline kick is kept"
                onAccepted: offlineBox.moveMsg = hop.offlineMoveTo(selectedFolder)
            }
            Component.onCompleted: if (hop.offline) hop.offline.refresh()
        }

        // ---- voice commands ----------------------------------------------------------------------
        Label { id: voiceHeader; objectName: "voiceSettingsHeader"; visible: !Theme.compact; text: "voice commands"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
        SRow {
            objectName: "voiceRow"
            visible: !Theme.compact
            spacing: 16
            Label { text: "voice"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "voiceEnabledChoice"
                options: [["voiceOff", "off"], ["voiceOn", "on"]]
                value: hop.voiceEnabled ? "voiceOn" : "voiceOff"
                onPicked: function (v) { hop.voiceEnabled = v === "voiceOn" }
            }
        }
        Label {
            visible: !Theme.compact
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "say the wake word, then what you want: \"computer, take me to the movies\". it is off until you switch it on, and it never uses the internet and never records or keeps anything. the microphone is open only while this is on, a red \"listening\" tag is shown the whole time (click it to mute), and what you say is turned into words in memory and thrown away."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }
        ColumnLayout {
            objectName: "voiceBox"
            visible: !Theme.compact && hop.voiceEnabled
            Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            spacing: 10
            RowLayout {
                spacing: 12
                Label { text: "microphone"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } Layout.preferredWidth: 140 }
                Label { objectName: "voiceStatusText"; Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: hop.voiceStatus === "listening" ? "listening" : hop.voiceStatus === "muted" ? "muted" : "not listening: " + hop.voiceStatus
                        color: hop.voiceStatus === "listening" ? Theme.text2 : Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                PlainButton { objectName: "voiceMuteButton"; text: hop.voiceMuted ? "listen again" : "mute"; implicitHeight: 36; onClicked: hop.voiceMuted = !hop.voiceMuted }
            }
            Rectangle {   // the level meter
                objectName: "voiceMeter"
                visible: hop.voiceListening
                Layout.fillWidth: true; Layout.preferredHeight: 6; radius: 3; color: Theme.panel
                Rectangle { width: parent.width * hop.voiceLevel; height: parent.height; radius: 3; color: Theme.accent }
            }
            Label {   // the microphone is open but nothing arrives: say so, and what to do about it
                objectName: "voiceNoSoundWarning"
                visible: hop.voiceListening && hop.voiceNoSound
                wrapMode: Text.WordWrap; Layout.fillWidth: true
                text: "the microphone is open, but no sound is reaching Hop-tunes from it. pick another microphone below, check the input device in your system's sound settings, and make sure Hop-tunes is allowed to use the microphone."
                color: "#ffb347"; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Label {   // the last words the speech engine heard (kept in memory only): shows whether it hears at all, and what
                objectName: "voiceHeardText"
                visible: hop.voiceListening
                wrapMode: Text.WordWrap; Layout.fillWidth: true
                text: hop.voiceHeard === "" ? "nothing heard yet: say \"" + hop.voiceWake + ", pause\"" : "last heard: \u201c" + hop.voiceHeard + "\u201d"
                color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            ColumnLayout {   // which microphone
                objectName: "voiceDeviceBox"
                Layout.fillWidth: true; spacing: 6
                Component.onCompleted: hop.refreshVoiceDevices()
                onVisibleChanged: if (visible) hop.refreshVoiceDevices()
                Label { text: "microphone to use"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                Flow {
                    Layout.fillWidth: true; spacing: 8
                    PlainButton { objectName: "voiceDevice_default"; text: (hop.voiceDevice === "" ? "\u25cf " : "") + "the system's choice"; onClicked: hop.voiceDevice = "" }
                    Repeater {
                        model: hop.voiceDevices
                        PlainButton { objectName: "voiceDevice_" + index; required property var modelData; required property int index
                                      text: (hop.voiceDevice === modelData.id ? "\u25cf " : "") + modelData.name; onClicked: hop.voiceDevice = modelData.id }
                    }
                }
                Label { visible: hop.voiceDevices.length === 0; text: "no microphones were listed: the system's choice is used"; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) } }
            }
            RowLayout {
                spacing: 12
                Label { text: "wake word"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } Layout.preferredWidth: 140 }
                TextField {
                    objectName: "voiceWakeField"
                    Layout.preferredWidth: 220
                    text: hop.voiceWake
                    maximumLength: 24
                    color: Theme.text; selectByMouse: true
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                    onEditingFinished: { const why = hop.voiceWakeProblem(text); wakeClash.text = why; if (why === "") hop.voiceWake = text; else text = hop.voiceWake }
                    background: Rectangle { color: "transparent"; radius: 3; border { width: 1; color: parent.activeFocus ? Theme.accent : Theme.borderSoft } }
                    EditMenu {}
                }
            }
            Label {
                id: wakeClash
                objectName: "voiceWakeClash"
                visible: text !== ""
                wrapMode: Text.WordWrap; Layout.fillWidth: true
                color: "#ff9a9a"; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
            Label {
                objectName: "voiceWakeWarning"
                visible: !hop.voiceWakeKnown
                wrapMode: Text.WordWrap; Layout.fillWidth: true
                text: "the speech model does not know the word \"" + hop.voiceWake + "\", so it can not be heard. pick a plain english word (like computer), or use the \"try it\" box."
                color: "#ffb347"; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            RowLayout {
                spacing: 12
                Label { text: "try it"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } Layout.preferredWidth: 140 }
                TextField {
                    objectName: "voiceTryField"
                    Layout.fillWidth: true
                    placeholderText: hop.voiceWake + ", take me to the movies"
                    color: Theme.text; selectByMouse: true
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                    onAccepted: { hop.voiceSay(text, true); text = "" }
                    background: Rectangle { color: "transparent"; radius: 3; border { width: 1; color: parent.activeFocus ? Theme.accent : Theme.borderSoft } }
                    EditMenu {}
                }
            }
            Label {
                objectName: "voiceHelp"
                wrapMode: Text.WordWrap; Layout.fillWidth: true
                text: "you can say:\n" + hop.voiceExamples.join("\n")
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            // every command there is, grouped by what it does; the find box narrows the list as you type
            PlainButton {
                objectName: "voiceAllCommandsButton"
                text: voiceAll.visible ? "hide the list of every command" : "show every command she understands"
                implicitHeight: 36
                onClicked: voiceAll.visible = !voiceAll.visible
            }
            ColumnLayout {
                id: voiceAll
                objectName: "voiceAllCommands"
                visible: false
                Layout.fillWidth: true
                spacing: 6
                property string needle: ""
                property bool allOpen: false      // "expand all" / "collapse all" (a group's own arrow still works after)
                property int bump: 0              // changes whenever one of those two buttons is pressed, so every group follows it
                RowLayout {
                    spacing: 8
                    PlainButton { objectName: "voiceExpandAll"; text: "expand all"; implicitHeight: 32; onClicked: { voiceAll.allOpen = true; voiceAll.bump++ } }
                    PlainButton { objectName: "voiceCollapseAll"; text: "collapse all"; implicitHeight: 32; onClicked: { voiceAll.allOpen = false; voiceAll.bump++ } }
                }
                TextField {
                    objectName: "voiceFindField"
                    Layout.fillWidth: true; Layout.maximumWidth: 420
                    placeholderText: "find a command (for example: page, game, volume)"
                    color: Theme.text; selectionColor: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(15) }
                    onTextChanged: voiceAll.needle = text.trim().toLowerCase()
                    background: Rectangle { color: "transparent"; radius: 3; border { width: 1; color: parent.activeFocus ? Theme.accent : Theme.borderSoft } }
                    EditMenu {}
                }
                Repeater {
                    model: hop.voiceCatalog
                    ColumnLayout {
                        id: grp
                        required property var modelData
                        required property int index
                        objectName: "voiceGroup_" + index
                        readonly property var shown: modelData.items.filter(function (i) {
                            return voiceAll.needle === "" || (i.say + " " + i.does + " " + modelData.title).toLowerCase().indexOf(voiceAll.needle) >= 0 })
                        visible: shown.length > 0
                        Layout.fillWidth: true; spacing: 2
                        property bool open: false
                        readonly property bool showing: open || voiceAll.needle !== ""      // a search opens whatever matches
                        Connections { target: voiceAll; function onBumpChanged() { grp.open = voiceAll.allOpen } }
                        AbstractButton {
                            id: grpHead
                            objectName: "voiceGroupHead_" + grp.index
                            Layout.fillWidth: true; Layout.topMargin: 6; implicitHeight: 34
                            onClicked: grp.open = !grp.open
                            Accessible.name: (grp.showing ? "collapse " : "expand ") + grp.modelData.title; Accessible.role: Accessible.Button
                            background: Rectangle { radius: 6; color: grpHead.hovered ? Theme.hover : "transparent" }
                            contentItem: Row {
                                spacing: 8
                                Label { text: grp.showing ? "\u25be" : "\u25b8"; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                                Label { text: grp.modelData.title; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                                Label { text: "(" + grp.shown.length + ")"; color: Theme.dim; anchors.verticalCenter: parent.verticalCenter; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                            }
                        }
                        Repeater {
                            model: grp.showing ? grp.shown : []
                            ColumnLayout {
                                id: row
                                required property var modelData
                                Layout.fillWidth: true; spacing: 0
                                Label { text: "\u201c" + (row.modelData.example !== "" ? row.modelData.example : hop.voiceWake) + "\u201d"; color: Theme.text2; wrapMode: Text.WordWrap; Layout.fillWidth: true; textFormat: Text.PlainText
                                        font { family: Theme.font; pixelSize: Theme.fs(14) } }
                                Label { text: (row.modelData.example !== "" && row.modelData.say !== row.modelData.example.replace(/^[^,]*, /, "") ? "any: " + row.modelData.say + "  \u00b7  " : "") + row.modelData.does
                                        color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; textFormat: Text.PlainText; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                            }
                        }
                        // the person's own wording for this group: what she should take a misheard word or phrase to mean (kept in this profile only)
                        ColumnLayout {
                            id: mine
                            visible: grp.showing
                            Layout.fillWidth: true; Layout.topMargin: 6; spacing: 4
                            readonly property var list: { const out = []; const all = hop.voiceAliases; for (let i = 0; i < all.length; ++i) if (all[i].group === grp.modelData.title) out.push({ from: all[i].from, to: all[i].to, known: all[i].known, at: i }); return out }
                            Repeater {
                                model: mine.list
                                RowLayout {
                                    id: al
                                    required property var modelData
                                    required property int index
                                    Layout.fillWidth: true; spacing: 8
                                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; textFormat: Text.PlainText
                                            text: "yours: \u201c" + al.modelData.from + "\u201d means \u201c" + al.modelData.to + "\u201d" + (al.modelData.known ? "" : "  \u00b7  the speech model does not know these words, so she may not hear them")
                                            color: al.modelData.known ? Theme.text2 : Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                                    PlainButton { objectName: "voiceAliasRemove_" + grp.index + "_" + al.index; text: "remove"; implicitHeight: 28; onClicked: hop.removeVoiceAlias(al.modelData.at) }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 6
                                TextField {
                                    id: aliasFrom
                                    objectName: "voiceAliasFrom_" + grp.index
                                    Layout.fillWidth: true; Layout.maximumWidth: 220
                                    placeholderText: "she hears\u2026"
                                    color: Theme.text; selectionColor: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(14) }
                                    background: Rectangle { color: "transparent"; radius: 3; border { width: 1; color: parent.activeFocus ? Theme.accent : Theme.borderSoft } }
                                    EditMenu {}
                                }
                                Label { text: "means"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                                TextField {
                                    id: aliasTo
                                    objectName: "voiceAliasTo_" + grp.index
                                    Layout.fillWidth: true; Layout.maximumWidth: 260
                                    placeholderText: grp.modelData.items.length > 0 && grp.modelData.items[0].example !== "" ? grp.modelData.items[0].example.replace(/^[^,]*, /, "") : "take me to the movies"
                                    color: Theme.text; selectionColor: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(14) }
                                    background: Rectangle { color: "transparent"; radius: 3; border { width: 1; color: parent.activeFocus ? Theme.accent : Theme.borderSoft } }
                                    EditMenu {}
                                }
                                PlainButton {
                                    objectName: "voiceAliasAdd_" + grp.index
                                    text: "add"; implicitHeight: 32
                                    onClicked: { aliasError.text = hop.addVoiceAlias(aliasFrom.text, aliasTo.text, grp.modelData.title); if (aliasError.text === "") { aliasFrom.text = ""; aliasTo.text = "" } }
                                }
                                PlainButton {
                                    objectName: "voiceAliasLast_" + grp.index
                                    visible: hop.voiceHeard !== ""
                                    text: "use last heard"; implicitHeight: 32
                                    onClicked: aliasFrom.text = hop.voiceHeard.toLowerCase().replace(new RegExp("^(?:hey |ok |okay )?" + hop.voiceWake + ",? ?"), "")
                                }
                            }
                            Label { id: aliasError; objectName: "voiceAliasError_" + grp.index; visible: text !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; textFormat: Text.PlainText
                                    color: "#ff9a9a"; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        }
                    }
                }
            }
        }

        // ---- AI: Notesy, the offline chat friend ----------------------------------------------
        Label { id: aiHeader; objectName: "aiSettingsHeader"; visible: hop.netAppsBuilt; text: "AI"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
        SRow {
            objectName: "notesyRow"
            visible: hop.netAppsBuilt
            spacing: 16
            Label { text: "notesy"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
            Choice {
                objectName: "notesyEnabledChoice"
                options: [["notesyOff", "off"], ["notesyOn", "show the AI tab"]]
                value: hop.notesyEnabled ? "notesyOn" : "notesyOff"
                onPicked: function (v) { hop.notesyEnabled = v === "notesyOn" }
            }
        }
        Label {
            visible: hop.netAppsBuilt
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            text: "notesy is a cheerful chat friend who lives on your own computer. she is made by a model file on this device and an engine program that hop-tunes starts only while you talk to her. nothing you write is sent anywhere, and it is all off until you switch it on here."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }
        ColumnLayout {
            id: aiBox
            objectName: "aiBox"
            visible: hop.netAppsBuilt && hop.notesyEnabled && !!hop.notesy
            Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: 640
            spacing: 10
            SRow {
                objectName: "notesyChatRow"
                spacing: 16
                Label { text: "pretend chat"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                Choice {
                    objectName: "notesyChatChoice"
                    options: [["notesyChatOff", "scripted only"], ["notesyChatOn", "notesy joins in"]]
                    value: hop.notesyInChat ? "notesyChatOn" : "notesyChatOff"
                    onPicked: function (v) { hop.notesyInChat = v === "notesyChatOn" }
                }
            }
            SRow {
                objectName: "notesyRateRow"
                visible: hop.notesyInChat
                spacing: 16
                Label { text: "how often"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                Choice {
                    objectName: "notesyRateChoice"
                    options: [["rate0", "only when i talk to her"], ["rate1", "rarely"], ["rate2", "sometimes"], ["rate3", "chatty"], ["rate4", "very chatty"]]
                    value: "rate" + hop.notesyChatRate
                    onPicked: function (v) { hop.notesyChatRate = parseInt(v.slice(4)) }
                }
            }
            Label {
                visible: hop.notesyInChat
                wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                text: "the pretend chatters are never limited, but notesy uses your model (and your graphics card or processor) for every line, so she waits between lines: about a minute for rarely, 30 seconds for sometimes, 15 for chatty, 8 for very chatty. when you type to her she answers right away."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Label {
                wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                text: "when you type in a pretend live chat (beside a movie, a song or a stream), notesy can read what the pretend chatters and you say, and join in, marked AI, using only what the page says is on screen. the same switch lets her answer your offline replies on a game's page. it uses the model on this device, so the first answer waits for it to load."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }

            Label { text: "her engine"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } Layout.topMargin: 6 }
            Label {
                objectName: "aiEngineState"
                Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
                text: hop.notesy && hop.notesy.engine !== "" ? "found: " + hop.notesy.engine
                      : "not found yet. she needs llama.cpp\u2019s llama-server program: put it beside hop-tunes or on your PATH, or choose it here."
                color: hop.notesy && hop.notesy.engine !== "" ? Theme.text2 : Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Flow {
                Layout.fillWidth: true; spacing: 10
                PlainButton { objectName: "aiEngineChoose"; text: "choose the engine program\u2026"; onClicked: aiEngineDialog.open() }
                PlainButton { objectName: "aiEngineAuto"; visible: !!hop.notesy && hop.notesy.enginePath !== ""; text: "find it by itself"; onClicked: root.aiMsg = hop.notesy.setEnginePath("") }
            }

            Label { text: "her model"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } Layout.topMargin: 10 }
            Label {
                visible: !!hop.notesy && hop.notesy.models.length === 0
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "no model yet. download one below, or point her at a folder that already has .gguf models."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Repeater {
                model: hop.notesy ? hop.notesy.models : []
                delegate: Component {
                    Rectangle {
                        id: mrow
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        implicitHeight: mcol.implicitHeight + 16
                        color: Theme.panel
                        RowLayout {
                            id: mcol
                            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 8 }
                            spacing: 10
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 2
                                Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: mrow.modelData.file; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                                Label { text: mrow.modelData.sizeText + " \u00b7 " + (mrow.modelData.where === "dorms" ? "from desktop college dorms" : mrow.modelData.where === "mine" ? "downloaded by hop-tunes" : "from your folder"); color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(12) } }
                            }
                            PlainButton { objectName: "aiModelUse_" + mrow.index; text: mrow.modelData.chosen ? "in use" : "use this"; enabled: !mrow.modelData.chosen; implicitHeight: 36; onClicked: root.aiMsg = hop.notesy.chooseModel(mrow.modelData.path) }
                            PlainButton { objectName: "aiModelRemove_" + mrow.index; visible: mrow.modelData.where === "mine"; text: "remove"; danger: true; implicitHeight: 36; onClicked: root.aiMsg = hop.notesy.removeModel(mrow.modelData.path) }
                        }
                    }
                }
            }

            Label { text: "model folders"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } Layout.topMargin: 10 }
            Label {
                objectName: "aiDormsState"
                Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
                text: !!hop.notesy && hop.notesy.dormsFolder !== "" ? "desktop college dorms\u2019 models are used as they are: " + hop.notesy.dormsFolder + "\nnothing is downloaded twice."
                                                                  : "if you use desktop college dorms, its downloaded models show up here by themselves."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Repeater {
                model: hop.notesy ? hop.notesy.folders : []
                delegate: Component {
                    RowLayout {
                        id: frow
                        required property string modelData
                        required property int index
                        Layout.fillWidth: true; spacing: 10
                        Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: frow.modelData; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                        PlainButton { objectName: "aiFolderRemove_" + frow.index; text: "remove from the list"; implicitHeight: 36; onClicked: hop.notesy.removeFolder(frow.modelData) }
                    }
                }
            }
            PlainButton { objectName: "aiAddFolder"; text: "+ add a model folder"; onClicked: aiFolderPick.open() }

            Label { text: "download a model"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } Layout.topMargin: 10 }
            SRow {
                objectName: "aiNetRow"
                spacing: 16
                Label { text: "internet"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                Choice {
                    objectName: "aiNetChoice"
                    options: [["aiNetOff", "off"], ["aiNetOn", "allow model downloads"]]
                    value: hop.netAllowedApps.indexOf("ai") >= 0 ? "aiNetOn" : "aiNetOff"
                    onPicked: function (v) { hop.setAppNetAllowed("ai", v === "aiNetOn") }
                }
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "used only when you press download, only to huggingface.co or archive.org, and for nothing else. you can also download a model yourself and put it in a model folder."
                color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
            Repeater {
                model: hop.notesy ? hop.notesy.presets : []
                delegate: Component {
                    Rectangle {
                        id: prow
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: pcol.implicitHeight + 16
                        color: Theme.panel
                        RowLayout {
                            id: pcol
                            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 8 }
                            spacing: 10
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 2
                                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: prow.modelData.label + " \u00b7 " + prow.modelData.sizeText + (prow.modelData.recommended ? " \u00b7 suits this computer" : ""); color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: prow.modelData.blurb; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(12) } }
                            }
                            Label { visible: prow.modelData.installed; text: "have it"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                            PlainButton {
                                objectName: "aiPresetDownload_" + prow.modelData.id
                                visible: !prow.modelData.installed
                                text: "download"; implicitHeight: 36
                                enabled: !hop.notesy || hop.notesy.download.state !== "running"
                                onClicked: root.aiMsg = hop.notesy.downloadPreset(prow.modelData.id)
                            }
                        }
                    }
                }
            }
            Rectangle {   // a download in progress (or how the last one ended)
                objectName: "aiDownloadBox"
                visible: !!hop.notesy && hop.notesy.download.state !== undefined && hop.notesy.download.state !== ""
                Layout.fillWidth: true
                implicitHeight: dcol.implicitHeight + 16
                color: Theme.panel
                ColumnLayout {
                    id: dcol
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                    spacing: 6
                    Label {
                        objectName: "aiDownloadState"
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        readonly property var d: hop.notesy ? hop.notesy.download : ({})
                        text: d.state === "running" ? "downloading " + d.label + ": " + (d.downloaded / 1e9).toFixed(2) + (d.total > 0 ? " of " + (d.total / 1e9).toFixed(2) : "") + " GB"
                              : d.state === "done" ? d.label + " is ready. choose it above if it is not in use yet."
                              : (d.error || "")
                        color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(14) }
                    }
                    Rectangle {
                        visible: !!hop.notesy && hop.notesy.download.state === "running"
                        Layout.fillWidth: true; height: 6; color: Theme.line
                        Rectangle { height: parent.height; color: Theme.accent
                                    width: hop.notesy && hop.notesy.download.total > 0 ? parent.width * Math.min(1, hop.notesy.download.downloaded / hop.notesy.download.total) : 0 }
                    }
                    PlainButton { objectName: "aiDownloadCancel"; visible: !!hop.notesy && hop.notesy.download.state === "running"; text: "stop"; implicitHeight: 36; onClicked: hop.notesy.cancelDownload() }
                }
            }
            Label { text: "a model from another link"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } Layout.topMargin: 6 }
            TextField {
                id: aiUrl
                objectName: "aiCustomUrl"
                Layout.fillWidth: true; Layout.maximumWidth: 560
                placeholderText: "https://huggingface.co/\u2026/resolve/main/model.Q4_K_M.gguf"
                color: Theme.text; placeholderTextColor: Theme.dim
                font { family: Theme.font; pixelSize: Theme.fs(14) }
                background: Rectangle { color: Theme.panel; border { width: aiUrl.activeFocus ? 2 : 0; color: Theme.accent } }
                EditMenu {}
            }
            RowLayout {
                spacing: 10
                TextField {
                    id: aiFile
                    objectName: "aiCustomFile"
                    Layout.preferredWidth: 260
                    placeholderText: "file name.gguf"
                    color: Theme.text; placeholderTextColor: Theme.dim
                    font { family: Theme.font; pixelSize: Theme.fs(14) }
                    background: Rectangle { color: Theme.panel; border { width: aiFile.activeFocus ? 2 : 0; color: Theme.accent } }
                    EditMenu {}
                }
                PlainButton { objectName: "aiCustomDownload"; text: "download"; implicitHeight: 40; onClicked: root.aiMsg = hop.notesy.downloadUrl(aiUrl.text, aiFile.text) }
            }
            Label {
                objectName: "aiMessage"
                visible: root.aiMsg !== ""
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: root.aiMsg
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
        }

        // ---- music folders ---------------------------------------------------------
        // The music scanner's list. Videos use their own list below once one is added; until
        // then they scan these same folders, so existing libraries keep working.

        Label { text: "music folders"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
        Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
            text: "hop-tunes reads these folders and never changes or uploads your files."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
        }

        Repeater {
            model: hop.folders
            delegate: Rectangle {
                required property string modelData
                Layout.fillWidth: true; Layout.maximumWidth: 760
                implicitHeight: 56
                color: Theme.panel
                RowLayout {
                    anchors { fill: parent; leftMargin: 16; rightMargin: 8 }
                    Label { text: modelData; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } elide: Text.ElideMiddle; Layout.fillWidth: true }
                    Label { objectName: "folderNotConnected"; visible: hop.missingFolders.indexOf(modelData) >= 0; text: "not connected"; color: Theme.danger
                            font { family: Theme.font; pixelSize: Theme.fs(13) } }
                    Button {
                        text: "remove"
                        onClicked: hop.removeFolder(modelData)
                        Accessible.name: "remove " + modelData
                        contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                        background: Rectangle { implicitWidth: 96; implicitHeight: 44; color: parent.hovered ? Theme.hover : "transparent" }
                    }
                }
            }
        }

        Flow {
            spacing: 14
            Layout.fillWidth: true
            Button {
                text: "+ add folder"
                onClicked: root.addFolderRequested()
                contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitWidth: 150; implicitHeight: 44; color: "transparent"; border { width: 2; color: Theme.border } }
            }
            Button {
                text: hop.scanning ? "scanning…" : "rescan now"
                enabled: !hop.scanning && hop.folders.length > 0
                onClicked: hop.rescan()
                contentItem: Label { text: parent.text; color: parent.enabled ? Theme.text : Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitWidth: 150; implicitHeight: 44; color: "transparent"; border { width: 2; color: Theme.border } }
            }
        }

        // ---- video folders ---------------------------------------------------------
        // The movies in the videos tab. Until one is added here it uses the media folders above.
        Label { text: "movies folders"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
        Label {
            visible: hop.videoFolders.length === 0
            text: "no movies folders yet."
            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
        }
        Repeater {
            model: hop.videoFolders
            delegate: Rectangle {
                required property string modelData
                Layout.fillWidth: true; Layout.maximumWidth: 760
                implicitHeight: 56
                color: Theme.panel
                RowLayout {
                    anchors { fill: parent; leftMargin: 16; rightMargin: 8 }
                    Label { text: modelData; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } elide: Text.ElideMiddle; Layout.fillWidth: true }
                    Button {
                        text: "remove"
                        onClicked: hop.removeVideoFolder(modelData)
                        Accessible.name: "remove video folder " + modelData
                        contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                        background: Rectangle { implicitWidth: 96; implicitHeight: 44; color: parent.hovered ? Theme.hover : "transparent" }
                    }
                }
            }
        }
        Button {
            text: "+ add video folder"
            onClicked: root.addVideoFolderRequested()
            contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            background: Rectangle { implicitWidth: 190; implicitHeight: 44; color: "transparent"; border { width: 2; color: Theme.border } }
        }

        // ---- shows, cartoons, anime, other videos: each has its own folders (the folders above are movies) ----
        Repeater {
            model: ["shows", "cartoons", "anime", "other"]
            delegate: ColumnLayout {
                id: vc
                required property string modelData
                readonly property string label: modelData === "other" ? "other video" : modelData
                readonly property var paths: hop.videoCategoryFolders[modelData] || []
                Layout.fillWidth: true
                spacing: 8
                Label { text: vc.label + " folders"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
                Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                    visible: vc.paths.length === 0
                    text: "no " + vc.label + " folders yet."
                    color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
                }
                Repeater {
                    model: vc.paths
                    delegate: Rectangle {
                        required property string modelData
                        Layout.fillWidth: true; Layout.maximumWidth: 760
                        implicitHeight: 56
                        color: Theme.panel
                        RowLayout {
                            anchors { fill: parent; leftMargin: 16; rightMargin: 8 }
                            Label { text: modelData; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } elide: Text.ElideMiddle; Layout.fillWidth: true }
                            Button {
                                text: "remove"
                                onClicked: hop.removeVideoCategoryFolder(vc.modelData, modelData)
                                Accessible.name: "remove " + vc.label + " folder " + modelData
                                contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                                background: Rectangle { implicitWidth: 96; implicitHeight: 44; color: parent.hovered ? Theme.hover : "transparent" }
                            }
                        }
                    }
                }
                Button {
                    objectName: "settingsAddVideoFolder_" + vc.modelData
                    text: "+ add " + vc.label + " folder"
                    onClicked: root.addVideoCategoryFolderRequested(vc.modelData)
                    contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    background: Rectangle { implicitWidth: 230; implicitHeight: 44; color: "transparent"; border { width: 2; color: Theme.border } }
                }
            }
        }

        // ---- pictures, audiobooks, ebooks, podcasts: each section has its own folders ----
        Repeater {
            model: hop.sectionKinds
            delegate: ColumnLayout {
                id: sec
                required property string modelData
                readonly property var paths: hop.sectionFolders[modelData] || []
                Layout.fillWidth: true
                spacing: 8
                Label { text: sec.modelData + " folders"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
                Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                    visible: sec.paths.length === 0
                    text: "no " + sec.modelData + " folders yet."
                    color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
                }
                Repeater {
                    model: sec.paths
                    delegate: Rectangle {
                        required property string modelData
                        Layout.fillWidth: true; Layout.maximumWidth: 760
                        implicitHeight: 56
                        color: Theme.panel
                        RowLayout {
                            anchors { fill: parent; leftMargin: 16; rightMargin: 8 }
                            Label { text: modelData; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } elide: Text.ElideMiddle; Layout.fillWidth: true }
                            Button {
                                text: "remove"
                                onClicked: hop.removeSectionFolder(sec.modelData, modelData)
                                Accessible.name: "remove " + sec.modelData + " folder " + modelData
                                contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                                background: Rectangle { implicitWidth: 96; implicitHeight: 44; color: parent.hovered ? Theme.hover : "transparent" }
                            }
                        }
                    }
                }
                Button {
                    objectName: "settingsAddFolder_" + sec.modelData
                    text: "+ add " + sec.modelData + " folder"
                    onClicked: root.addSectionFolderRequested(sec.modelData)
                    contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    background: Rectangle { implicitWidth: 230; implicitHeight: 44; color: "transparent"; border { width: 2; color: Theme.border } }
                }
            }
        }

        // ---- the game shelf: Steam libraries and folders of roms ----
        ColumnLayout {
            id: gamesSec
            Layout.fillWidth: true
            spacing: 8
            Label { text: "games folders"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 16 }
            Label {
                wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: hop.gamesFolders.length === 0
                text: "no games folders yet. add a Steam library or a folder of roms and disc images for the games shelf."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            Repeater {
                model: hop.gamesFolders
                delegate: Rectangle {
                    required property string modelData
                    Layout.fillWidth: true; Layout.maximumWidth: 760
                    implicitHeight: 56
                    color: Theme.panel
                    RowLayout {
                        anchors { fill: parent; leftMargin: 16; rightMargin: 8 }
                        Label { text: modelData; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } elide: Text.ElideMiddle; Layout.fillWidth: true }
                        Button {
                            text: "remove"
                            onClicked: hop.removeGamesFolder(modelData)
                            Accessible.name: "remove games folder " + modelData
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 96; implicitHeight: 44; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                    }
                }
            }
            Label {
                visible: hop.removedGames.length > 0
                text: "taken off the shelf (your files are untouched; they stay off, even after a rescan, until you put them back)"
                wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.topMargin: 8
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            Repeater {
                model: hop.removedGames
                delegate: Rectangle {
                    required property var modelData
                    objectName: "removedGameRow"
                    Layout.fillWidth: true; Layout.maximumWidth: 760
                    implicitHeight: 56
                    color: Theme.panel
                    RowLayout {
                        anchors { fill: parent; leftMargin: 16; rightMargin: 8 }
                        Label { text: modelData.title; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } elide: Text.ElideRight; Layout.fillWidth: true; Layout.minimumWidth: 0 }
                        Button {
                            text: "put back"
                            onClicked: hop.putGameBack(modelData.path)
                            Accessible.name: "put back " + modelData.title
                            contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { implicitWidth: 96; implicitHeight: 44; color: parent.hovered ? Theme.hover : "transparent" }
                        }
                    }
                }
            }
            Button {
                objectName: "settingsAndroidGames"
                visible: hop.androidGamesAvailable
                text: (hop.androidGames ? "\u2611 " : "\u2610 ") + "phone games"
                onClicked: hop.androidGames = !hop.androidGames
                Accessible.name: "show the games installed on this phone"
                contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitWidth: 230; implicitHeight: 44; color: "transparent"; border { width: 2; color: Theme.border } }
            }
            Label {
                visible: hop.androidGamesAvailable
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "reads which games are installed on this phone, only while this is on. nothing leaves the phone, and hop-tunes does not start them."
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
            Button {
                objectName: "settingsGridDbAllowed"
                visible: hop.netAppsBuilt
                text: (hop.appNetAllowed("steamgriddb") ? "\u2611 " : "\u2610 ") + "SteamGridDB covers"
                property var tick: hop.netAllowedApps
                onClicked: hop.setAppNetAllowed("steamgriddb", !hop.appNetAllowed("steamgriddb"))
                Accessible.name: "allow SteamGridDB to be used for game covers"
                contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitWidth: 230; implicitHeight: 44; color: "transparent"; border { width: 2; color: Theme.border } }
            }
            Label {
                visible: hop.netAppsBuilt
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "off by default. When on, the cover picker on a game's page can search steamgriddb.com with your own free key (sent only there, with your search and your internet address), only while the picker is open. " + (hop.gridDbHasKey ? "your key is saved on this computer." : "no key saved yet.")
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
            Button {
                objectName: "settingsGridDbForgetKey"
                visible: hop.netAppsBuilt && hop.gridDbHasKey
                text: "remove my key"
                onClicked: hop.clearGridDbKey()
                contentItem: Label { text: parent.text; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitWidth: 230; implicitHeight: 40; color: parent.hovered ? Theme.hover : "transparent" }
            }
            SRow {   // what the music does when a game starts
                objectName: "gamesPauseMusicRow"
                spacing: 16
                Label { text: "music"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                Choice {
                    objectName: "gamesPauseMusicChoice"
                    options: [["gamesMusicPause", "pause when a game starts"], ["gamesMusicPlay", "keep playing"]]
                    value: hop.gamesPauseMusic ? "gamesMusicPause" : "gamesMusicPlay"
                    onPicked: function (v) { hop.gamesPauseMusic = (v === "gamesMusicPause") }
                }
            }
            SRow {   // moving around with a controller
                objectName: "padNavRow"
                spacing: 16
                Label { text: "controller"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                Choice {
                    objectName: "padNavChoice"
                    options: [["padOn", "move around with a controller"], ["padOff", "off"]]
                    value: hop.padNav.enabled ? "padOn" : "padOff"
                    onPicked: function (v) { hop.padNav.enabled = (v === "padOn") }
                }
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                text: "d-pad or stick moves, A presses, B goes back, LB and RB switch the main page. only while Hop-tunes is the window you are using, and never while a game inside Hop-tunes has the controller."
            }
            SRow {   // whose on-screen keyboard
                objectName: "keyboardRow"
                spacing: 16
                Label { text: "keyboard"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                Choice {
                    objectName: "keyboardChoice"
                    options: [["auto", "automatic"], ["mine", "hop-tunes' own"], ["system", "the system's"]]
                    value: hop.keyboard.mode
                    onPicked: function (v) { hop.keyboard.mode = v }
                }
            }
            Label {
                objectName: "keyboardNote"
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                text: "so two keyboards never pop up together (KDE's and Steam's on a Steam Deck): with hop-tunes' own, text fields do not ask the system for a keyboard, and ours (made for a controller and touch) opens when you tap a field with a finger or press A on it. automatic uses ours on a Steam Deck or when a controller is connected" + (hop.keyboard.deck ? " (this looks like a Steam Deck)" : "") + ", the system's otherwise. a keyboard you type on always works. typing in languages that need the system's input method (Japanese, Chinese) needs \"the system's\"."
            }
            SRow {   // big picture mode
                objectName: "bigPictureRow"
                spacing: 16
                Label { text: "big picture"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                Button {
                    objectName: "bigPictureStartNow"
                    text: "start big picture mode"
                    onClicked: hop.bigPicture = true
                    contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    background: Rectangle { implicitWidth: 230; implicitHeight: 40; color: "transparent"; border { width: 2; color: Theme.border } }
                }
                Choice {
                    objectName: "bigPictureStartChoice"
                    options: [["bpStartOn", "open in it"], ["bpStartOff", "open normally"]]
                    value: hop.bigPictureStart ? "bpStartOn" : "bpStartOff"
                    onPicked: function (v) { hop.bigPictureStart = (v === "bpStartOn") }
                }
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                text: "fullscreen with a home screen of big tiles (games you played lately first), a little bigger type and a ring around what is selected, all made to be used with a controller. start (the menu button) comes back to the home screen, \"leave big picture\" there goes back."
            }
            // ---- built-in emulators: libretro cores (the emulators RetroArch uses), run by Hop-tunes itself -------------------------------------
            Label { text: "built-in emulators"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } Layout.topMargin: 14 }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "hop-tunes can play many consoles itself with the same emulator cores RetroArch uses, so you do not have to install an emulator. each core is a separate download from libretro, only when you press install. an emulator program you chose for a system always comes first. a core that crashes closes only its game."
                color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
            }
            Label {
                visible: !hop.builtinAvailable()
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "libretro builds no cores for this kind of computer, so the built-in emulators are not available here. use an emulator program instead."
                color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            ColumnLayout {
                id: coreBlock
                objectName: "builtinEmulators"
                visible: hop.builtinAvailable()
                Layout.fillWidth: true
                spacing: 8
                property int rev: 0
                property string system: ""
                readonly property var systems: { rev; return hop.builtinSystems() }
                readonly property var current: { for (let i = 0; i < systems.length; ++i) if (systems[i].key === system) return systems[i]; return systems.length ? systems[0] : null }
                Connections { target: hop; function onCoresChanged() { coreBlock.rev++ } }
                SRow {
                    visible: hop.netAppsBuilt
                    objectName: "coresNetRow"
                    spacing: 16
                    Label { text: "internet"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                    Choice {
                        objectName: "coresNetChoice"
                        options: [["coresNetOff", "off"], ["coresNetOn", "allow core downloads"]]
                        value: hop.netAllowedApps.indexOf("cores") >= 0 ? "coresNetOn" : "coresNetOff"
                        onPicked: function (v) { hop.setAppNetAllowed("cores", v === "coresNetOn") }
                    }
                }
                Label {
                    visible: hop.netAppsBuilt
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: "used only when you press install, only to libretro's build server (buildbot.libretro.com), and for nothing else."
                    color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                }
                ThemedCombo {
                    objectName: "coresSystem"
                    Layout.fillWidth: true; Layout.maximumWidth: 360
                    model: coreBlock.systems.map(function (x) { return x.name })
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                    onActivated: function (i) { coreBlock.system = coreBlock.systems[i].key }
                }
                Label {
                    visible: hop.coreStatus.state === "running" || hop.coreStatus.state === "failed"
                    objectName: "coresStatus"
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: hop.coreStatus.state === "running" ? "downloading " + hop.coreStatus.id + "\u2026" : "could not install " + hop.coreStatus.id + ": " + hop.coreStatus.error
                    color: hop.coreStatus.state === "failed" ? Theme.accent : Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                }
                Repeater {
                    model: coreBlock.current ? coreBlock.current.cores : []
                    delegate: Component {
                        Rectangle {
                            required property var modelData
                            objectName: "coreRow_" + modelData.id
                            Layout.fillWidth: true
                            implicitHeight: crow.implicitHeight + 20
                            color: Theme.panel; radius: 10
                            ColumnLayout {
                                id: crow
                                anchors { fill: parent; margins: 10 }
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    Label { Layout.fillWidth: true; elide: Text.ElideRight; text: modelData.name + (modelData.chosen ? "  \u2713 in use" : modelData.installed ? "  (installed)" : ""); color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16); bold: modelData.chosen } }
                                    PlainButton {
                                        objectName: "coreInstall_" + modelData.id
                                        visible: !modelData.installed && !modelData.needsGpu && hop.netAppsBuilt
                                        enabled: hop.netAllowedApps.indexOf("cores") >= 0 && hop.coreStatus.state !== "running"
                                        text: "install"
                                        onClicked: { coreBlock.msg = hop.installCore(modelData.id) }
                                    }
                                    PlainButton {
                                        objectName: "coreUse_" + modelData.id
                                        visible: modelData.installed && !modelData.chosen
                                        text: "use this one"
                                        onClicked: coreBlock.msg = hop.chooseBuiltinCore(coreBlock.current.key, modelData.id)
                                    }
                                    PlainButton {
                                        objectName: "coreRemove_" + modelData.id
                                        visible: modelData.installed
                                        text: "remove"
                                        onClicked: coreBlock.msg = hop.removeCore(modelData.id)
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    text: modelData.licence + (modelData.free ? "" : " (free for home use, not free software)") + (modelData.note !== "" ? " \u00b7 " + modelData.note : "")
                                    color: modelData.needsGpu ? Theme.text2 : Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                                }
                                Label {
                                    visible: modelData.bios !== ""
                                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    text: "needs: " + modelData.bios + ". hop-tunes cannot supply BIOS files: put yours in the folder below."
                                    color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) }
                                }
                            }
                        }
                    }
                }
                property string msg: ""
                Label { visible: coreBlock.msg !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; text: coreBlock.msg; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; textFormat: Text.PlainText
                    text: "BIOS folder (where cores look for BIOS files): " + hop.biosFolder()
                    color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                }
            }
            Button {
                objectName: "settingsAddFolder_games"
                text: "+ add games folder"
                onClicked: root.addGamesFolderRequested()
                contentItem: Label { text: parent.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitWidth: 230; implicitHeight: 44; color: "transparent"; border { width: 2; color: Theme.border } }
            }
            // Hop-tunes as a game in Steam (a non-Steam shortcut): it changes a file of Steam's, so it asks first
            ColumnLayout {
                id: steamBlock
                objectName: "steamAddBlock"
                visible: !Theme.compact
                Layout.fillWidth: true; Layout.minimumWidth: 0
                spacing: 8
                property var info: ({})
                property bool confirming: false
                property string note: ""
                function refresh() { info = hop.steamAddInfo() }
                Component.onCompleted: refresh()
                Label { text: "steam"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } Layout.topMargin: 8 }
                Label {
                    text: "put Hop-tunes in your Steam library (under non-Steam games), so you can start it from Steam and Gaming Mode on a Steam Deck."
                    color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                    font { family: Theme.font; pixelSize: Theme.fs(14) }
                }
                PlainButton {
                    objectName: "settingsAddToSteam"
                    visible: !steamBlock.confirming
                    text: "add to Steam"
                    onClicked: {
                        steamBlock.refresh()
                        steamBlock.note = ""
                        if (!steamBlock.info.available) steamBlock.note = steamBlock.info.why
                        else if (steamBlock.info.steamRunning) steamBlock.note = "steam is running: close Steam completely, then press this again"
                        else steamBlock.confirming = true
                    }
                }
                Label {
                    objectName: "steamAddConfirm"
                    visible: steamBlock.confirming
                    text: "this adds one entry for Hop-tunes (" + (steamBlock.info.program || "") + ") to Steam's own shortcuts file, for " + (steamBlock.info.accounts || 0)
                          + ((steamBlock.info.accounts || 0) === 1 ? " Steam account" : " Steam accounts") + " on this computer. nothing else in Steam is changed and a copy of the file as it was is kept next to it."
                    color: Theme.text2; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                }
                Flow {
                    visible: steamBlock.confirming
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 100
                    spacing: 10
                    PlainButton { objectName: "steamAddYes"; text: "add it"; onClicked: { steamBlock.confirming = false; steamBlock.note = hop.addToSteam(); steamBlock.refresh() } }
                    PlainButton { objectName: "steamAddNo"; text: "cancel"; onClicked: steamBlock.confirming = false }
                }
                Label {
                    objectName: "steamAddNote"
                    visible: steamBlock.note !== ""
                    text: steamBlock.note
                    color: Theme.text2; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                }
            }
            // Hop-tunes' own updates: only when the button is pressed, only to github.com, with the old version kept for going back
            ColumnLayout {
                id: updateBlock
                objectName: "updateBlock"
                visible: !Theme.compact && !!hop.updates
                Layout.fillWidth: true; Layout.minimumWidth: 0
                spacing: 8
                readonly property var u: hop.updates
                property bool confirmBack: false
                property string note: ""
                function mb(n) { return (n / 1048576).toFixed(0) + " MB" }
                Label { text: "updates"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } Layout.topMargin: 12 }
                SRow {
                    objectName: "updateNetRow"
                    spacing: 16
                    Label { text: "internet"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.compact ? 20 : 17 } Layout.preferredWidth: Theme.compact ? -1 : 140 }
                    Choice {
                        objectName: "updateNetChoice"
                        options: [["updNetOff", "off"], ["updNetOn", "allow update checks"]]
                        value: hop.netAllowedApps.indexOf("updates") >= 0 ? "updNetOn" : "updNetOff"
                        onPicked: function (v) { hop.setAppNetAllowed("updates", v === "updNetOn") }
                    }
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: "used only when you press check for updates or download, only to github.com (Hop-tunes' own releases), and for nothing else. nothing about you is sent."
                    color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                }
                PlainButton {
                    objectName: "updateCheck"
                    text: "check for updates"
                    enabled: updateBlock.u.state !== "checking" && updateBlock.u.state !== "downloading"
                    onClicked: { updateBlock.note = ""; updateBlock.u.check() }
                }
                Label {
                    objectName: "updateStatus"
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) }
                    text: {
                        const u = updateBlock.u
                        if (u.state === "checking") return "looking …"
                        if (u.state === "uptodate") return "you have the latest version: " + u.current
                        if (u.state === "available") return "a new version is out: " + u.latest + (u.title ? " (" + u.title + ")" : "") + ". you have " + u.current + "."
                        if (u.state === "downloading") return "downloading " + u.latest + ": " + updateBlock.mb(u.downloaded) + (u.total > 0 ? " of " + updateBlock.mb(u.total) : "")
                        if (u.state === "installed") return "done. restart Hop-tunes to use it. the version you had is kept, so you can go back below."
                        if (u.state === "failed") return u.error
                        return "you have " + u.current
                    }
                }
                Label {
                    objectName: "updateNotes"
                    visible: updateBlock.u.state === "available" && updateBlock.u.notes !== ""
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; maximumLineCount: 12; elide: Text.ElideRight
                    text: updateBlock.u.notes.replace(/[#*`]/g, "").substring(0, 900)
                    color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) }
                }
                Label {
                    objectName: "updateWhyNot"
                    visible: updateBlock.u.state === "available" && !updateBlock.u.canInstall
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: updateBlock.u.installKind === "appimage" ? "this release has no file Hop-tunes can check and install by itself: get it from the releases page."
                        : updateBlock.u.installKind === "flatpak" ? "this is the Flatpak: update it with Flatpak (or your software centre)."
                        : updateBlock.u.installKind === "package" ? "this install came from a package: update it with your package manager (or get the AppImage from the releases page)."
                        : "get the new version from the releases page."
                    color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                }
                Flow {
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 100
                    spacing: 10
                    PlainButton { objectName: "updateDownload"; visible: updateBlock.u.state === "available" && updateBlock.u.canInstall; text: "download and install " + updateBlock.u.latest; onClicked: updateBlock.u.download() }
                    PlainButton { objectName: "updateCancel"; visible: updateBlock.u.state === "downloading"; text: "cancel"; onClicked: updateBlock.u.cancel() }
                    PlainButton { objectName: "updateOpenPage"; visible: updateBlock.u.state === "available"; text: "open the releases page"; onClicked: updateBlock.u.openReleasePage() }
                }
                // going back: the version that was running before the last update is kept on this computer
                Label {
                    objectName: "updatePrevious"
                    visible: updateBlock.u.previous !== ""
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: "kept for going back: version " + updateBlock.u.previous
                    color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                }
                Flow {
                    visible: updateBlock.u.previous !== ""
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 100
                    spacing: 10
                    PlainButton { objectName: "updateRollback"; visible: !updateBlock.confirmBack; text: "go back to " + updateBlock.u.previous; onClicked: updateBlock.confirmBack = true }
                    Label { visible: updateBlock.confirmBack; text: "put version " + updateBlock.u.previous + " back? you restart Hop-tunes after."; color: Theme.text2; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                    PlainButton { objectName: "updateRollbackYes"; visible: updateBlock.confirmBack; text: "go back"; onClicked: { updateBlock.confirmBack = false; updateBlock.note = updateBlock.u.rollback() } }
                    PlainButton { objectName: "updateRollbackNo"; visible: updateBlock.confirmBack; text: "cancel"; onClicked: updateBlock.confirmBack = false }
                }
                Label {
                    objectName: "updateNote"
                    visible: updateBlock.note !== ""
                    text: updateBlock.note
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) }
                }
            }
        }

        // ---- remove profile ------------------------------------------------------
        RowLayout {
            objectName: "removeProfileRow"
            visible: !hop.guest
            Layout.topMargin: 24
            spacing: 14
            PlainButton { visible: !root.confirmRemove; text: "remove this profile…"; danger: true; onClicked: root.confirmRemove = true }
            Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: root.confirmRemove
                text: "remove \u201c" + (hop.profile.name || "") + "\u201d? its settings and history go. your music files are not touched."
                color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            PlainButton { visible: root.confirmRemove; text: "cancel"; onClicked: root.confirmRemove = false }
            PlainButton { visible: root.confirmRemove; text: "remove"; danger: true; onClicked: { root.confirmRemove = false; root.profileMsg = hop.removeProfile() } }
        }

        ColumnLayout {   // Party Watch (beta) is desktop only for now, so phones do not get this section
            visible: !Theme.compact
            Layout.fillWidth: true
            spacing: 18
        // ---- sharing (the host's side) -----------------------------------------------
        Connections { target: hop; function onSharingChanged() { if (!hop.sharing) root.invite = ({}) } }
        RowLayout {
            visible: !hop.guest
            Layout.topMargin: 28
            spacing: 12
            Label { text: "sharing"; color: Theme.accent; font { family: Theme.font; pixelSize: 24 } }
            Label {
                objectName: "betaTag"
                text: "party watch beta"; color: Theme.ink
                font { family: Theme.font; pixelSize: 12; weight: Font.Medium }
                leftPadding: 8; rightPadding: 8; topPadding: 2; bottomPadding: 2
                background: Rectangle { color: Theme.accent }
            }
        }
        Label {
            visible: !hop.guest
            text: "let people you trust watch and listen to what you approve, from their own Hop-tunes. nothing is shared until you approve it, guests can only stream (never download), and sharing is off every time you start Hop-tunes."
            color: Theme.muted; font { family: Theme.font; pixelSize: 14 }
            wrapMode: Text.WordWrap; Layout.maximumWidth: 640
        }
        Label {
            visible: !hop.guest && !hop.sharingAvailable
            text: "sharing is not available on this computer: it needs the system's encryption library (OpenSSL), which was not found."
            color: Theme.danger; font { family: Theme.font; pixelSize: 14 }
            wrapMode: Text.WordWrap; Layout.maximumWidth: 640
        }
        RowLayout {
            visible: !hop.guest && hop.sharingAvailable
            spacing: 16
            Label { text: "sharing"; color: Theme.text; font { family: Theme.font; pixelSize: 17 } Layout.preferredWidth: 140 }
            Choice {
                objectName: "sharingChoice"
                options: [["stopped", "off"], ["sharing", "on"]]
                value: hop.sharing ? "sharing" : "stopped"
                onPicked: function (v) { hop.sharing = (v === "sharing") }
            }
        }
        ColumnLayout {
            visible: !hop.guest && hop.sharing
            objectName: "sharingPanel"
            Layout.fillWidth: true
            spacing: 10
            Label {
                objectName: "sharingWhere"
                text: "you are sharing. on this network your address is " + (hop.sharingAddresses.length > 0 ? hop.sharingAddresses.join(" or ") : "(not connected to a network)") + ", port " + hop.sharingPort + "."
                color: Theme.text2; font { family: Theme.font; pixelSize: 15 }
                wrapMode: Text.WordWrap; Layout.maximumWidth: 640
            }

            Label {
                visible: hop.sharingMessage !== ""
                text: hop.sharingMessage; color: Theme.danger; font { family: Theme.font; pixelSize: 14 }
                wrapMode: Text.WordWrap; Layout.maximumWidth: 640
            }
            RowLayout {
                spacing: 16
                Label { text: "who can connect"; color: Theme.text; font { family: Theme.font; pixelSize: 17 } Layout.preferredWidth: 140; Layout.topMargin: 6 }
                Choice {
                    objectName: "sharingInternetChoice"
                    options: [["home", "this network only"], ["outside", "also from outside"]]
                    value: hop.sharingInternet ? "outside" : "home"
                    onPicked: function (v) { hop.sharingInternet = (v === "outside") }
                }
            }
            ColumnLayout {
                objectName: "outsidePanel"
                visible: hop.sharingInternet
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: "anyone who has an invite and your address can try to connect from anywhere. every connection still needs a guest's own private key, and sharing switches itself off when you close Hop-tunes. you also have to let it through your router and firewall: see \"how to set this up\" below."
                    color: Theme.muted; font { family: Theme.font; pixelSize: 14 }
                    wrapMode: Text.WordWrap; Layout.maximumWidth: 640
                }
                RowLayout {
                    spacing: 16
                    Label { text: "your public address"; color: Theme.text; font { family: Theme.font; pixelSize: 15 } Layout.preferredWidth: 140 }
                    TextField {
                        id: publicField
                        objectName: "sharePublicAddress"
                        Layout.preferredWidth: 300
                        text: hop.sharingPublicAddress
                        placeholderText: "e.g. 203.0.113.5 or a name"; placeholderTextColor: Theme.dim
                        selectByMouse: true
                        color: Theme.text; font { family: Theme.font; pixelSize: 15 }
                        onEditingFinished: hop.sharingPublicAddress = text
                        background: Rectangle { color: Theme.panel; border { width: publicField.activeFocus ? 2 : 1; color: publicField.activeFocus ? Theme.accent : Theme.line } }
                    }
                }
                Label {
                    text: "this goes into the invite link instead of your home-network address. your router's status page shows it (often under \"WAN\" or \"Internet\")."
                    color: Theme.muted; font { family: Theme.font; pixelSize: 13 }
                    wrapMode: Text.WordWrap; Layout.maximumWidth: 640
                }
                AbstractButton {
                    id: helpBtn
                    objectName: "netHelpToggle"
                    hoverEnabled: true
                    onClicked: root.showNetHelp = !root.showNetHelp
                    contentItem: Label { text: root.showNetHelp ? "hide the steps" : "how to set this up"; color: helpBtn.hovered ? Theme.accent : Theme.text2
                                         font { family: Theme.font; pixelSize: 15; underline: helpBtn.hovered } }
                    background: Item {}
                }
                ColumnLayout {
                    objectName: "netHelp"
                    visible: root.showNetHelp
                    spacing: 6
                    Repeater {
                        model: [
                            "1. give this computer a fixed address on your home network (your router calls it a DHCP reservation or static lease). today it is " + (hop.sharingAddresses.length > 0 ? hop.sharingAddresses[0] : "(see your router)") + ".",
                            "2. in your router's settings find port forwarding (also called virtual server or NAT) and add a rule: protocol TCP, outside port " + hop.sharingPort + ", inside port " + hop.sharingPort + ", to this computer's address.",
                            "3. let it through this computer's firewall. linux with ufw: sudo ufw allow " + hop.sharingPort + "/tcp. with firewalld: sudo firewall-cmd --permanent --add-port=" + hop.sharingPort + "/tcp, then sudo firewall-cmd --reload. windows: tick private and public when it asks, or add an inbound rule for TCP port " + hop.sharingPort + " in windows defender firewall.",
                            "4. find your public address on the router's status page. if it starts with 100.64 to 100.127, or with 10., 172.16 to 172.31 or 192.168, your internet provider shares one address between customers and port forwarding cannot work: ask them for a public address, or use IPv6 if you have it.",
                            "5. type that address above, make an invite and send it. home addresses change now and then: if a guest cannot connect later, send them the new one (they use \"change address\").",
                            "6. test it from outside your home, with a guest: many routers do not let you reach your own public address from inside."
                        ]
                        delegate: Label {
                            required property string modelData
                            text: modelData
                            color: Theme.text2; font { family: Theme.font; pixelSize: 14 }
                            wrapMode: Text.WordWrap; Layout.maximumWidth: 640; Layout.fillWidth: true
                        }
                    }
                }
            }

            RowLayout {
                spacing: 16
                Label { text: "watch party"; color: Theme.text; font { family: Theme.font; pixelSize: 17 } Layout.preferredWidth: 140; Layout.topMargin: 6 }
                Choice {
                    objectName: "partyChoice"
                    options: [["partyoff", "off"], ["partyon", "on"]]
                    value: hop.partyHosting ? "partyon" : "partyoff"
                    onPicked: function (v) { hop.partyHosting = (v === "partyon") }
                }
            }
            Label {
                text: "when on, a guest who may see the film you are playing can join and watch it in step with you: your pausing and seeking carry over. it is off again the next time sharing starts."
                color: Theme.muted; font { family: Theme.font; pixelSize: 13 }
                wrapMode: Text.WordWrap; Layout.maximumWidth: 640
            }

            Label { text: "invite someone"; color: Theme.text; font { family: Theme.font; pixelSize: 17 } Layout.topMargin: 6  }
            RowLayout {
                spacing: 16
                Label { text: "valid for"; color: Theme.muted; font { family: Theme.font; pixelSize: 15 } Layout.preferredWidth: 140  }
                Choice {
                    id: inviteHours
                    objectName: "inviteHoursChoice"
                    options: [[0.1667, "10 minutes"], [1, "1 hour"], [24, "1 day"]]
                    value: 1
                    onPicked: function (v) { value = v }
                }
            }
            PlainButton {
                objectName: "makeInvite"
                text: "make an invite code"
                onClicked: root.invite = hop.makeShareInvite(inviteHours.value)
            }
            ColumnLayout {
                visible: !!root.invite.code
                spacing: 6
                Label {
                    objectName: "inviteCode"
                    text: root.invite.code || ""
                    color: Theme.accent; font { family: Theme.font; pixelSize: 30; weight: Font.Medium }
                }
                RowLayout {
                    spacing: 10
                    TextField {
                        id: linkField
                        objectName: "inviteLink"
                        text: root.invite.link || ""
                        readOnly: true; selectByMouse: true
                        Layout.preferredWidth: 440
                        color: Theme.text; font { family: Theme.font; pixelSize: 15 }
                        background: Rectangle { color: Theme.panel; border { width: 1; color: Theme.line } }
                    }
                    PlainButton { text: "copy"; onClicked: { linkField.selectAll(); linkField.copy(); linkField.deselect() } }
                }
                Label {
                    text: "one use only, and it stops working after " + (root.invite.hours < 1 ? "10 minutes" : root.invite.hours === 1 ? "1 hour" : "1 day") + ". send it to them yourself; they paste it into their Hop-tunes."
                    color: Theme.muted; font { family: Theme.font; pixelSize: 13 }
                    wrapMode: Text.WordWrap; Layout.maximumWidth: 640
                }
            }

            Label { text: "guests"; color: Theme.text; font { family: Theme.font; pixelSize: 17 } Layout.topMargin: 10  }
            Label {
                visible: hop.shareGuests.length === 0
                text: "no guests yet. a guest appears here once they have used an invite."
                color: Theme.muted; font { family: Theme.font; pixelSize: 15 }
            }
            Repeater {
                model: hop.shareGuests.length   // a count, so the rows are not rebuilt (and a click not lost) when a guest connects
                delegate: Rectangle {
                    id: guestRow
                    required property int index
                    readonly property var modelData: hop.shareGuests[index] || ({ id: 0, name: "", connected: false })
                    objectName: "shareGuest_" + index
                    Layout.fillWidth: true; Layout.maximumWidth: 760
                    implicitHeight: 56
                    color: Theme.panel
                    RowLayout {
                        anchors { fill: parent; leftMargin: 16; rightMargin: 8 }
                        spacing: 12
                        Rectangle {
                            objectName: "shareGuestDot_" + guestRow.index
                            property bool connected: guestRow.modelData.connected
                            width: 12; height: 12; radius: 6
                            color: connected ? Theme.accent : "transparent"
                            border { width: 2; color: connected ? Theme.accent : Theme.dim }
                            Accessible.name: connected ? "connected" : "not connected"
                        }
                        Label { text: guestRow.modelData.name; color: Theme.text; font { family: Theme.font; pixelSize: 17 } elide: Text.ElideRight; Layout.fillWidth: true  }
                        PlainButton { objectName: "removeGuest_" + guestRow.index; text: "remove"; danger: true; onClicked: hop.removeShareGuest(guestRow.modelData.id) }
                    }
                }
            }
        }

        // ---- joining someone else's library (the guest's side) ------------------------
        ColumnLayout {
            objectName: "joinPanel"
            visible: !hop.guest && hop.sharingAvailable
            Layout.fillWidth: true
            spacing: 8
            Label { text: "join someone's library"; color: Theme.text; font { family: Theme.font; pixelSize: 17 } Layout.topMargin: 14 }
            Label {
                text: "paste the invite link they sent you (it looks like hop://192.168.1.20:47800/ABCD-EFGH-JKMN-PQRS). what they share with you then appears in the \"shared\" tab of the collection."
                color: Theme.muted; font { family: Theme.font; pixelSize: 14 }
                wrapMode: Text.WordWrap; Layout.maximumWidth: 640
            }
            RowLayout {
                spacing: 10
                TextField {
                    id: joinField
                    objectName: "joinLink"
                    Layout.preferredWidth: 440
                    placeholderText: "hop://…"; placeholderTextColor: Theme.dim
                    selectByMouse: true
                    color: Theme.text; font { family: Theme.font; pixelSize: 15 }
                    onAccepted: if (!hop.shareJoining) hop.joinShare(text)
                    background: Rectangle { color: Theme.panel; border { width: joinField.activeFocus ? 2 : 1; color: joinField.activeFocus ? Theme.accent : Theme.line } }
                }
                PlainButton { objectName: "joinButton"; text: hop.shareJoining ? "joining…" : "join"; enabled: !hop.shareJoining; onClicked: hop.joinShare(joinField.text) }
            }
            Label {
                objectName: "joinMessage"
                visible: hop.shareJoinMessage !== ""
                text: hop.shareJoinMessage
                color: Theme.text2; font { family: Theme.font; pixelSize: 14 }
                wrapMode: Text.WordWrap; Layout.maximumWidth: 640
            }
        }

        }   // end of the sharing section (desktop only: Party Watch is not on Android)

        // ---- diagnostics (phones): what the app noted, to copy and send when something goes wrong ----
        ColumnLayout {
            visible: Theme.compact
            Layout.fillWidth: true; Layout.minimumWidth: 0
            spacing: 10
            property string shown: ""
            Label { text: "diagnostics"; color: Theme.accent; font { family: Theme.font; pixelSize: 24 }
                    Layout.topMargin: 10 }
            Label {
                text: "a small log of what the app did, kept on this phone only. if something goes wrong, restart the app, open this page, tap copy and paste it to the developer."
                color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: Theme.font; pixelSize: 14 }
            }
            Label {
                objectName: "diagController"
                text: "game controller: " + (hop.gamepad.connected ? hop.gamepad.name : "none found")
                      + (hop.gamepad.recentEvents.length > 0 ? "\n" + hop.gamepad.recentEvents.slice(-8).join("\n") : "\n(press a button on it and it shows up here)")
                color: Theme.text2; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: "monospace"; pixelSize: 12 }
            }
            Flow {
                Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 100
                spacing: 10
                PlainButton { objectName: "diagShow"; text: "show this run"; onClicked: parent.parent.shown = hop.diagLog().split("\n").slice(-60).join("\n") }
                PlainButton { objectName: "diagShowPrev"; text: "show last run"; onClicked: parent.parent.shown = hop.diagPreviousLog().split("\n").slice(-60).join("\n") }
                PlainButton { objectName: "diagCopy"; text: "copy this run"; onClicked: hop.copyText(hop.diagLog()) }
                PlainButton { objectName: "diagCopyPrev"; text: "copy last run"; onClicked: hop.copyText(hop.diagPreviousLog()) }
            }
            Label {
                visible: parent.shown !== ""
                text: parent.shown
                color: Theme.text2; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: "monospace"; pixelSize: 11 }
            }
        }

        // ---- hidden profiles: hidden from the picker with its right-click menu; shown here, only when there are some. Kept near the bottom, out of sight
        //      of anyone glancing at the top of settings (it is a privacy tidy-up, not a lock) ----
        ColumnLayout {
            objectName: "hiddenProfilesSection"
            visible: hop.hiddenProfiles.length > 0
            Layout.fillWidth: true; Layout.minimumWidth: 0
            Layout.topMargin: 24
            spacing: 10
            Label { text: "hidden profiles"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } }
            Label {
                text: "these profiles are not shown on the picker. hiding only tidies it: it is not a lock (a PIN is). click a profile here to open it (it stays hidden), or show it on the picker again."
                color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
                font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Button {
                objectName: "settingsBlurHidden"
                text: (hop.blurHiddenProfiles ? "\u2611 " : "\u2610 ") + "blur the names and pictures of hidden profiles"
                onClicked: hop.blurHiddenProfiles = !hop.blurHiddenProfiles
                Accessible.name: "blur the names and pictures of hidden profiles"
                Accessible.checkable: true
                Accessible.checked: hop.blurHiddenProfiles
                contentItem: Label { text: parent.text; color: Theme.text; wrapMode: Text.WordWrap; font { family: Theme.font; pixelSize: Theme.fs(16) } verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitHeight: 44; color: parent.hovered ? Theme.hover : "transparent" }
                Layout.fillWidth: true; Layout.minimumWidth: 0
            }
            Repeater {
                model: hop.hiddenProfiles
                delegate: Item {
                    id: hrow
                    required property var modelData
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    implicitHeight: hline.implicitHeight + 12
                    Rectangle { anchors.fill: parent; color: hopen.containsMouse ? Theme.hover : "transparent" }
                    MouseArea {   // a left click anywhere on the row (except its buttons, which sit above) opens the profile: it does not unhide it
                        id: hopen
                        objectName: "hiddenRow_" + hrow.modelData.name
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.profileMsg = hop.openProfile(hrow.modelData.id, "")
                        Accessible.name: "open " + hrow.modelData.name
                        Accessible.role: Accessible.Button
                    }
                    RowLayout {
                        id: hline
                        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: 12
                        ProfileAvatar { profile: hrow.modelData; size: 40; censored: hop.blurHiddenProfiles && !hopen.containsMouse }
                        Label { text: hrow.modelData.name; color: Theme.text; elide: Text.ElideRight; Layout.fillWidth: true; Layout.minimumWidth: 0
                                font { family: Theme.font; pixelSize: Theme.fs(17) }
                                layer.enabled: hop.blurHiddenProfiles && !hopen.containsMouse; layer.textureSize: Qt.size(Math.max(1, Math.round(width / 12)), 2); layer.smooth: true }
                        PlainButton { objectName: "hiddenOpen_" + hrow.modelData.name; text: "open"; implicitHeight: 34; onClicked: root.profileMsg = hop.openProfile(hrow.modelData.id, "") }
                        PlainButton { objectName: "hiddenShow_" + hrow.modelData.name; text: "show on the picker"; implicitHeight: 34; onClicked: root.profileMsg = hop.unhideProfile(hrow.modelData.id) }
                    }
                }
            }
        }

        // ---- about -------------------------------------------------------------------
        Label { text: "about"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(24) } Layout.topMargin: 28 }
        Label {
            wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.minimumWidth: 0
            objectName: "aboutVersion"
            text: "hop-tunes " + hop.version + " · GPL-3.0-or-later · works offline, no accounts, no tracking"
            color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) }
        }
        Label { visible: !Theme.compact; text: "keyboard"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } Layout.topMargin: 6 }
        GridLayout {
            visible: !Theme.compact   // a phone has no keyboard shortcuts
            columns: 2; columnSpacing: 28; rowSpacing: 6
            Repeater {
                model: [["space", "play / pause"], ["ctrl + → / ctrl + ←", "next / previous song"],
                        ["ctrl + F  or  /", "search your music"], ["esc", "clear the search"],
                        ["ctrl + 1 / 2 / 3", "collection / now playing / quickplay"], ["ctrl + ,", "settings"],
                        ["media keys", "play, pause, next, previous (also from desktop widgets)"]]
                delegate: Component {
                    RowLayout {
                        required property var modelData
                        Layout.columnSpan: 2
                        spacing: 28
                        Label { text: modelData[0]; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(14); weight: Font.Medium } Layout.preferredWidth: 190 }
                        Label { text: modelData[1]; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    }
                }
            }
        }
        Label {
            Layout.topMargin: 10
            Layout.fillWidth: true; Layout.maximumWidth: 760
            wrapMode: Text.WordWrap
            text: "built with Qt, GStreamer, TagLib and SQLite, and set in Jost (SIL Open Font License). "
                + "see THIRD_PARTY_NOTICES.md for the full list. hop-tunes is inspired by how the Zune software "
                + "organised music; it is an independent project, not affiliated with or endorsed by Microsoft. "
                + "Zune is a trademark of Microsoft Corporation."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        Label {
            objectName: "tipNote"
            Layout.topMargin: 6
            Layout.fillWidth: true; Layout.maximumWidth: 760; Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
            text: "If you enjoy hoptunes, a tip of any amount is appreciated: Cash App $Normand64. "
                + "You can also support my Locals at locals.com/gamehopper. There is no shame in freeloading."
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
        }
        Item { height: 18; width: 1 }
    }
    }
}
