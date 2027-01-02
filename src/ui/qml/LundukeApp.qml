// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Lunduke news, an app inside Hop-tunes: read the headlines and articles of news.lunduke.com (no account, nothing to register), and keep your own
// lists on this computer: articles saved for later, favourites, what you have read, the categories you hide, and an optional read-aloud. Only after
// the person allowed it, only while it is open, and every address goes through the gateway (net/AppNet). Hop-tunes is not made or endorsed by
// Lunduke or his site; the articles are his and are shown here, never saved.
FocusScope {
    id: root
    objectName: "lundukeApp"
    readonly property var lk: hop.lunduke
    readonly property var reader: hop.reader
    property bool allowed: hop.appNetAllowed("lunduke")
    property string page: "list"                  // list | article | options
    readonly property bool phone: Theme.compact
    readonly property bool canRead: !!lk && lk.readAloud && !!reader && reader.available
    signal leave()
    focus: true

    readonly property var hosts: [["news.lunduke.com", "the headlines (the site's public RSS feed) and the articles themselves"]]
    function openArticle(id) { lk.openArticle(id); page = "article" }

    Connections { target: hop; function onAppNetChanged() { root.allowed = hop.appNetAllowed("lunduke") } }
    Later { id: later }
    Component.onCompleted: { if (lk && allowed) lk.open(); later.run(function () { root.forceActiveFocus() }) }
    Component.onDestruction: { if (reader) reader.stop(); if (lk) lk.close() }

    // one step back inside the app (the host asks first); false = nothing to step back from, leave the app
    function goBack() {
        if (page === "article") { if (reader) reader.stop(); lk.closeArticle(); page = "list"; return true }
        if (page === "options") { page = "list"; return true }
        return false
    }

    component Chip: AbstractButton {
        id: ch
        property bool on: false
        hoverEnabled: true; focusPolicy: Qt.NoFocus
        implicitHeight: 30; implicitWidth: lbl.implicitWidth + 24
        background: Rectangle { radius: 15; color: ch.on ? Theme.accent : "transparent"; border { width: ch.on ? 0 : 1; color: ch.hovered ? Theme.text2 : Theme.border } }
        contentItem: Label { id: lbl; text: ch.text; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                             color: ch.on ? Theme.ink : Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) } }
    }
    component Small: Label { color: Theme.dim; wrapMode: Text.WordWrap; Layout.fillWidth: true; font { family: Theme.font; pixelSize: Theme.fs(13) } }

    // ---- not built / not allowed yet ----
    Label {
        visible: !root.lk
        anchors { left: parent.left; right: parent.right; top: parent.top }
        wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(16) }
        text: "lunduke news needs the internet and was left out of this version."
    }
    Flickable {
        objectName: "lkPermission"
        visible: !!root.lk && !root.allowed
        anchors.fill: parent
        contentHeight: permCol.implicitHeight; clip: true; boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: permCol
            width: Math.min(parent.width, 640); spacing: 12
            RowLayout {
                spacing: 16
                Image { source: "qrc:/images/app-tile.png"; sourceSize.width: 160; Layout.preferredWidth: 70; Layout.preferredHeight: 70
                        Image { anchors.centerIn: parent; width: 38; height: 38; source: "qrc:/images/app-lunduke.png"; sourceSize.width: 76 } }
                ColumnLayout {
                    spacing: 2
                    Label { text: "lunduke news wants to use the internet"; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(26); weight: Font.Light } }
                    Label { text: "an app inside hop-tunes · off until you allow it"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                }
            }
            Label { text: "it will only contact this site, and only while this app is open:"; color: Theme.text2; wrapMode: Text.WordWrap; Layout.fillWidth: true
                    font { family: Theme.font; pixelSize: Theme.fs(16) } }
            Repeater {
                model: root.hosts
                delegate: RowLayout {
                    required property var modelData
                    spacing: 12
                    Rectangle { width: 8; height: 8; radius: 4; color: Theme.accent; Layout.alignment: Qt.AlignVCenter }
                    Label { text: modelData[0]; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } Layout.preferredWidth: 200 }
                    Label { text: modelData[1]; color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                }
            }
            Label { text: "what is sent: which story you open, and your internet address, like any visitor. no hop-tunes details, no cookies, no account, no pictures, nothing is kept afterwards. what you save, favourite, read or hide stays in your profile on this computer. this is not made or endorsed by lunduke or his site."
                    color: Theme.text2; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.topMargin: 4
                    font { family: Theme.font; pixelSize: Theme.fs(15) } }
            RowLayout {
                Layout.topMargin: 10; spacing: 12
                PlainButton { objectName: "lkAllow"; text: hop.guest ? "allow for this session" : "allow for this profile"; primary: true
                              onClicked: { hop.setAppNetAllowed("lunduke", true); root.allowed = true; root.lk.open() } }
                PlainButton { objectName: "lkNotNow"; text: "not now"; onClicked: root.leave() }
                Item { Layout.fillWidth: true }
            }
        }
    }

    // ---- the working app ----
    Item {
        anchors.fill: parent
        visible: !!root.lk && root.allowed

        // the headlines and your lists
        ColumnLayout {
            objectName: "lkList"
            anchors.fill: parent; visible: root.page === "list"; spacing: 10
            Flow {
                Layout.fillWidth: true; spacing: 8
                Chip { objectName: "lkView_all"; text: "all"; on: root.lk && root.lk.view === "all"; onClicked: root.lk.view = "all" }
                Chip { objectName: "lkView_unread"; text: "unread" + (root.lk && root.lk.unreadCount > 0 ? " (" + root.lk.unreadCount + ")" : ""); on: root.lk && root.lk.view === "unread"; onClicked: root.lk.view = "unread" }
                Chip { objectName: "lkView_saved"; text: "saved" + (root.lk && root.lk.savedCount > 0 ? " (" + root.lk.savedCount + ")" : ""); on: root.lk && root.lk.view === "saved"; onClicked: root.lk.view = "saved" }
                Chip { objectName: "lkView_favourites"; text: "★ favourites" + (root.lk && root.lk.favouriteCount > 0 ? " (" + root.lk.favouriteCount + ")" : ""); on: root.lk && root.lk.view === "favourites"; onClicked: root.lk.view = "favourites" }
                Item { width: 12; height: 1 }
                PlainButton { objectName: "lkRefresh"; text: "refresh"; implicitHeight: 30; onClicked: root.lk.refresh() }
                PlainButton { objectName: "lkMarkAll"; text: "mark all read"; implicitHeight: 30; visible: !!root.lk && (root.lk.view === "all" || root.lk.view === "unread"); onClicked: root.lk.markAllRead() }
                PlainButton { objectName: "lkOptions"; text: "categories & options"; implicitHeight: 30; onClicked: root.page = "options" }
            }
            Label { objectName: "lkSource"; Layout.fillWidth: true; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                    text: "lunduke news · stories from news.lunduke.com · not made or endorsed by lunduke or his site" }
            Label {
                objectName: "lkMessage"
                visible: !!root.lk && (root.lk.message !== "" || root.lk.loading)
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
                text: root.lk && root.lk.loading ? "loading…" : (root.lk ? root.lk.message : "")
            }
            Label {
                objectName: "lkHidden"
                visible: !!root.lk && root.lk.hiddenCount > 0
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                text: root.lk ? root.lk.hiddenCount + " hidden by the categories you hide" : ""
            }
            Label {
                objectName: "lkEmpty"
                visible: !!root.lk && !root.lk.loading && root.lk.message === "" && root.lk.articles.length === 0
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(14) }
                text: !root.lk ? "" : root.lk.view === "saved" ? "nothing saved yet: press “save for later” on a story."
                    : root.lk.view === "favourites" ? "no favourites yet: press “☆ favourite” on a story."
                    : root.lk.view === "unread" ? "you have read everything that is showing." : "no stories to show."
            }
            ListView {
                id: list
                objectName: "lkArticles"
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true; boundsBehavior: Flickable.StopAtBounds; spacing: 2
                ScrollBar.vertical: ScrollBar {}
                model: root.lk ? root.lk.articles : []
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "lkArticle_" + index
                    width: list.width; height: rowCol.implicitHeight + 16
                    Rectangle { anchors.fill: parent; radius: 6; color: rowArea.containsMouse ? Theme.hover : "transparent" }
                    MouseArea { id: rowArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.openArticle(row.modelData.id) }
                    RowLayout {
                        anchors { fill: parent; margins: 8 }
                        spacing: 10
                        Rectangle { width: 8; height: 8; radius: 4; color: row.modelData.read ? "transparent" : Theme.accent; Layout.alignment: Qt.AlignTop; Layout.topMargin: 7 }
                        ColumnLayout {
                            id: rowCol
                            Layout.fillWidth: true; spacing: 3
                            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: row.modelData.title; color: row.modelData.read ? Theme.muted : Theme.strong
                                    font { family: Theme.font; pixelSize: Theme.fs(17); weight: row.modelData.read ? Font.Normal : Font.Medium } }
                            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: row.modelData.summary !== "" && !root.phone; text: row.modelData.summary; maximumLineCount: 2; elide: Text.ElideRight
                                    color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                            Label { Layout.fillWidth: true; elide: Text.ElideRight; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(12) }
                                    text: row.modelData.published + (row.modelData.categories.length > 0 ? "  ·  " + row.modelData.categories.join(", ") : "") }
                        }
                        Label { visible: row.modelData.favourite; text: "★"; color: Theme.accent; Layout.alignment: Qt.AlignTop; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                        Label { visible: row.modelData.saved; text: "⚑"; color: Theme.text2; Layout.alignment: Qt.AlignTop; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                    }
                }
            }
        }

        // one article
        ColumnLayout {
            objectName: "lkArticlePage"
            anchors.fill: parent; visible: root.page === "article"; spacing: 8
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                PlainButton { objectName: "lkBack"; text: root.phone ? "‹" : "‹ stories"; implicitHeight: 36; Layout.preferredWidth: root.phone ? 44 : -1; Layout.minimumWidth: 0; onClicked: root.goBack() }
                Item { Layout.fillWidth: true }
            }
            Flow {
                Layout.fillWidth: true; spacing: 8
                Chip { objectName: "lkSave"; text: root.lk && root.lk.article.saved ? "⚑ saved" : "save for later"; on: !!root.lk && !!root.lk.article.saved
                       onClicked: root.lk.toggleSaved(root.lk.article.id) }
                Chip { objectName: "lkFavourite"; text: root.lk && root.lk.article.favourite ? "★ favourite" : "☆ favourite"; on: !!root.lk && !!root.lk.article.favourite
                       onClicked: root.lk.toggleFavourite(root.lk.article.id) }
                Chip { objectName: "lkRead"; text: root.lk && root.lk.article.read ? "mark unread" : "mark read"; onClicked: root.lk.setRead(root.lk.article.id, !root.lk.article.read) }
                Chip { objectName: "lkReadAloud"; visible: root.canRead; text: root.reader && root.reader.speaking ? "■ stop reading" : "▶ read aloud"; on: !!root.reader && root.reader.speaking
                       onClicked: { if (root.reader.speaking) root.reader.stop(); else root.reader.speak(root.lk.articleText()) } }
                Chip { objectName: "lkOpenSite"; text: "open on news.lunduke.com"; onClicked: Qt.openUrlExternally(root.lk.article.link) }
            }
            Flickable {
                Layout.fillWidth: true; Layout.fillHeight: true
                contentHeight: body.implicitHeight + 24; clip: true; boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                ColumnLayout {
                    id: body
                    width: Math.min(parent.width - 12, 760); spacing: 12
                    Label { objectName: "lkArticleTitle"; Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.lk ? root.lk.article.title || "" : ""; color: Theme.strong
                            font { family: Theme.font; pixelSize: Theme.fs(26); weight: Font.Light } }
                    Label { Layout.fillWidth: true; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                            text: root.lk && root.lk.article.published ? root.lk.article.published + (root.lk.article.categories.length > 0 ? "  ·  " + root.lk.article.categories.join(", ") : "") : "" }
                    Label { objectName: "lkArticleLoading"; visible: !!root.lk && root.lk.articleLoading; text: "loading…"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                    Label { objectName: "lkArticleError"; visible: !!root.lk && root.lk.articleError !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.lk ? root.lk.articleError : ""
                            color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                    Repeater {
                        model: root.lk && root.lk.article.paragraphs ? root.lk.article.paragraphs : []
                        delegate: Label {
                            required property var modelData
                            Layout.fillWidth: true; wrapMode: Text.WordWrap
                            text: (modelData.kind === "li" ? "•  " : "") + modelData.text
                            color: modelData.kind === "h" ? Theme.strong : Theme.text
                            font { family: Theme.font; pixelSize: Theme.fs(modelData.kind === "h" ? 20 : 17); weight: modelData.kind === "h" ? Font.Medium : Font.Normal }
                            lineHeight: 1.25
                        }
                    }
                    Small { visible: !!root.lk && !root.lk.articleLoading && root.lk.articleError === ""; text: "from news.lunduke.com, shown here and not saved. it is not made or endorsed by lunduke or his site." }
                }
            }
        }

        // categories and options
        Flickable {
            objectName: "lkOptionsPage"
            anchors.fill: parent; visible: root.page === "options"
            contentHeight: optCol.implicitHeight + 20; clip: true; boundsBehavior: Flickable.StopAtBounds
            ColumnLayout {
                id: optCol
                width: Math.min(parent.width, 720); spacing: 10
                RowLayout {
                    spacing: 12; Layout.fillWidth: true
                    PlainButton { objectName: "lkOptionsBack"; text: root.phone ? "‹" : "‹ stories"; implicitHeight: 36; Layout.preferredWidth: root.phone ? 44 : -1; Layout.minimumWidth: 0; onClicked: root.page = "list" }
                    Label { text: "categories & options"; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(24); weight: Font.Light } }
                }
                Small { text: "these lists stay in your hop-tunes profile on this computer: nothing is sent to the site and a guest keeps none." }

                Label { text: "hide categories"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(18) } Layout.topMargin: 6 }
                Small { text: "a story is left out of “all” and “unread” when any of its categories is hidden. saved and favourite stories always show. press a category to hide it, and again to show it." }
                Flow {
                    Layout.fillWidth: true; spacing: 8
                    Repeater {
                        model: root.lk ? root.lk.categories : []
                        delegate: Chip {
                            required property var modelData
                            objectName: "lkCategory_" + modelData.name
                            text: (modelData.hidden ? "hidden: " : "") + modelData.name + (modelData.count > 0 ? "  " + modelData.count : "")
                            on: modelData.hidden
                            onClicked: { if (modelData.hidden) root.lk.showCategory(modelData.name); else root.lk.hideCategory(modelData.name) }
                        }
                    }
                }
                Small { visible: !!root.lk && root.lk.categories.length === 0; text: "the categories appear here once the headlines have loaded." }

                Label { text: "read aloud"; color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(18) } Layout.topMargin: 14 }
                Small { text: "reads an opened story out loud with a speech program that is already installed on this computer. hop-tunes installs no voice, the text goes only to that program, and nothing is sent anywhere. off until you turn it on." }
                RowLayout {
                    spacing: 10
                    Chip { objectName: "lkReadAloudSwitch"; text: root.lk && root.lk.readAloud ? "read aloud: on" : "read aloud: off"; on: !!root.lk && root.lk.readAloud
                           onClicked: root.lk.readAloud = !root.lk.readAloud }
                    Label { objectName: "lkReadAloudEngine"; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
                            text: !root.reader ? "" : root.reader.available ? "using " + root.reader.engine : root.reader.unavailableReason }
                }
            }
        }
    }
}
