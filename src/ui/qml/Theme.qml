// SPDX-License-Identifier: LicenseRef-REE-2.0
pragma Singleton
import QtQuick

// Design tokens (spec §4.5), for the dark and light themes. The theme and motion settings
// belong to the profile (hop.lightTheme, hop.reduceMotion).
QtObject {
    readonly property bool light: typeof hop !== "undefined" && hop !== null && hop.lightTheme
    readonly property bool reduceMotion: typeof hop !== "undefined" && hop !== null && hop.reduceMotion
    // The accent: the profile's colour on desktop and tablets; the design's yellow on phones.
    readonly property color accent: compact ? "#f2c94c" : (typeof hop !== "undefined" && hop !== null ? hop.accent : "#4fd1c5")
    property bool big: false            // big picture mode: type a little bigger
    property bool compact: false        // phones (set by Main.qml): tighter margins
    readonly property int pad: compact ? 16 : 48
    // Type sizes: unchanged on desktop and tablets, scaled down on phones (big titles most).
    function fs(px) { return !compact ? (big ? Math.round(px * 1.2) : px) : (px >= 40 ? Math.round(px * 0.55) : px >= 26 ? Math.round(px * 0.7) : Math.max(12, Math.round(px * 0.9))) }
    readonly property int motion: reduceMotion ? 0 : 120          // pivot transitions, ms (≤ 200; short, so switching sections feels immediate)

    readonly property color bg:      light ? "#f4f4f6" : "#111113"
    readonly property color bgDeep:  light ? "#ececf0" : "#0b0b0d"
    readonly property color panel:   light ? "#ffffff" : "#1c1c20"
    readonly property color bar:     light ? "#fafafb" : "#18181b"
    readonly property color hover:   light ? "#e6e6ea" : "#1f1f24"
    readonly property color line:    light ? "#dcdce2" : "#2a2a2f"
    readonly property color text:    light ? "#1a1a1e" : "#e9e9ec"
    readonly property color text2:   light ? "#3a3a42" : "#c8c8ce"
    readonly property color muted:   light ? "#5e5e68" : "#a3a3ab"
    readonly property color dim:     light ? "#8a8a94" : "#6e6e77"
    readonly property color faint:   light ? "#b0b0b8" : "#4f4f57"
    readonly property color ink:     light ? "#ffffff" : "#111113"   // text on an accent fill
    readonly property color strong:  light ? "#0d0d10" : "#ffffff"   // headings, selected pivots
    readonly property color border:  light ? "#b8b8c0" : "#5b5b63"
    readonly property color borderSoft: light ? "#cfcfd6" : "#3a3a42"
    readonly property color tabIdle: light ? "#6e6e78" : "#8a8a93"
    readonly property color rowLine: light ? "#ebebef" : "#1d1d22"
    readonly property color track:   light ? "#d4d4da" : "#34343a"   // slider groove
    readonly property color danger:  light ? "#c43c3c" : "#ff8a8a"
    readonly property color dangerLine: light ? "#e2a4a4" : "#7a3a3a"
    readonly property color scrim:   "#a0000000"
    function fade(a) { return Qt.rgba(bgDeep.r, bgDeep.g, bgDeep.b, a) }   // bgDeep at alpha a

    // ---- the person's own text colours (settings > appearance > colours) ----
    // Each area of the window can use the theme's own colours, one colour of the person's choice, or a moving rainbow. tint() gives the colour for
    // one piece of text: `fallback` is what the theme would use, `seed` shifts the rainbow from one item to the next (so a row of tabs shows a
    // stripe running along it), and strong = false is the quieter look for text that is not chosen or not hovered.
    readonly property var textStyles: typeof hop !== "undefined" && hop !== null ? hop.textColors : ({})
    readonly property bool anyRainbow: { const s = textStyles; for (const k in s) if (s[k] === "rainbow" || s[k] === "fire" || s[k] === "bluefire") return true; return false }   // (any moving style: rainbow, fire, blue fire)
    property real rainbowPhase: 0
    // Text that reacts to the music (settings > music > "text colours"): one smoothed loudness, 0..1, moves the rainbow, fire and blue fire the same way:
    // they run faster and go toward their bright end as the music gets louder. It rises fast and falls slowly (a full swing takes at least 0.3 s up and
    // 1.2 s down, so nothing flashes more than about once a second), it stands still with "reduce motion", and with no music it is 0 (the calm drift).
    readonly property bool reactWanted: typeof hop !== "undefined" && hop !== null && hop.gameSettings.textReactMusic === true && anyRainbow && !reduceMotion
    property real reactLevel: 0
    onReactWantedChanged: Qt.callLater(function() { if (typeof hop !== "undefined" && hop !== null) hop.audio.want("textfx", Theme.reactWanted) })   // (the sound tap runs only while this wants it)
    readonly property Timer rainbowTick: Timer {
        interval: 60; repeat: true
        running: Theme.anyRainbow && !Theme.reduceMotion
        onTriggered: {
            const live = Theme.reactWanted && hop.audio.available && hop.player.playing
            const target = live ? Math.min(1, hop.audio.level * 1.6) : 0
            Theme.reactLevel = target > Theme.reactLevel ? Math.min(target, Theme.reactLevel + 0.2) : Math.max(target, Theme.reactLevel - 0.05)
            Theme.rainbowPhase = (Theme.rainbowPhase + 0.012 * (1 + 3 * Theme.reactLevel)) % 1
        }
    }
    function tint(area, fallback, seed, strong) {
        const st = textStyles[area]
        if (st === undefined || st === "") return fallback
        let c
        const L = reactLevel, lightBack = hop.backdropLuma > 0.3          // (text is darkened on a light backdrop and brightened on a dark one: always away from the background)
        if (st === "rainbow") c = Qt.hsla((rainbowPhase + (seed || 0) * 0.07) % 1, 0.9, lightBack ? 0.30 - 0.08 * L : 0.68 + 0.12 * L, 1)
        else if (st === "fire" || st === "bluefire") {      // a flicker: each item is a little ahead or behind its neighbour, so flames seem to run along a row
            const t = Math.min(1, 0.5 + 0.5 * Math.sin(6.2832 * (rainbowPhase * 3 + (seed || 0) * 0.13)) + 0.35 * L)    // louder: toward the bright end
            const u = 0.5 + 0.5 * Math.sin(6.2832 * (rainbowPhase * 5 + (seed || 0) * 0.31 + 0.4))
            if (st === "fire") c = Qt.hsla(0.005 + 0.11 * t, 1.0, lightBack ? 0.34 + 0.06 * u - 0.06 * L : 0.50 + 0.14 * u + 0.10 * L, 1)       // red, orange, amber, now and then a yellow tip
            else c = Qt.hsla(0.62 - 0.10 * t, 1.0, lightBack ? 0.32 + 0.06 * u - 0.06 * L : 0.52 + 0.22 * u + 0.20 * L, 1)    // deep blue, sky blue, an almost white cyan tip
        }
        else c = Qt.color(st)
        return strong === false ? Qt.rgba(c.r, c.g, c.b, 0.62) : c
    }

    readonly property string font: "Jost"   // bundled; falls back to the system sans

    readonly property var palette: [["#2f6f73","#f2c94c"],["#3b2f5c","#ff8a4c"],["#7a3341","#e9d8c4"],["#1f3b57","#7cc4ff"],
                                    ["#4a5a2a","#d9e3a5"],["#5a2f2f","#ffb38a"],["#2b2b3a","#b69cff"],["#6b4f2a","#f7e3b0"],
                                    ["#203a33","#8fe0c9"],["#264653","#e76f51"],["#6b3e26","#f4a261"]]

    // Stable two-colour placeholder art for albums without a cover.
    function artColors(key) {
        var h = 0
        var s = String(key || "")
        for (var i = 0; i < s.length; ++i) h = (h * 31 + s.charCodeAt(i)) | 0
        return palette[Math.abs(h) % palette.length]
    }

    // every file a drop carries, as strings: from its urls, or (some file managers) from its text lines
    function droppedPaths(drop) {
        const out = []
        if (drop.hasUrls && drop.urls) for (let i = 0; i < drop.urls.length; ++i) { const t = String(drop.urls[i]); if (t !== "") out.push(t) }
        if (out.length === 0 && drop.hasText && drop.text) {
            const lines = String(drop.text).split(/\r?\n/)
            for (let i = 0; i < lines.length; ++i) { const t = lines[i].trim(); if (t !== "" && t.charAt(0) !== "#") out.push(t) }
        }
        return out
    }
}
