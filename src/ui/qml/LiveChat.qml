// SPDX-License-Identifier: LicenseRef-REE-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "ChatGen.js" as Gen

// A pretend live chat for a video. Nothing is streamed and nobody in it is real: the chatters are
// calculated from (this video, the second you are at) by ChatGen.js, so seeking just recalculates
// it, and they use the details you filled in on the movie's page. What you type appears in the chat
// and a chatter or two answers it. Nothing here is saved.
Item {
    id: root
    Later { id: later }

    property string seed: ""           // identifies the video: the same video always gives the same chat
    property var info: ({})            // the movie's page (hop.videoPlayerInfo)
    property real position: 0          // milliseconds into the video
    property real duration: 0
    property string look: "clean"      // "clean" | "lively"
    property bool overlay: false       // drawn over a fullscreen picture: see-through, white text
    readonly property string me: (hop.profile && hop.profile.name) ? hop.profile.name.toLowerCase().replace(/[^a-z0-9_]/g, "").slice(0, 15) || "you" : "you"

    readonly property var ctx: Gen.context(info, duration)
    readonly property color fg: overlay ? "#f4f4f6" : Theme.text
    readonly property color dim: overlay ? "#bdbdc6" : Theme.muted
    readonly property bool lively: look === "lively"

    property real lastAt: -1
    property int nonce: 0
    property var pending: []           // answers waiting for their moment: [{due, name, color, badge, parts}]
    property real lastSent: 0
    property bool following: true        // stay on the newest message until the user scrolls up
    property var recent: []            // the last lines said in this chat (pretend chatters and the person), for Notesy to read: [{name, text}]
    property int aiSaid: 0             // how many lines Notesy has written here (tests)
    property real paceScale: 1         // tests shorten her pace
    property real notesyLast: Date.now()        // when she last spoke: her own pace limit (the pretend chatters have none)
    property int seenCount: 0          // lines said since she last looked
    readonly property var gapMs: [0, 60000, 30000, 15000, 8000]     // by settings > AI > how often
    property int quickId: 0            // the line Notesy is writing (0: none)
    readonly property bool notesyHere: typeof hop !== "undefined" && hop.notesyInChat && !!hop.notesy
    signal leaveRequested()            // esc in the chat box: hand the keys back to the player

    ListModel { id: msgs }

    // ---- rich text for one message ---------------------------------------------------------------
    readonly property var glyph: ({ smile: ":)", laugh: ":D", wow: ":O", heart: "<3", fire: "!!", clap: "+1", gg: "GG", cry: ";_;" })
    readonly property var emoteColor: ({ smile: "#ffd166", laugh: "#ffb347", wow: "#7bdff2", heart: "#ff7aa2", fire: "#ff8c42", clap: "#b8f2a0", gg: "#c3a6ff", cry: "#8ecae6" })

    function chip(text, bg) {
        return '<span style="background-color:' + bg + '; color:#101014;"><b>&nbsp;' + text + '&nbsp;</b></span>&nbsp;'
    }
    function emoteHtml(name) {
        const g = Gen.esc(glyph[name] || name), c = emoteColor[name] || "#cccccc"
        return lively ? '<span style="background-color:' + c + '; color:#101014;"><b>&nbsp;' + g + '&nbsp;</b></span>'
                      : '<font color="' + c + '"><b>' + g + '</b></font>'
    }
    function htmlOf(partsJson, kind, name, color, badge, mine) {
        const ps = JSON.parse(partsJson)
        let body = ""
        for (let i = 0; i < ps.length; i++) {
            const p = ps[i]
            if (p.t === "emote") body += emoteHtml(p.v)
            else if (p.t === "mention") body += '<font color="' + Theme.accent + '"><b>' + Gen.esc(p.v) + '</b></font>'
            else body += Gen.esc(p.v)
        }
        if (kind === "notice") return '<i>' + body + '</i>'
        let head = ""
        if (lively) {
            if (mine) head += chip("MEMBER", Theme.accent)      // whoever types here is a member: nobody pays for a pretend stream
            else if (badge === "mod") head += chip("MOD", "#3fb950")
            else if (badge === "vip") head += chip("VIP", "#b388ff")
            else if (badge === "member") head += chip("MEMBER", Theme.accent)
            else if (badge === "ai") head += chip("AI", "#ff8fb8")
        } else if (mine) head += '<font color="' + dim + '">(member) </font>'
        else if (badge === "ai") head += '<font color="' + dim + '">(ai) </font>'
        else if (badge === "mod") head += '<font color="' + dim + '">(mod) </font>'
        head += '<font color="' + (mine ? Theme.accent : color) + '"><b>' + Gen.esc(name) + '</b></font>' + (lively ? ': ' : '&nbsp;&nbsp;')
        return head + body
    }

    // ---- filling the list ---------------------------------------------------------------------------
    function append(m) {
        if ((m.kind || "chat") !== "notice") {
            let plain = ""
            for (let i = 0; i < m.parts.length; i++) plain += m.parts[i].t === "emote" ? ":" + m.parts[i].v + ":" : m.parts[i].v
            const r = recent.slice(-7); r.push({ name: m.name, text: plain.slice(0, 120) }); recent = r
            if (!m.me && m.badge !== "ai") seenCount++
        }
        const stick = following || msgs.count === 0
        msgs.append({ mid: m.id || ("u" + Date.now()), kind: m.kind || "chat", name: m.name, color: m.color || "#cccccc",
                      badge: m.badge || "", mine: !!m.me, partsJson: JSON.stringify(m.parts) })
        while (msgs.count > 120) msgs.remove(0)
        if (stick) later.run(function () { view.positionViewAtEnd() })
    }
    // Everything said between lastAt and now, from the schedule for this video.
    function fillTo(posMs) {
        const from = Math.floor(Math.max(0, lastAt) / 1000), to = Math.floor(posMs / 1000)
        for (let s = from; s <= to; s++) {
            const list = Gen.messagesAt(seed, s, ctx)
            for (let i = 0; i < list.length; i++) if (list[i].at > lastAt && list[i].at <= posMs) append(list[i])
        }
        lastAt = posMs
    }
    function rebuild(posMs) {
        msgs.clear()
        lastAt = Math.max(0, posMs - 45000)
        fillTo(posMs)
    }
    function tick() {
        if (seed === "") return
        const p = position
        // A seek (backwards, or a long way forwards) starts the visible chat afresh from that moment.
        if (lastAt < 0 || p < lastAt - 600 || p - lastAt > 6000) rebuild(p)
        else if (p > lastAt) fillTo(p)
        // Answers whose moment has come.
        const now = Date.now()
        chime(now)
        const keep = []
        for (let i = 0; i < pending.length; i++) {
            if (pending[i].due <= now) append({ name: pending[i].name, color: pending[i].color, badge: pending[i].badge, parts: pending[i].parts })
            else keep.push(pending[i])
        }
        pending = keep
    }
    onSeedChanged: { lastAt = -1; pending = []; msgs.clear(); if (quickId !== 0 && notesyHere) { hop.notesy.cancelQuick(); quickId = 0 } }

    // for tests: the badge of the newest message, and whether it is the user's
    function lastBadge() { return msgs.count > 0 ? msgs.get(msgs.count - 1).badge : "" }
    function countBadge(b) { let n = 0; for (let i = 0; i < msgs.count; i++) if (msgs.get(i).badge === b) n++; return n }
    function lastIsMine() { return msgs.count > 0 && msgs.get(msgs.count - 1).mine }
    function lastHtml() { if (msgs.count === 0) return ""; const m = msgs.get(msgs.count - 1); return htmlOf(m.partsJson, m.kind, m.name, m.color, m.badge, m.mine) }

    function send(text) {
        const t = text.trim().slice(0, 160)
        const now = Date.now()
        if (t === "" || now - lastSent < 1200) return false   // slow mode, like a real stream
        lastSent = now
        append({ name: me, color: Theme.accent, me: true, badge: "member", parts: Gen.parts(t) })
        const answers = Gen.replies(seed, me, t, nonce++, ctx)
        const list = pending.slice()
        for (let i = 0; i < answers.length; i++)
            list.push({ due: now + answers[i].delayMs, name: answers[i].name, color: answers[i].color, badge: answers[i].badge, parts: answers[i].parts })
        pending = list
        askNotesy(t)
        return true
    }

    // What Notesy is told about the screen: only what the page says (nothing is invented from the title alone).
    function sceneText() {
        const bits = []
        if (ctx.title) bits.push((ctx.music ? "the song \"" : "\"") + ctx.title + "\"")
        if (ctx.album) bits.push("album " + ctx.album)
        if (ctx.year) bits.push(ctx.year)
        if (ctx.genres.length) bits.push(ctx.genres.slice(0, 3).join(", "))
        if (ctx.directors.length) bits.push("directed by " + ctx.directors.slice(0, 2).join(", "))
        if (ctx.actors.length) bits.push(ctx.music ? "by " + ctx.actors[0] : "with " + ctx.actors.slice(0, 4).join(", "))
        if (ctx.tagline) bits.push(ctx.tagline)
        return bits.length ? "a " + (ctx.music ? "song" : "video") + " is playing: " + bits.join("; ") : ""
    }
    // Notesy joins the chat only when the person chose that in settings > AI; she answers once, marked AI, a little after the scripted chatters.
    function askNotesy(t) {
        if (!notesyHere || quickId !== 0) return
        const id = hop.notesy.quick(sceneText(), t)
        if (id > 0) { quickId = id; notesyLast = Date.now(); seenCount = 0 }
    }
    // On her own: she reads the last lines and joins in, but never faster than the pace chosen in settings > AI.
    function notesyMaySpeak(now) {
        const rate = hop.notesyChatRate
        return notesyHere && rate > 0 && quickId === 0 && seenCount >= 2 && now - notesyLast >= gapMs[rate] * paceScale && !hop.notesy.busy
    }
    function chime(now) {
        if (!notesyMaySpeak(now)) return
        let t = "The chat so far:\n"
        for (let i = 0; i < recent.length; i++) t += recent[i].name + ": " + recent[i].text + "\n"
        t += "Say one short line to the chat, reacting to what they said."
        const id = hop.notesy.quick(sceneText(), t)
        if (id > 0) { quickId = id; notesyLast = now; seenCount = 0 }
    }
    Connections {
        target: root.notesyHere ? hop.notesy : null
        function onQuickDone(id, text, error) {
            if (id !== root.quickId) return
            root.quickId = 0
            if (error !== "" || text === "") return
            root.notesyLast = Date.now()
            root.aiSaid++
            root.append({ name: "notesy", color: "#ff8fb8", badge: "ai", parts: Gen.parts(text) })
        }
    }

    Timer { interval: 250; repeat: true; running: root.visible; onTriggered: root.tick() }

    // ---- looks ------------------------------------------------------------------------------------------
    Rectangle {
        anchors.fill: parent
        color: root.overlay ? "#a0000000" : (root.lively ? Theme.bgDeep : Theme.panel)
        radius: root.overlay ? 8 : 0
        border { width: root.lively && !root.overlay ? 1 : 0; color: Theme.borderSoft }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 0
        spacing: 0

        // header
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            color: root.lively ? (root.overlay ? "#40ffffff" : Theme.panel) : "transparent"
            RowLayout {
                anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
                Rectangle { visible: root.lively; width: 8; height: 8; radius: 4; color: "#ff4d4d" }
                Label {
                    text: root.lively ? "stream chat" : "live chat"
                    color: root.fg
                    font { family: Theme.font; pixelSize: Theme.fs(15); weight: root.lively ? Font.Medium : Font.Normal }
                }
                Item { Layout.fillWidth: true }
                Label {
                    text: Gen.viewerCount(root.seed, Math.floor(root.position / 1000)) + " watching"
                    color: root.dim; font { family: Theme.font; pixelSize: Theme.fs(13) }
                }
            }
            Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: root.overlay ? "#30ffffff" : Theme.borderSoft; visible: !root.lively }
        }

        ListView {
            id: view
            objectName: "liveChatList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: msgs
            spacing: root.lively ? 2 : 0
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            onMovementStarted: root.following = false
            onAtYEndChanged: if (atYEnd) root.following = true
            onHeightChanged: if (root.following) later.run(function () { view.positionViewAtEnd() })
            delegate: Item {
                id: row
                required property string mid
                required property string kind
                required property string name
                required property string color
                required property string badge
                required property bool mine
                required property string partsJson
                width: view.width
                height: line.implicitHeight + (root.lively ? 10 : 8)

                Rectangle {   // a highlighted message: a soft band
                    anchors.fill: parent
                    visible: row.kind === "highlight" || row.mine
                    color: root.lively ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(1, 1, 1, 0.05)
                    Rectangle { visible: root.lively; width: 3; height: parent.height; color: row.mine ? "#f0c040" : Theme.accent }
                }
                RowLayout {
                    anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: 12; rightMargin: 12 }
                    spacing: 8
                    Rectangle {   // the clean look has little round avatars
                        visible: !root.lively && row.kind !== "notice"
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: 22; Layout.preferredHeight: 22; radius: 11
                        color: row.mine ? Theme.accent : row.color
                        opacity: 0.85
                        Label { anchors.centerIn: parent; text: row.name.charAt(0).toUpperCase(); color: "#101014"
                                font { family: Theme.font; pixelSize: Theme.fs(12); weight: Font.Bold } }
                    }
                    Text {
                        id: line
                        Layout.fillWidth: true
                        textFormat: Text.RichText
                        wrapMode: Text.Wrap
                        color: row.kind === "notice" ? root.dim : root.fg
                        font { family: Theme.font; pixelSize: Theme.fs(14) }
                        text: root.htmlOf(row.partsJson, row.kind, row.name, row.color, row.badge, row.mine)
                        horizontalAlignment: row.kind === "notice" && root.lively ? Text.AlignHCenter : Text.AlignLeft
                    }
                }
            }
        }

        Label {
            text: "pretend chat: nobody here is real"
            color: root.dim
            Layout.leftMargin: 12; Layout.topMargin: 4
            font { family: Theme.font; pixelSize: Theme.fs(11) }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            spacing: 8
            TextField {
                id: input
                objectName: "liveChatInput"
                Layout.fillWidth: true
                placeholderText: "say something"
                maximumLength: 160
                color: root.fg; placeholderTextColor: root.dim
                selectByMouse: true
                font { family: Theme.font; pixelSize: Theme.fs(14) }
                leftPadding: 10; rightPadding: 10; topPadding: 6; bottomPadding: 6
                onAccepted: if (root.send(text)) text = ""
                Keys.onEscapePressed: root.leaveRequested()
                background: Rectangle {
                    color: root.overlay ? "#30ffffff" : (input.activeFocus ? Theme.bg : "transparent")
                    radius: root.lively ? 16 : 3
                    border { width: 1; color: input.activeFocus ? Theme.accent : (root.overlay ? "#50ffffff" : Theme.borderSoft) }
                }
                EditMenu {}
            }
            AbstractButton {
                id: sendBtn
                objectName: "liveChatSend"
                implicitWidth: 56; implicitHeight: 34
                onClicked: if (root.send(input.text)) input.text = ""
                Accessible.name: "send"
                background: Rectangle { radius: root.lively ? 17 : 3; color: sendBtn.hovered ? Qt.lighter(Theme.accent, 1.1) : Theme.accent }
                contentItem: Label { text: "chat"; color: Theme.ink; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                     font { family: Theme.font; pixelSize: Theme.fs(14); weight: Font.Medium } }
            }
        }
    }
}
