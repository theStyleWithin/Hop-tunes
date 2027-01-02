// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

// The fourth way to look at games: recomps. A recomp is a native PC version of a console game that its developers made from the original game
// (you bring your own copy of the game). This page shows the list that the RecompLauncher project publishes, lets you read up on each one and put
// the ones you want on your own list. Your list lives in this profile on this computer, with no account. Nothing is installed or started here:
// a recomp on your list says "not installed yet", and its developer's page is one click away when you are ready.
Item {
    id: root

    signal backToShelf()

    readonly property var rc: hop.recomps
    readonly property bool built: hop.netAppsBuilt && !!rc
    property string section: "library"             // under "my recomps": "library" | "installed"
    property string mineQuery: ""
    property bool favOnly: false                   // only the recomps with the star
    property int mineRev: 0
    function sectionN(sec) { mineRev; return rc ? rc.sectionCount(sec) : 0 }
    readonly property var mineItems: { mineRev; return rc ? rc.shelfItems(section, mineQuery, favOnly) : [] }     // what the bookshelf and the menu show
    readonly property var mineList: {     // the same, as the cards of the covers view want them
        mineRev
        if (!rc) return []
        const q = mineQuery.trim().toLowerCase(), want = section === "installed", all = rc.library, out = []
        for (let i = 0; i < all.length; ++i) {
            const e = all[i]
            if (want && !e.installed) continue
            if (favOnly && !e.favorite) continue
            if (q !== "" && (e.name + " " + (e.game || "") + " " + (e.originName || "") + " " + (e.author || "")).toLowerCase().indexOf(q) < 0) continue
            out.push(e)
        }
        return out
    }
    Connections { target: root.rc; function onLibraryChanged() { root.mineRev++; root.detailRev++ } function onBlocksChanged() { root.mineRev++; root.detailRev++ } function onFavoritesChanged() { root.mineRev++; root.detailRev++ } function onInstallChanged() { root.mineRev++ } }
    property bool blockOpen: false                 // the "block…" panel on a recomp's page
    property var pendingBlock: ({})                // what the person pressed and still has to confirm: {kind, value, n}
    readonly property var bc: { detailRev; mineRev; return openId !== "" && rc ? rc.blockChoices(openId) : ({}) }
    function askBlock(kind, value, n) { pendingBlock = { kind: kind, value: value, n: n } }
    function doBlock() {
        const b = pendingBlock
        pendingBlock = ({}); blockOpen = false
        if (!rc.block(b.kind, b.value)) return
        if (!rc.installInfo(openId).installed) openId = ""      // it is hidden now: back to the lists (an installed one stays in "installed")
    }
    property string tab: "mine"                    // "mine" (your list, works offline) | "all" (the list of recomps)
    property string playProblem: ""                // why "play" did not start it ("" = nothing to say)
    property string openId: ""                     // the recomp whose page is open ("" = the lists)
    property int detailRev: 0
    readonly property var detail: { detailRev; rc ? rc.libraryCount : 0; return openId !== "" && rc ? rc.detail(openId) : ({}) }
    readonly property bool allowed: hop.netAllowedApps.indexOf("recomps") >= 0
    readonly property bool haveList: !!rc && rc.total > 0
    property var inst: ({})
    property var sv: ({})                          // where its saves are and the copies of them (see RecompSaves.h)
    property var rls: ({})                        // the saves RecompLauncher keeps for this recomp, if it has any
    property string savesMessage: ""
    property var steamInfo: ({})                  // what "add to Steam" can do for this recomp (from hop.recompSteamInfo)
    property string steamMessage: ""
    // recomps RecompLauncher already installed: found in its library.json and used where they are (nothing is copied)
    property string adoptMessage: ""
    property bool askLibrary: false                // its library was not found: offer to choose the file
    property string adoptTarget: ""
    function lookForLauncher(target, file) {
        adoptTarget = target
        const r = rc.adoptFromRecompLauncher(target, file || "")
        adoptMessage = r.message
        askLibrary = !r.libraryFound
        refreshInst()
    }
    FileDialog {
        id: artDialog
        title: "choose a picture for this recomp"
        nameFilters: ["pictures (*.png *.jpg *.jpeg *.webp *.bmp)"]
        onAccepted: root.artMessage = root.rc.setCustomArt(root.openId, selectedFile)
    }
    property string artMessage: ""
    FileDialog {
        id: libraryDialog
        title: "choose RecompLauncher's library.json"
        nameFilters: ["RecompLauncher library (library.json)", "all files (*)"]
        onAccepted: root.lookForLauncher(root.adoptTarget, selectedFile.toString())
    }
    function putBack(copy) {      // (a function of the page itself: the row that called it is gone once the list closes)
        const why = rc.restoreSaves(openId, copy)
        savesMessage = why || "put back. what was there before is kept as a copy too."
        showCopies = false
        refreshInst()
    }
    property bool showCopies: false
    function refreshInst() { inst = rc && openId !== "" ? rc.installInfo(openId) : ({}); sv = rc && openId !== "" ? rc.savesInfo(openId) : ({}); rls = rc && openId !== "" && !!inst.installed ? rc.recompLauncherSaves(openId) : ({}); steamInfo = rc && openId !== "" && !!inst.installed ? hop.recompSteamInfo(openId) : ({}) }
    onOpenIdChanged: {
        artMessage = ""; blockOpen = false; pendingBlock = ({})
        playProblem = ""; savesMessage = ""; steamMessage = ""; adoptMessage = ""; askLibrary = false; showCopies = false; refreshInst(); if (openId !== "" && rc && rc.isOpen && inst.installed) rc.checkForUpdate(openId) }
    readonly property bool wide: width > 760
    readonly property real cardW: wide ? 190 : 150

    function openPart() { if (rc && allowed) rc.open() }
    function fmtCount(n) { return n >= 1000000 ? (n / 1000000).toFixed(1) + "M" : (n >= 1000 ? (n / 1000).toFixed(1) + "k" : String(n)) }
    function allow() { hop.setAppNetAllowed("recomps", true); rc.open(); if (!root.haveList) rc.refresh() }

    Component.onCompleted: { if (built) { if (allowed) rc.open(); tab = rc.libraryCount > 0 || !haveList ? "mine" : "all" } }
    Component.onDestruction: { if (built) rc.close() }
    onVisibleChanged: { if (built) { if (visible) openPart(); else rc.close() } }
    Connections { target: root.rc; function onLibraryChanged() { root.detailRev++ } function onListChanged() { root.detailRev++ } function onInstallChanged() { root.refreshInst(); root.detailRev++ } }

    Label {
        visible: !root.built
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 20 }
        wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(16) }
        text: "the recomp list needs the internet to get its list and was left out of this version."
    }

    // ---- the lists ----
    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        visible: root.built && root.openId === ""

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                text: "recomps"; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(26); weight: Font.Light }
            }
            Repeater {
                model: [["mine", "my recomps" + (root.rc ? " (" + root.rc.libraryCount + ")" : "")], ["all", "all recomps" + (root.haveList ? " (" + root.rc.total + ")" : "")]]
                delegate: AbstractButton {
                    id: tb
                    required property var modelData
                    readonly property bool on: root.tab === modelData[0]
                    objectName: "recompTab_" + modelData[0]
                    implicitHeight: 30; leftPadding: 14; rightPadding: 14
                    hoverEnabled: true
                    onClicked: root.tab = modelData[0]
                    Accessible.name: modelData[1]; Accessible.role: Accessible.RadioButton
                    contentItem: Label { text: tb.modelData[1]; color: tb.on ? Theme.ink : (tb.hovered ? Theme.text : Theme.muted); horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                         font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    background: Rectangle { color: tb.on ? Theme.accent : "transparent"; border { width: tb.on ? 0 : 1; color: Theme.borderSoft } }
                }
            }
            Item { Layout.fillWidth: true }
            AbstractButton {
                objectName: "recompsBack"
                hoverEnabled: true
                onClicked: root.backToShelf()
                Accessible.name: "back to my games"
                contentItem: Label { text: "← my games"; color: parent.hovered ? Theme.accent : Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14); underline: parent.hovered } }
                background: Item {}
            }
        }

        Label {
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
            text: "recomps are native PC versions of console games, made by their developers from the original game: you bring your own copy of the game. keep the ones you like in your library, install the ones you want to play, and hop-tunes starts them and keeps their saves. nothing is installed unless you press install. the list comes from the RecompLauncher project (recomplauncher.com); hop-tunes is not made or endorsed by it. your library stays in this profile on this computer, with no account."
        }

        // what is wrong or what is happening
        Label {
            objectName: "recompsMessage"
            visible: text !== ""
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: root.rc ? root.rc.message : ""
            color: Theme.danger; font { family: Theme.font; pixelSize: Theme.fs(14) }
        }

        // ---- my recomps ----
        ColumnLayout {
            visible: root.tab === "mine"
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: 10
            RowLayout {
                Layout.fillWidth: true; spacing: 10
                PlainButton { objectName: "recompsFindLauncher"; text: "find my RecompLauncher recomps"; onClicked: root.lookForLauncher("", "") }
                Label { objectName: "recompsAdoptMessage"; visible: root.adoptMessage !== "" && root.openId === ""; Layout.fillWidth: true; wrapMode: Text.WordWrap
                        color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) }
                        text: root.adoptMessage }
                PlainButton { objectName: "recompsPickLibrary"; visible: root.askLibrary && root.openId === ""; text: "choose library.json…"; onClicked: libraryDialog.open() }
            }
            // library = recomps you picked from the list but have not installed; installed = the ones on this computer. each is shown as covers, a bookshelf or the menu
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Repeater {
                    model: [["library", "library (" + root.sectionN("library") + ")"], ["installed", "installed (" + root.sectionN("installed") + ")"]]
                    delegate: PlainButton {
                        required property var modelData
                        objectName: "recompSection_" + modelData[0]
                        text: modelData[1]
                        primary: root.section === modelData[0]
                        implicitHeight: 34
                        onClicked: root.section = modelData[0]
                    }
                }
                Item { Layout.fillWidth: true }
                Repeater {
                    model: [["covers", "covers"], ["bookshelf", "bookshelf"], ["menu", "menu"]]
                    delegate: PlainButton {
                        required property var modelData
                        objectName: "recompMode_" + modelData[0]
                        text: modelData[1]
                        primary: hop.recompsShelfMode === modelData[0]
                        implicitHeight: 34
                        onClicked: hop.recompsShelfMode = modelData[0]
                    }
                }
            }
            RowLayout {
                visible: root.sectionN(root.section) > 0
                Layout.fillWidth: true; spacing: 10
                TextField {
                    id: mineSearch
                    objectName: "recompsMineSearch"
                    Layout.fillWidth: true; Layout.maximumWidth: 420
                    placeholderText: root.section === "installed" ? "search my installed recomps" : "search my library"
                    color: Theme.text; placeholderTextColor: Theme.dim
                    font { family: Theme.font; pixelSize: Theme.fs(15) }
                    background: Rectangle { color: Theme.panel; border { width: mineSearch.activeFocus ? 2 : 0; color: Theme.accent } }
                    onTextChanged: root.mineQuery = text
                }
                PlainButton { objectName: "recompsFavOnly"; text: root.favOnly ? "★ favorites only" : "☆ favorites"; primary: root.favOnly; implicitHeight: 34
                              enabled: root.favOnly || root.rc.favoriteCount > 0; onClicked: root.favOnly = !root.favOnly }
                Label { objectName: "recompsMineCount"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
                        text: root.mineItems.length + (root.mineItems.length === 1 ? " recomp" : " recomps") }
            }
            ColumnLayout {
                visible: root.sectionN(root.section) === 0
                Layout.fillWidth: true; Layout.topMargin: 20; spacing: 12
                Label { objectName: "recompsMineEmpty"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(30); weight: Font.Light }
                        text: root.section === "installed" ? "nothing installed yet" : "nothing in your library yet" }
                Label {
                    Layout.fillWidth: true; Layout.maximumWidth: 700; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(16) }
                    text: root.section === "installed" ? "install one from your library (open it, press install), or press \"find my RecompLauncher recomps\" to use the ones RecompLauncher already installed."
                          : (root.haveList ? "open \"all recomps\", read up on the ones that catch your eye and press \"add to library\": that keeps them here without installing anything."
                                           : "get the list of recomps once (about 5 MB), then browse it and add the ones you want to your library. it is kept on this computer, so afterwards it works with no connection.")
                }
                PlainButton { objectName: "recompsGoAll"; visible: root.section === "library"; text: root.haveList ? "browse all recomps" : "get the list"; primary: true
                              onClicked: { root.tab = "all" } }
            }
            // covers
            GridView {
                id: mineGrid
                objectName: "recompsMine"
                visible: root.sectionN(root.section) > 0 && hop.recompsShelfMode === "covers"
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true
                cellWidth: root.cardW + 14; cellHeight: root.cardW * 1.5 + 66
                model: root.mineList
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: RecompCard { entry: modelData; onOpened: root.openId = modelData.id }
            }
            // bookshelf
            Label {
                visible: root.sectionN(root.section) > 0 && hop.recompsShelfMode === "bookshelf"
                objectName: "recompsHoverTitle"
                Layout.fillWidth: true; Layout.preferredHeight: Theme.fs(20)
                text: mineBooks.hoverTitle !== "" ? mineBooks.hoverTitle : "pick a spine to open a recomp"
                color: mineBooks.hoverTitle !== "" ? Theme.text : Theme.dim; elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Theme.fs(15) }
            }
            BookShelf {
                id: mineBooks
                pre: "recomp"
                visible: root.sectionN(root.section) > 0 && hop.recompsShelfMode === "bookshelf"
                Layout.fillWidth: true; Layout.fillHeight: true
                items: root.mineItems
                onOpened: function (path) { root.openId = path }
            }
            // the menu: pages of glass tiles, arranged like the games menu
            GamesMenu {
                id: mineMenu
                objectName: "recompsMenu"
                visible: root.sectionN(root.section) > 0 && hop.recompsShelfMode === "menu"
                section: root.section
                query: root.mineQuery
                favOnly: root.favOnly
                Layout.fillWidth: true; Layout.fillHeight: true
                onOpenGame: function (path) { root.openId = path }
            }
        }

        // ---- all recomps ----
        ColumnLayout {
            visible: root.tab === "all"
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: 10

            // no list yet: ask first, then fetch
            ColumnLayout {
                objectName: "recompsGet"
                visible: !root.haveList
                Layout.fillWidth: true; Layout.maximumWidth: 700; spacing: 12; Layout.topMargin: 10
                Label { text: root.allowed ? "get the list of recomps" : "the list of recomps wants to use the internet"; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(26); weight: Font.Light } wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) }
                    text: "it will only contact these two sites, and only while this page is open:"
                }
                Repeater {
                    model: [["recomplauncher.com", "the list of recomps (one file, about 5 MB packed)"], ["recompstore.com", "the cover pictures"]]
                    delegate: RowLayout {
                        required property var modelData
                        spacing: 12
                        Rectangle { width: 8; height: 8; radius: 4; color: Theme.accent; Layout.alignment: Qt.AlignVCenter }
                        Label { text: modelData[0]; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15) } Layout.preferredWidth: 180 }
                        Label { text: modelData[1]; color: Theme.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    }
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) }
                    text: "what is sent: the address asked for and your internet address, like any visitor. no account, no sign-in, no cookies, no hop-tunes details. the list is kept on this computer so you can read it with no connection, and it is fetched again only when you press the button."
                }
                RowLayout {
                    spacing: 12
                    PlainButton { objectName: "recompsAllow"; visible: !root.allowed; text: hop.guest ? "allow for this session" : "allow for this profile"; primary: true; onClicked: { root.allow() } }
                    PlainButton { objectName: "recompsFetch"; visible: root.allowed; enabled: !root.rc.busy; text: root.rc.busy ? "getting the list…" : "get the list"; primary: true
                                  onClicked: { root.rc.open(); root.rc.refresh() } }
                    Item { Layout.fillWidth: true }
                }
            }

            // the list is here
            ColumnLayout {
                visible: root.haveList
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 8
                Flow {
                    Layout.fillWidth: true; spacing: 12
                    TextField {
                        id: recSearch
                        objectName: "recompsSearch"
                        implicitWidth: root.wide ? 260 : 170
                        placeholderText: "search recomps"; placeholderTextColor: Theme.dim
                        color: Theme.text; selectByMouse: true
                        font { family: Theme.font; pixelSize: Theme.fs(15) }
                        text: root.rc.text
                        onTextEdited: root.rc.search(text)
                        Keys.onEscapePressed: { text = ""; root.rc.search("") }
                        Accessible.name: "search the recomps"
                        background: Rectangle { color: Theme.panel; border { width: recSearch.activeFocus ? 2 : 0; color: Theme.accent } }
                        EditMenu {}
                    }
                    Label { objectName: "recompsCount"; text: root.rc.matches + (root.rc.matches === 1 ? " recomp" : " recomps"); color: Theme.muted
                            font { family: Theme.font; pixelSize: Theme.fs(14) } height: recSearch.height; verticalAlignment: Text.AlignVCenter }
                    Repeater {
                        model: [["popular", "most downloaded"], ["new", "newest"], ["name", "a to z"]]
                        delegate: AbstractButton {
                            id: sb
                            required property var modelData
                            readonly property bool on: root.rc.sort === modelData[0]
                            objectName: "recompSort_" + modelData[0]
                            implicitHeight: recSearch.height; leftPadding: 10; rightPadding: 10
                            hoverEnabled: true
                            onClicked: root.rc.setSort(modelData[0])
                            Accessible.name: "sort " + modelData[1]; Accessible.role: Accessible.RadioButton
                            contentItem: Label { text: sb.modelData[1]; color: sb.on ? Theme.ink : (sb.hovered ? Theme.text : Theme.muted); verticalAlignment: Text.AlignVCenter; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                            background: Rectangle { color: sb.on ? Theme.accent : "transparent"; border { width: sb.on ? 0 : 1; color: Theme.borderSoft } }
                        }
                    }
                    AbstractButton {
                        id: sysSw
                        objectName: "recompsOnlyHere"
                        implicitHeight: recSearch.height; leftPadding: 10; rightPadding: 10
                        hoverEnabled: true
                        onClicked: root.rc.setOnlyThisComputer(!root.rc.onlyThisComputer)
                        Accessible.name: "only recomps that run on " + root.rc.system; Accessible.role: Accessible.CheckBox; Accessible.checked: root.rc.onlyThisComputer
                        contentItem: Label { text: (root.rc.onlyThisComputer ? "✓ " : "") + "runs on " + root.rc.system; verticalAlignment: Text.AlignVCenter
                                             color: root.rc.onlyThisComputer ? Theme.ink : (sysSw.hovered ? Theme.text : Theme.muted); font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        background: Rectangle { color: root.rc.onlyThisComputer ? Theme.accent : "transparent"; border { width: root.rc.onlyThisComputer ? 0 : 1; color: Theme.borderSoft } }
                    }
                    AbstractButton {
                        objectName: "recompsRefresh"
                        visible: root.allowed
                        enabled: !root.rc.busy
                        implicitHeight: recSearch.height; leftPadding: 10; rightPadding: 10
                        hoverEnabled: true
                        onClicked: { root.rc.open(); root.rc.refresh() }
                        Accessible.name: "get the list again"
                        contentItem: Label { text: root.rc.busy ? "getting…" : "update the list" + (root.rc.updated !== "" ? " (" + root.rc.updated + ")" : ""); verticalAlignment: Text.AlignVCenter
                                             color: parent.hovered ? Theme.text : Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                        background: Rectangle { color: "transparent"; border { width: 1; color: Theme.borderSoft } }
                    }
                }
                // the consoles
                Flickable {
                    id: originFlick
                    objectName: "recompsOrigins"
                    Layout.fillWidth: true; implicitHeight: 36
                    contentWidth: originRow.implicitWidth; contentHeight: height
                    clip: true; boundsBehavior: Flickable.StopAtBounds
                    Row {
                        id: originRow
                        spacing: 6
                        Repeater {
                            model: [{ id: "", name: "all", count: root.rc.total }].concat(root.rc.origins)
                            delegate: AbstractButton {
                                id: oc
                                required property var modelData
                                readonly property bool on: root.rc.origin === modelData.id
                                objectName: "recompOrigin_" + (modelData.id === "" ? "all" : modelData.id)
                                height: 30; leftPadding: 12; rightPadding: 12
                                hoverEnabled: true
                                onClicked: root.rc.setOrigin(modelData.id)
                                Accessible.name: modelData.name + ", " + modelData.count; Accessible.role: Accessible.RadioButton
                                contentItem: Label { text: oc.modelData.name + " · " + oc.modelData.count; verticalAlignment: Text.AlignVCenter
                                                     color: oc.on ? Theme.ink : (oc.hovered ? Theme.text : Theme.text2); font { family: Theme.font; pixelSize: Theme.fs(13) } }
                                background: Rectangle { radius: 15; color: oc.on ? Theme.accent : "transparent"; border { width: oc.on ? 0 : 1; color: oc.hovered ? Theme.text2 : Theme.border } }
                            }
                        }
                    }
                }
                Label {
                    visible: root.rc.matches === 0
                    objectName: "recompsNoMatch"
                    text: "no recomp matches that"; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(16) }
                }
                GridView {
                    id: allGrid
                    objectName: "recompsAll"
                    Layout.fillWidth: true; Layout.fillHeight: true
                    clip: true
                    cellWidth: root.cardW + 14; cellHeight: root.cardW * 1.5 + 66
                    model: root.rc.results
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    delegate: RecompCard { entry: modelData; onOpened: root.openId = modelData.id }
                    footer: Item {
                        width: allGrid.width; height: root.rc.hasMore ? 60 : 0
                        PlainButton { objectName: "recompsMore"; visible: root.rc.hasMore; anchors.centerIn: parent; text: "show more"; onClicked: root.rc.loadMore() }
                    }
                }
            }
        }
    }

    // ---- one recomp's page: read up on it ----
    Flickable {
        id: page
        objectName: "recompPage"
        anchors.fill: parent
        visible: root.built && root.openId !== ""
        contentHeight: pageCol.implicitHeight + 30
        clip: true; boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Keys.onEscapePressed: root.openId = ""

        ColumnLayout {
            id: pageCol
            width: Math.min(page.width - 20, 900)
            spacing: 12

            AbstractButton {
                objectName: "recompPageBack"
                hoverEnabled: true
                onClicked: root.openId = ""
                Accessible.name: "back to the recomps"
                contentItem: Label { text: "← recomps"; color: parent.hovered ? Theme.accent : Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14); underline: parent.hovered } }
                background: Item {}
            }
            Flow {
                Layout.fillWidth: true; spacing: 22
                Item {
                    width: root.wide ? 220 : 170; height: width * 1.5
                    AlbumArt { anchors.fill: parent; key: root.detail.name || ""; source: root.detail.coverShow || "" }
                }
                ColumnLayout {
                    width: Math.max(220, pageCol.width - (root.wide ? 250 : 200)); spacing: 8
                    Label { objectName: "recompTitle"; Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.detail.name || ""; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(32); weight: Font.Light } }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: !!root.detail.game; text: "from the game: " + (root.detail.game || "") + (root.detail.originName ? " · " + root.detail.originName : ""); color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: !!root.detail.blurb; text: root.detail.blurb || ""; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(16) } }
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
                        text: [root.detail.version ? "version " + root.detail.version : "", root.detail.released ? "released " + root.detail.released : "", root.detail.size ? root.detail.size : "",
                               root.detail.license ? root.detail.license : "", (root.detail.systems && root.detail.systems.length > 0) ? "for " + root.detail.systems.join(", ") : "",
                               root.detail.downloads > 0 ? root.fmtCount(root.detail.downloads) + " downloads" : "", root.detail.stars > 0 ? root.fmtCount(root.detail.stars) + " stars" : ""].filter(function (x) { return x !== "" }).join(" · ")
                    }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: !!root.detail.author; text: "made by " + (root.detail.author || ""); color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    Flow {      // wraps onto a second line on a narrow window instead of running off the edge
                        Layout.fillWidth: true
                        spacing: 12; Layout.topMargin: 6
                        PlainButton { objectName: "recompAdd"; visible: !root.detail.added && (root.rc.total > 0); text: "add to library"; primary: true
                                      onClicked: { root.rc.add(root.openId) } }
                        // the install button: big and always there until it is installed (the reason is written when it cannot work)
                        PlainButton { objectName: "recompInstall"; visible: !root.inst.installed && !root.inst.needsConfirm && (root.rc.total > 0 || !!root.detail.added)
                                      height: 52; width: Math.max(220, implicitWidth)
                                      primary: true
                                      enabled: !root.inst.busy && !root.rc.busy && !!root.inst.canInstall
                                      text: root.inst.busy ? "looking…"
                                            : (!root.inst.canInstall ? "install (not in a guest session)" : (root.allowed ? "install…" : "allow and install…"))
                                      onClicked: { if (!root.allowed) { hop.setAppNetAllowed("recomps", true); root.rc.open() } root.rc.showBuilds(root.openId) } }
                        PlainButton { objectName: "recompFindLauncher"; visible: !root.inst.installed
                                      height: 52
                                      text: "use my RecompLauncher install"
                                      onClicked: root.lookForLauncher(root.openId, "") }
                        PlainButton { objectName: "recompInstallAnyway"; visible: !!root.inst.needsConfirm; text: "install anyway"; primary: true
                                      onClicked: root.rc.installAnyway(root.openId) }
                        // starting it: the recomp builds itself from your own copy of the game the first time (it asks for the file in its own window)
                        PlainButton { objectName: "recompPlay"; visible: !!root.inst.installed
                                      height: 52; width: Math.max(220, implicitWidth)
                                      primary: true; enabled: !root.inst.busy; text: "play"
                                      onClicked: root.playProblem = hop.launchRecomp(root.openId) }
                        PlainButton { objectName: "recompOtherBuild"; visible: !!root.inst.installed; enabled: !root.inst.busy && root.allowed; text: "get another build"
                                      onClicked: root.rc.showBuilds(root.openId) }
                        // this game on its own in Steam (not Hop-tunes itself: that is settings > games > steam)
                        PlainButton { objectName: "recompAddToSteam"; visible: !!root.inst.installed; enabled: !root.inst.busy && !!root.steamInfo.available && !root.steamInfo.inSteam
                                      text: "add to Steam"
                                      onClicked: { root.steamMessage = hop.addRecompToSteam(root.openId); root.refreshInst() } }
                        PlainButton { objectName: "recompUpdate"; visible: !!root.inst.update; enabled: !root.inst.busy; text: "update to " + root.inst.latest; primary: true
                                      onClicked: root.rc.install(root.openId) }
                        PlainButton { objectName: "recompCheck"; visible: !!root.inst.installed && !root.inst.update; enabled: !root.inst.busy && root.allowed; text: "check for an update"
                                      onClicked: root.rc.checkForUpdate(root.openId) }
                        PlainButton { objectName: "recompUninstall"; visible: !!root.inst.installed; enabled: !root.inst.busy; text: "uninstall"; danger: true
                                      onClicked: { root.rc.uninstall(root.openId); root.detailRev++ } }
                        PlainButton { objectName: "recompRemove"; visible: !!root.detail.added && !root.inst.installed; text: "take out of library"; onClicked: { root.rc.remove(root.openId); if (root.tab === "mine") root.openId = "" } }
                        PlainButton { objectName: "recompDeveloper"; visible: !!root.detail.repoUrl; text: "developer's page"; onClicked: Qt.openUrlExternally(root.detail.repoUrl) }
                        PlainButton { objectName: "recompArt"; visible: !!root.detail.added; text: "use my own picture…"; onClicked: artDialog.open() }
                        PlainButton { objectName: "recompFavorite"; text: root.detail.favorite ? "★ favorite" : "☆ favorite"; primary: !!root.detail.favorite
                                      onClicked: root.rc.setFavorite(root.openId, !root.detail.favorite) }
                        RatingChip { objectName: "recompRating"; kind: "recomp"; key: root.openId; implicitHeight: 40 }
                        PlainButton { objectName: "recompBlock"; text: root.blockOpen ? "close block options" : "block…"; onClicked: { root.blockOpen = !root.blockOpen; root.pendingBlock = ({}) } }
                        PlainButton { objectName: "recompArtClear"; visible: !!root.detail.added && root.rc.hasCustomArt(root.openId); text: "back to the original picture"
                                      onClicked: root.rc.clearCustomArt(root.openId) }
                    }
                    Label { objectName: "recompSteamNote"; visible: !!root.inst.installed && root.steamMessage === ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) }
                            text: root.steamInfo.inSteam ? "this game is in your Steam library on its own. remove it there if you no longer want it."
                                  : root.steamInfo.available && root.steamInfo.fromRecompLauncher > 0 ? "Steam already has this game from RecompLauncher. \"add to Steam\" points that entry at hop-tunes instead of adding a second one: it keeps its pictures, its place in your library and its play time. a copy of Steam's shortcuts file as it was is kept next to it."
                                  : root.steamInfo.available ? "\"add to Steam\" puts only this game in Steam as its own non-Steam game (it starts the recomp directly, without opening hop-tunes). it is not the same as settings > games > steam, which adds hop-tunes itself. if you added this game to Steam from another launcher before and it is not found here, remove that old shortcut in Steam so you do not have two."
                                  : (root.steamInfo.why || "") }
                    Label { objectName: "recompSteamMessage"; visible: root.steamMessage !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) }
                            text: root.steamMessage }
                    Label { objectName: "recompInstallNeedsAllow"; visible: !!root.inst.canInstall && !!root.detail.installable && !root.allowed && !root.inst.installed; Layout.fillWidth: true; wrapMode: Text.WordWrap
                            color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                            text: "\"allow and install\" lets this part use the internet (you can turn it off in settings > apps > recomps): it asks GitHub, the developer's own release page, for the newest release, downloads the file for this computer and checks it." }
                    Label { objectName: "recompAdoptMessage"; visible: root.adoptMessage !== "" && !root.inst.installed; Layout.fillWidth: true; wrapMode: Text.WordWrap
                            color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                            text: root.adoptMessage + " (only the list of what it installed is read: no accounts, no settings, nothing is copied or sent.)" }
                    PlainButton { objectName: "recompPickLibrary"; visible: root.askLibrary && !root.inst.installed; text: "choose library.json…"
                                  onClicked: libraryDialog.open() }
                    Label { objectName: "recompInstallState"; Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: text !== ""
                            color: root.inst.status === "error" ? Theme.danger : Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                            text: root.inst.message || (root.inst.installed ? "installed: " + root.inst.tag + (root.inst.verified ? " (checked against its checksum)" : "") : "") }
                    // the files of the newest release to pick from: AppImage, a zip for Windows ...
                    ColumnLayout {
                        id: builds
                        objectName: "recompBuilds"
                        visible: root.inst.status === "choose" && !!root.inst.choices && root.inst.choices.length > 0
                        Layout.fillWidth: true; spacing: 6
                        Label { text: "choose what to install"; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(18) } }
                        Repeater {
                            model: root.inst.choices || []
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                objectName: "recompBuild_" + index
                                Layout.fillWidth: true
                                implicitHeight: buildRow.implicitHeight + 16
                                color: modelData.recommended ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.12) : Theme.panel
                                border { width: modelData.recommended ? 1 : 0; color: Theme.accent }
                                RowLayout {
                                    id: buildRow
                                    anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 10 }
                                    spacing: 12
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 2
                                        Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: modelData.name; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(15); weight: Font.Medium } }
                                        Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
                                                text: [modelData.recommended ? "recommended for this computer" : "", modelData.system !== "" ? modelData.system : "", modelData.sizeText,
                                                       modelData.checksum ? "checksum known" : "no checksum", modelData.note].filter(function (x) { return x !== "" }).join(" · ")
                                                color: modelData.recommended ? Theme.accent : Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(12) } }
                                    }
                                    PlainButton { objectName: "recompBuildInstall_" + index; text: "install this"; primary: modelData.recommended; enabled: modelData.installable && !root.inst.busy
                                                  onClicked: root.rc.installBuild(root.openId, modelData.name) }
                                }
                            }
                        }
                    }
                    Label { objectName: "recompNotInstalled"; visible: !!root.detail.added && !root.inst.installed; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                            text: "in your library · not installed." + (root.inst.canInstall && root.detail.installable ? " \"install\" downloads the developer's own release from GitHub for this computer and checks it. after that, \"play\" starts it and the recomp builds itself from your own copy of the game the first time." : "") }
                    Label { objectName: "recompInstalledNote"; visible: !!root.inst.installed; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                            text: (root.inst.adopted ? "installed by RecompLauncher, used where it is: " : "kept in ") + (root.inst.folder || "") + (root.inst.adopted ? ". hop-tunes never deletes that folder (uninstall only forgets it)." : ".") + " \"play\" starts it. the first time, the recomp asks for your own copy of the game (your dump) in its own window and builds itself from it: hop-tunes never reads or copies that file." }
                    // saves: where they are (only what the recomp's own release says), a folder button, and local copies
                    ColumnLayout {
                        objectName: "recompSaves"
                        visible: !!root.inst.installed || !!root.sv.hasData
                        Layout.fillWidth: true; spacing: 6
                        Label { text: "saves"; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(18) } }
                        Label { objectName: "recompSavesWhere"; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) }
                                text: !root.inst.installed ? "this recomp is not installed, but what it saved stays in " + (root.sv.dataFolder || "") + " (and any copies you made)."
                                      : (root.sv.known ? "it keeps its saves in: " + (root.sv.places || []).map(function (p) { return p.path + " (" + p.text + ")" }).join("; ")
                                                       : "this recomp does not say where it saves, so hop-tunes does not guess. hop-tunes gave it this folder for everything it writes: " + (root.sv.dataFolder || "")) }
                        Label { objectName: "recompLauncherSavesNote"; visible: !!root.rls.text; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) }
                                text: root.rls.text || "" }
                        Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(12) }
                                text: "that folder and your copies stay when you update or uninstall. nothing is uploaded: there is no cloud and no account." }
                        Flow {
                            Layout.fillWidth: true; spacing: 8
                            PlainButton { objectName: "recompOpenSaves"; visible: !!root.inst.installed; text: "open saves folder"
                                          onClicked: root.savesMessage = hop.openRecompFolder(root.openId, "saves") }
                            PlainButton { objectName: "recompBackUp"; visible: !!root.inst.installed; enabled: !!root.sv.canBackUp; text: "back up saves now"
                                          onClicked: { root.savesMessage = rc.backUpSaves(root.openId) || "copied. the newest 10 copies are kept."; root.refreshInst() } }
                            PlainButton { objectName: "recompBringSaves"; visible: !!root.rls.available; text: "bring my RecompLauncher saves"
                                          onClicked: { root.savesMessage = rc.importRecompLauncherSaves(root.openId); root.refreshInst() } }
                            PlainButton { objectName: "recompRestore"; visible: !!root.inst.installed && (root.sv.backups || []).length > 0; text: root.showCopies ? "hide copies" : "restore a copy…"
                                          onClicked: root.showCopies = !root.showCopies }
                            PlainButton { objectName: "recompDeleteSaves"; visible: !root.inst.installed && !!root.sv.hasData; danger: true; text: "delete saves and copies"
                                          onClicked: { root.savesMessage = rc.deleteSaveData(root.openId); root.refreshInst() } }
                        }
                        Repeater {
                            model: root.showCopies ? (root.sv.backups || []) : []
                            delegate: RowLayout {
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true; spacing: 10
                                Label { Layout.fillWidth: true; text: modelData.when + " · " + modelData.sizeText; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                                PlainButton { objectName: "recompRestoreCopy_" + index; text: "put this back"
                                              onClicked: root.putBack(modelData.name) }
                            }
                        }
                        Label { objectName: "recompSavesMessage"; visible: root.savesMessage !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) }
                                text: root.savesMessage }
                    }
                    // ---- block: the person decides what they do not want to see. nothing is filtered for them ----
                    ColumnLayout {
                        objectName: "recompBlockPanel"
                        visible: root.blockOpen
                        Layout.fillWidth: true; spacing: 8
                        Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(14) }
                                text: "hide what you do not want to see. recomps you have installed are never hidden, and you can undo any block in settings > games > recomps." }
                        Flow {
                            Layout.fillWidth: true; spacing: 8
                            PlainButton { objectName: "recompBlockGame"; text: "block this game"; enabled: !root.bc.gameBlocked; onClicked: root.askBlock("game", root.openId, 1) }
                            PlainButton { objectName: "recompBlockDeveloper"; visible: !!root.bc.developer && !root.bc.developerBlocked
                                          text: "block developer " + root.bc.developer + " (" + root.bc.developerHides + ")"
                                          onClicked: root.askBlock("developer", root.bc.developer, root.bc.developerHides) }
                            PlainButton { objectName: "recompBlockSeries"; visible: !!root.bc.series && !root.bc.seriesBlocked
                                          text: "block series " + root.bc.series + " (" + root.bc.seriesHides + ")"
                                          onClicked: root.askBlock("series", root.bc.series, root.bc.seriesHides) }
                        }
                        Label { visible: (root.bc.tags || []).length > 0; text: "block a tag:"; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                        Flow {
                            Layout.fillWidth: true; spacing: 6
                            Repeater {
                                model: root.bc.tags || []
                                delegate: PlainButton {
                                    required property var modelData
                                    required property int index
                                    objectName: "recompBlockTag_" + index
                                    enabled: !modelData.blocked
                                    implicitHeight: 32
                                    text: modelData.value + " (" + modelData.hides + ")"
                                    onClicked: root.askBlock("tag", modelData.value, modelData.hides)
                                }
                            }
                        }
                        ColumnLayout {
                            visible: !!root.pendingBlock.kind
                            Layout.fillWidth: true; spacing: 6
                            Label {
                                objectName: "recompBlockWarn"
                                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.danger; font { family: Theme.font; pixelSize: Theme.fs(14) }
                                text: !root.pendingBlock.kind ? "" :
                                      root.pendingBlock.kind === "game" ? "block this game? it will be hidden from the lists and your library."
                                      : root.pendingBlock.kind === "tag" ? "block the tag \"" + root.pendingBlock.value + "\"? that hides " + root.pendingBlock.n + " recomps that carry it, some of which you might like."
                                      : "block " + root.pendingBlock.kind + " \"" + root.pendingBlock.value + "\"? that hides all " + root.pendingBlock.n + " of their recomps, including any you might like. be careful with this."
                            }
                            RowLayout {
                                spacing: 8
                                PlainButton { objectName: "recompBlockConfirm"; text: "yes, block"; danger: true; onClicked: root.doBlock() }
                                PlainButton { objectName: "recompBlockCancel"; text: "cancel"; onClicked: root.pendingBlock = ({}) }
                            }
                        }
                    }
                    Label { objectName: "recompArtMessage"; visible: root.artMessage !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.danger; text: root.artMessage; font { family: Theme.font; pixelSize: Theme.fs(14) } }
                    Label { objectName: "recompPlayProblem"; visible: root.playProblem !== ""; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.danger; font { family: Theme.font; pixelSize: Theme.fs(14) }
                            text: root.playProblem }
                }
            }
            Repeater {
                model: [["what you need", root.detail.needs || ""], ["about", root.detail.description || ""],
                        ["about the original game", root.detail.aboutSummary || ""], ["credits", root.detail.credits || ""]]
                delegate: ColumnLayout {
                    required property var modelData
                    visible: modelData[1] !== ""
                    Layout.fillWidth: true; spacing: 4
                    Label { text: modelData[0]; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(18) } }
                    Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: modelData[1]; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } textFormat: Text.PlainText }
                }
            }
            ColumnLayout {
                visible: !!root.detail.features && root.detail.features.length > 0
                Layout.fillWidth: true; spacing: 4
                Label { text: "features"; color: Theme.strong; font { family: Theme.font; pixelSize: Theme.fs(18) } }
                Repeater {
                    model: root.detail.features || []
                    delegate: Label { required property string modelData; Layout.fillWidth: true; wrapMode: Text.WordWrap; text: "• " + modelData; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(15) } }
                }
            }
            Flow {
                visible: !!root.detail.tags && root.detail.tags.length > 0
                Layout.fillWidth: true; spacing: 6
                Repeater {
                    model: root.detail.tags || []
                    delegate: Rectangle {
                        required property string modelData
                        height: 26; width: tl.implicitWidth + 20; radius: 13; color: "transparent"; border { width: 1; color: Theme.border }
                        Label { id: tl; anchors.centerIn: parent; text: parent.modelData; color: Theme.text2; font { family: Theme.font; pixelSize: Theme.fs(13) } }
                    }
                }
            }
            MediaNotes {   // offline reviews and replies, the same as for a game: yours alone, kept in this profile on this computer, never posted
                objectName: "recompNotes"
                Layout.fillWidth: true
                kind: "recomp"
                key: root.openId
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.dim; font { family: Theme.font; pixelSize: Theme.fs(12) }
                visible: !!root.detail.aboutDeveloper || !!root.detail.aboutPublisher
                text: "the original game: " + [root.detail.aboutDeveloper, root.detail.aboutPublisher].filter(function (x) { return !!x }).join(" / ") + (root.detail.aboutReleased ? " · " + root.detail.aboutReleased : "")
            }
        }
    }

    // one recomp on a card
    component RecompCard: Item {
        id: card
        property var entry: ({})
        property int nrev: 0
        Connections { target: hop; function onMediaNotesChanged() { card.nrev++ } }
        signal opened()
        width: root.cardW + 14; height: root.cardW * 1.5 + 66
        objectName: "recompCard_" + (entry.id || "")
        Accessible.name: (entry.name || "") + (entry.added ? ", in your library" : "")
        Accessible.role: Accessible.Button
        Accessible.onPressAction: card.opened()
        activeFocusOnTab: true
        Keys.onReturnPressed: card.opened()
        Rectangle {
            x: 7; y: 4; width: root.cardW; height: parent.height - 8
            color: ma.containsMouse ? Theme.hover : Theme.panel
            border { width: card.activeFocus ? 2 : 0; color: Theme.accent }
            ColumnLayout {
                anchors.fill: parent; spacing: 4
                Item {
                    Layout.fillWidth: true; Layout.preferredHeight: root.cardW * 1.5 - 20
                    AlbumArt { anchors.fill: parent; key: card.entry.name || ""; source: card.entry.coverShow || "" }
                    Label { visible: !!card.entry.favorite; objectName: "recompCardStar_" + (card.entry.id || ""); text: "★"; color: Theme.accent
                            anchors { left: parent.left; top: parent.top; margins: 6 }
                            style: Text.Outline; styleColor: "#cc000000"; font { family: Theme.font; pixelSize: Theme.fs(22) } }
                    Rectangle {
                        visible: !!card.entry.added || !!card.entry.installed
                        anchors { right: parent.right; top: parent.top; margins: 6 }
                        color: Theme.accent; width: addedLbl.implicitWidth + 12; height: 22
                        Label { id: addedLbl; anchors.centerIn: parent; text: card.entry.installed ? "installed" : "in my library"; color: Theme.ink; font { family: Theme.font; pixelSize: Theme.fs(11); weight: Font.Medium } }
                    }
                }
                Label { Layout.fillWidth: true; Layout.leftMargin: 8; Layout.rightMargin: 8; elide: Text.ElideRight; maximumLineCount: 1; text: card.entry.name || ""; color: Theme.text; font { family: Theme.font; pixelSize: Theme.fs(14); weight: Font.Medium } }
                Label { objectName: "recompCardRating_" + (card.entry.id || ""); visible: text !== ""; Layout.fillWidth: true; Layout.leftMargin: 8; Layout.rightMargin: 8; elide: Text.ElideRight
                        color: Theme.accent; font { family: Theme.font; pixelSize: Theme.fs(12) }
                        text: { card.nrev; const n = hop.mediaNote("recomp", card.entry.id || ""); const st = n.reviewStars || 0, sc = n.reviewScore || 0
                                return (st > 0 ? "★ " + st : "") + (st > 0 && sc > 0 ? " · " : "") + (sc > 0 ? sc + "/10" : "") } }
                Label { Layout.fillWidth: true; Layout.leftMargin: 8; Layout.rightMargin: 8; Layout.bottomMargin: 4; elide: Text.ElideRight; maximumLineCount: 1
                        text: (card.entry.originName || "") + (card.entry.game ? " · " + card.entry.game : ""); color: Theme.muted; font { family: Theme.font; pixelSize: Theme.fs(12) } }
            }
            MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; onClicked: card.opened() }
        }
    }
}
