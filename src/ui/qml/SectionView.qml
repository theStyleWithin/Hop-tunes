// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One collection section (pictures, audiobooks, ebooks, podcasts): its own folders and its
// own "choose a folder" button. Pictures show a grid with a viewer; the others show a list.
Item {
    id: root

    property string kind: "pictures"
    property var model
    signal addFolderRequested(string kind)
    signal itemActivated(int row)

    readonly property var info: ({
        "pictures":   { noun: "picture",   plural: "pictures",   hint: "jpg, png, webp, gif and a few others, anywhere under your picture folders." },
        "audiobooks": { noun: "audiobook", plural: "audiobooks", hint: "m4b, mp3, m4a and other audio files, anywhere under your audiobook folders." },
        "ebooks":     { noun: "book",      plural: "books",      hint: "epub and pdf files, anywhere under your book folders." },
        "podcasts":   { noun: "podcast",   plural: "podcasts",   hint: "audio episodes, anywhere under your podcast folders. each folder is a show." }
    })
    readonly property var meta: info[kind]
    readonly property var status: hop.sectionStatus[kind] || ({ scanning: false, done: 0, total: 0 })
    readonly property var folders: hop.sectionFolders[kind] || []

    // Pictures are shown as albums, one per folder; an open album shows its own pictures.
    // Audiobooks and podcasts get the same folder slots (each folder a named slot); ebooks stay one list.
    readonly property bool slotted: kind === "pictures" || kind === "audiobooks" || kind === "podcasts"
    readonly property var slotList: kind === "pictures" ? hop.pictureAlbums : (hop.sectionSlots[kind] || [])
    readonly property string openDir: kind === "pictures" ? hop.pictureAlbum : (hop.sectionOpenSlot[kind] || "")
    readonly property bool albumList: slotted && openDir === ""
    readonly property bool albumOpen: slotted && openDir !== ""
    readonly property var openAlbum: {
        const list = slotList
        for (let i = 0; i < list.length; ++i) if (list[i].dir === openDir) return list[i]
        return ({ name: "", count: 0 })
    }
    function openSlotDir(dir) { if (kind === "pictures") hop.openPictureAlbum(dir); else hop.openSlot(kind, dir) }
    function closeSlotDir() { if (kind === "pictures") hop.closePictureAlbum(); else hop.closeSlot(kind) }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Label {
                visible: root.status.scanning
                text: root.status.total > 0 ? "scanning " + root.status.done + " / " + root.status.total : "scanning…"
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            AbstractButton {
                id: albumBack
                objectName: "pictureAlbumBack"
                visible: root.albumOpen
                hoverEnabled: true
                onClicked: root.closeSlotDir()
                Accessible.name: "back to albums"
                contentItem: Label { text: root.kind === "pictures" ? "‹ albums" : "‹ folders"; color: albumBack.hovered ? Theme.accent : Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                background: Item {}
            }
            Label {
                visible: root.albumOpen && !headEdit.visible
                text: root.openAlbum.name
                color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.fs(20) }
            }
            AbstractButton {
                id: slotShare
                objectName: "sectionSlotShare"
                visible: root.albumOpen && !headEdit.visible && root.slotted && !hop.guest && hop.gameMoveTargets().length > 0
                hoverEnabled: true
                Accessible.name: "copy or move to another profile"
                onClicked: hop.requestShare(root.kind, hop.mediaPaths("slot", root.kind, root.openDir), root.openAlbum.name)
                contentItem: Label { text: "copy or move…"; color: slotShare.hovered ? Theme.accent : Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14); underline: slotShare.hovered } }
                background: Item {}
            }
            TextField {
                id: headEdit
                objectName: "pictureAlbumNameEdit"
                visible: false
                implicitWidth: 320
                maximumLength: 60
                selectByMouse: true
                color: Theme.text
                font { family: Theme.font; pixelSize: Theme.fs(18) }
                placeholderText: "album name"; placeholderTextColor: Theme.dim
                onAccepted: { hop.renameSlot(root.openDir, text); visible = false }
                Keys.onEscapePressed: visible = false
                onActiveFocusChanged: if (!activeFocus) visible = false
                background: Rectangle { color: Theme.panel; border { width: 2; color: Theme.accent } }
                EditMenu {}
            }
            AbstractButton {
                id: headRename
                objectName: "pictureAlbumRename"
                visible: root.albumOpen && !headEdit.visible && !hop.guest
                hoverEnabled: true
                onClicked: { headEdit.text = root.openAlbum.name; headEdit.visible = true; headEdit.forceActiveFocus(); headEdit.selectAll() }
                Accessible.name: "rename album"
                contentItem: Label { text: "rename"; color: headRename.hovered ? Theme.accent : Theme.muted
                                     font { family: Theme.font; pixelSize: Theme.fs(13); underline: headRename.hovered } }
                background: Item {}
            }
            Item { Layout.fillWidth: true }
            Label {
                visible: !root.status.scanning && root.albumList && root.model.count > 0
                text: root.slotList.length + (root.kind === "pictures" ? (root.slotList.length === 1 ? " album, " : " albums, ") : (root.slotList.length === 1 ? " folder, " : " folders, ")) + root.model.count + " " + (root.model.count === 1 ? root.meta.noun : root.meta.plural)
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            Label {
                visible: !root.status.scanning && root.model.count > 0 && !root.albumList
                text: (root.albumOpen ? root.openAlbum.count : root.model.count) + " " + (root.model.count === 1 ? root.meta.noun : root.meta.plural)
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
            }
            AbstractButton {
                id: addMore
                objectName: "sectionAddFolder_" + root.kind
                visible: root.model.count > 0 && !hop.guest
                hoverEnabled: true
                onClicked: root.addFolderRequested(root.kind)
                contentItem: Label {
                    text: "+ add folder"
                    color: addMore.hovered ? Theme.accent : Theme.muted
                    font { family: Theme.font; pixelSize: Theme.fs(14); underline: addMore.hovered }
                }
                background: Item {}
            }
        }

        // nothing found yet: the section's own folder button
        ColumnLayout {
            visible: root.model.count === 0 && !root.status.scanning
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.topMargin: 40
            spacing: 18
            Label {
                text: root.folders.length === 0 ? "add a folder to find " + root.meta.plural : "no " + root.meta.plural + " found yet"
                color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(40); weight: Font.Light }
            }
            Label {
                text: root.meta.hint
                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(16) }
                wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.maximumWidth: 640
            }
            Button {
                objectName: "sectionChooseFolder_" + root.kind
                text: "choose a " + root.meta.noun + " folder…"
                onClicked: root.addFolderRequested(root.kind)
                contentItem: Label { text: parent.text; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(18); weight: Font.Medium } horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { implicitHeight: 52; implicitWidth: 300; color: parent.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent }
            }
            Item { Layout.fillHeight: true }
        }

        // pictures: one slot per folder, like a photo album shelf
        GridView {
            id: albums
            objectName: "pictureAlbums"
            visible: root.albumList && root.kind === "pictures" && root.model.count > 0
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            model: root.albumList && root.kind === "pictures" ? hop.pictureAlbums : []
            readonly property int columns: Math.max(2, Math.floor(width / 260))
            cellWidth: width / columns; cellHeight: cellWidth * 3 / 4 + 52
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: slot
                required property int index
                required property var modelData
                objectName: "pictureAlbum_" + index
                width: albums.cellWidth - 16; height: albums.cellHeight - 8
                hoverEnabled: true
                onClicked: hop.openPictureAlbum(slot.modelData.dir)
                Accessible.name: slot.modelData.name
                background: Item {}
                contentItem: ColumnLayout {
                    spacing: 6
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: width * 3 / 4
                        color: Theme.panel
                        clip: true
                        Image {
                            anchors.fill: parent
                            source: slot.modelData.cover
                            asynchronous: true
                            cache: false
                            fillMode: Image.PreserveAspectCrop
                            sourceSize.width: 520
                            opacity: slot.hovered ? 0.85 : 1.0
                        }
                        Rectangle {
                            anchors { right: parent.right; bottom: parent.bottom; margins: 8 }
                            width: countLabel.implicitWidth + 16; height: 24; radius: 12
                            color: Theme.fade(0.6)
                            Label { id: countLabel; anchors.centerIn: parent; text: slot.modelData.count
                                    color: "white"; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label { visible: !slotEdit.visible; text: slot.modelData.name; Layout.fillWidth: true; elide: Text.ElideRight
                                color: slot.hovered ? Theme.accent : Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                        TextField {
                            id: slotEdit
                            objectName: "pictureAlbumEdit_" + slot.index
                            visible: false
                            Layout.fillWidth: true
                            maximumLength: 60
                            selectByMouse: true
                            color: Theme.text
                            font { family: Theme.font; pixelSize: Theme.fs(15) }
                            onAccepted: { hop.renamePictureAlbum(slot.modelData.dir, text); visible = false }
                            Keys.onEscapePressed: visible = false
                            onActiveFocusChanged: if (!activeFocus) visible = false
                            background: Rectangle { color: Theme.panel; border { width: 2; color: Theme.accent } }
                            EditMenu {}
                        }
                        AbstractButton {
                            id: slotRename
                            objectName: "pictureAlbumRename_" + slot.index
                            visible: (slot.hovered || slotRename.hovered) && !slotEdit.visible && !hop.guest
                            hoverEnabled: true
                            onClicked: { slotEdit.text = slot.modelData.name; slotEdit.visible = true; slotEdit.forceActiveFocus(); slotEdit.selectAll() }
                            Accessible.name: "rename album"
                            contentItem: Label { text: "rename"; color: slotRename.hovered ? Theme.accent : Theme.muted
                                                 font { family: Theme.font; pixelSize: Theme.fs(12); underline: slotRename.hovered } }
                            background: Item {}
                        }
                    }
                }
            }
        }

        // audiobooks, podcasts: the same shelf, one slot per folder
        FolderSlots {
            objectName: "sectionSlots_" + root.kind
            visible: root.albumList && root.kind !== "pictures" && root.model.count > 0
            Layout.fillWidth: true; Layout.fillHeight: true
            slots: root.kind !== "pictures" && root.albumList ? root.slotList : []
            prefix: "sectionSlot_" + root.kind
            aspect: 3 / 4
            onOpened: function (dir) { root.openSlotDir(dir) }
            onRenamed: function (dir, name) { hop.renameSlot(dir, name) }
        }

        // an open album: a grid of thumbnails
        GridView {
            id: grid
            visible: root.albumOpen && root.model.count > 0
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            model: root.albumOpen ? hop.pictureAlbumItems : null
            readonly property int columns: Math.max(2, Math.floor(width / 220))
            cellWidth: width / columns; cellHeight: cellWidth * 3 / 4 + 28
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: tile
                required property int index
                required property string title
                required property string fileUrl
                objectName: "pictureTile_" + index
                width: grid.cellWidth - 12; height: grid.cellHeight - 4
                hoverEnabled: true
                onClicked: root.itemActivated(tile.index)
                Accessible.name: title
                background: Item {}
                contentItem: ColumnLayout {
                    spacing: 4
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: width * 3 / 4
                        color: Theme.panel
                        clip: true
                        Image {
                            anchors.fill: parent
                            source: tile.fileUrl
                            asynchronous: true
                            cache: false
                            fillMode: Image.PreserveAspectCrop
                            sourceSize.width: 440
                            opacity: tile.hovered ? 0.85 : 1.0
                        }
                    }
                    Label { text: tile.title; Layout.fillWidth: true; elide: Text.ElideRight
                            color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                }
            }
        }

        // audiobooks, ebooks, podcasts: a list with progress
        ListView {
            id: list
            visible: root.kind !== "pictures" && root.model.count > 0 && (root.kind === "ebooks" || root.albumOpen)
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            model: root.kind === "ebooks" ? root.model : (root.albumOpen ? hop.sectionSlotItems(root.kind) : null)
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: row
                required property int index
                required property string title
                required property string group
                required property string duration
                required property string sizeText
                required property real progress
                required property bool played
                required property string path
                objectName: "sectionRow_" + root.kind + "_" + index
                width: list.width; height: 64
                hoverEnabled: true
                onClicked: root.itemActivated(root.kind === "ebooks" ? row.index : hop.sectionRow(root.kind, row.path))
                Accessible.name: title
                background: Rectangle { color: row.hovered ? Theme.hover : "transparent" }
                contentItem: ColumnLayout {
                    spacing: 2
                    Item { Layout.preferredHeight: 6 }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: row.title; Layout.fillWidth: true; elide: Text.ElideRight
                                color: row.played ? Theme.muted : Theme.text; font { family: Theme.font; pixelSize: Theme.fs(17) } }
                        AbstractButton {
                            id: shareBtn
                            objectName: "sectionShare_" + root.kind + "_" + row.index
                            visible: root.kind === "ebooks" && !hop.guest && row.hovered && hop.gameMoveTargets().length > 0
                            hoverEnabled: true
                            implicitHeight: 18
                            Accessible.name: "copy or move to another profile"
                            onClicked: hop.requestShare("ebooks", [row.path], row.title)
                            contentItem: Label {
                                text: "share"
                                color: shareBtn.hovered ? Theme.accent : Theme.muted
                                font { family: Theme.font; pixelSize: Theme.fs(12); underline: shareBtn.hovered }
                            }
                            background: Item {}
                        }
                        AbstractButton {
                            id: notesBtn
                            objectName: "sectionNotes_" + root.kind + "_" + row.index
                            visible: root.noteKind !== "" && (row.hovered || root.noteHas(row.path))
                            hoverEnabled: true
                            implicitHeight: 18
                            Accessible.name: "offline notes"
                            onClicked: root.openNotes(row.path, row.title)
                            contentItem: Label {
                                text: root.noteHas(row.path) ? "notes ✎" : "notes"
                                color: notesBtn.hovered ? Theme.accent : Theme.muted
                                font { family: Theme.font; pixelSize: Theme.fs(12); underline: notesBtn.hovered }
                            }
                            background: Item {}
                        }
                        AbstractButton {
                            id: playedBtn
                            objectName: "sectionPlayed_" + root.kind + "_" + row.index
                            visible: (root.kind === "audiobooks" || root.kind === "podcasts") && !hop.guest && (row.hovered || row.played)
                            hoverEnabled: true
                            implicitHeight: 18
                            Accessible.name: row.played ? "mark unplayed" : "mark played"
                            onClicked: hop.toggleItemPlayed(row.path)
                            contentItem: Label {
                                text: row.played ? "played ✓" : "mark played"
                                color: playedBtn.hovered ? Theme.accent : Theme.muted
                                font { family: Theme.font; pixelSize: Theme.fs(12); underline: playedBtn.hovered }
                            }
                            background: Item {}
                        }
                        Label { text: row.duration !== "" ? row.duration : row.sizeText
                                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: row.group; Layout.fillWidth: true; elide: Text.ElideRight
                                color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        Label { visible: row.progress > 0
                                text: Math.round(row.progress * 100) + "%"
                                color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                    }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 2
                        color: Theme.border
                        visible: row.progress > 0
                        Rectangle { width: parent.width * Math.min(1, row.progress); height: parent.height; color: Theme.accent }
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }
    }

    // ---- offline reviews / replies for ebooks, audiobooks and podcasts (a "notes" button on a row opens them) ----
    readonly property string noteKind: kind === "ebooks" ? "ebook" : kind === "audiobooks" ? "audiobook" : kind === "podcasts" ? "podcast" : ""
    property int notesRevision: 0
    Connections { target: hop; function onMediaNotesChanged() { root.notesRevision++ } }
    function noteHas(path) {
        notesRevision
        if (noteKind === "") return false
        const n = hop.mediaNote(noteKind, path)
        return n.reviewScore > 0 || n.reviewStars > 0 || n.reviewRecommend !== "" || n.reviewText !== "" || n.replies.length > 0
    }
    function openNotes(path, title) { notesPopup.itemKey = path; notesPopup.itemTitle = title; notesPopup.open() }
    Popup {
        id: notesPopup
        objectName: "sectionNotesPopup"
        property string itemKey: ""
        property string itemTitle: ""
        modal: true; focus: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 640); height: Math.min(parent.height - 40, 640)
        padding: 14
        background: Rectangle { color: Theme.bg; border { width: 1; color: Theme.border } radius: 6 }
        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Label { text: notesPopup.itemTitle; Layout.fillWidth: true; elide: Text.ElideRight; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(18); weight: Font.DemiBold } }
                AbstractButton {
                    objectName: "sectionNotesClose"
                    implicitWidth: 60; implicitHeight: 28
                    onClicked: notesPopup.close()
                    contentItem: Label { text: "close"; color: Theme.text2; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    background: Item {}
                }
            }
            Flickable {
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true
                contentHeight: notesBody.implicitHeight; contentWidth: width
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                MediaNotes { id: notesBody; width: parent.width - 12; kind: root.noteKind; key: notesPopup.itemKey }
            }
        }
    }
}
