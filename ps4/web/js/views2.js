/* Hop-tunes for PS4 - Quickplay (smart DJ), Search, Settings, Diagnostics. */
(function () {
  var H = window.H, h = H.h, V = H.views;

  /* ---------- smart DJ: favours liked and often-played songs, avoids the same artist twice in a row ---------- */
  H.smartMix = function (pool, n) {
    var L = H.lib, now = Date.now(), scored = pool.map(function (t) {
      var s = L.stat(t.id), w = 1 + (s.f ? 3 : 0) + Math.min(4, (s.p || 0) * 0.6);
      if (s.l && now - s.l < 3600e3 * 6) w *= 0.15;
      return { t: t, w: w * (0.4 + Math.random()) };
    }), out = [], last = "";
    while (scored.length && out.length < n) {
      var sum = 0, i; scored.forEach(function (x) { sum += x.w; });
      var r = Math.random() * sum, pick = 0;
      for (i = 0; i < scored.length; i++) { r -= scored[i].w; if (r <= 0) { pick = i; break; } }
      if (scored[pick].t.artist === last && scored.length > 3) { scored[pick].w *= 0.2; if (Math.random() < 0.7) continue; }
      last = scored[pick].t.artist; out.push(scored[pick].t); scored.splice(pick, 1);
    }
    return out;
  };
  function dj(title, desc, fn) {
    return h("div", { class: "card dj", style: { marginBottom: ".8rem" } }, h("div", { class: "l" }, h("h3", { text: title }), h("p", { text: desc })), h("a", { class: "btn fill", "data-f": "1", text: "play", onclick: fn }));
  }
  V.quickplay = function () {
    var L = H.lib, all = L.all(), root = h("div", null, h("div", { class: "subtabs" }, h("a", { class: "on", text: "smart DJ" })));
    if (!all.length) { root.appendChild(H.empty()); return root; }
    var first = dj("keep me going", "a mix that leans on favourites and what you play often, never the same artist twice in a row", function () { H.player.playList(H.smartMix(all, 60), 0); });
    first.lastChild.dataset.f = "first"; root.appendChild(first);
    root.appendChild(dj("shuffle everything", all.length + " songs", function () { H.player.playList(H.shuffle(all), 0); }));
    var fav = L.smart()[2].tracks(); if (fav.length) root.appendChild(dj("favourites", fav.length + " songs", function () { H.player.playList(H.shuffle(fav), 0); }));
    root.appendChild(dj("recently added", "newest first", function () { H.player.playList(L.smart()[0].tracks(), 0); }));
    var most = L.smart()[1].tracks(); if (most.length) root.appendChild(dj("most played", most.length + " songs", function () { H.player.playList(most, 0); }));
    root.appendChild(dj("surprise me: an album", "a random album, start to finish", function () { var a = L.albums(); var x = a[Math.floor(Math.random() * a.length)]; H.player.playList(x.tracks, 0); H.toast(x.album); }));
    var gs = L.genres();
    if (gs.length) {
      root.appendChild(h("div", { class: "hdr", text: "mix by genre" }));
      var row = h("div", { class: "rowtiles" });
      gs.slice(0, 12).forEach(function (g) { row.appendChild(H.tile(H.img(g.tracks[0]), g.name, g.tracks.length + " songs", function () { H.player.playList(H.shuffle(g.tracks), 0); })); });
      root.appendChild(row);
    }
    var hist = L.history(8);
    if (hist.length) { root.appendChild(h("div", { class: "hdr", text: "played lately" })); root.appendChild(H.songRows(hist)); }
    return root;
  };

  /* ---------- search with an on-screen letter pad (works with a controller; a keyboard also works) ---------- */
  var q = "";
  V.search = function () {
    var root = h("div"), res = h("div"), inp, kb = h("div", { style: { display: "flex", flexWrap: "wrap", gap: ".4rem", maxWidth: "52rem", margin: ".4rem 0 1rem" } });
    function run() {
      res.innerHTML = ""; if (!q.trim()) { res.appendChild(h("div", { class: "note", text: "type to search songs, albums and artists" })); return; }
      var r = H.lib.search(q);
      if (r.artists.length) { res.appendChild(h("div", { class: "hdr", text: "artists" })); var g1 = h("div", { class: "rowtiles" }); r.artists.forEach(function (a) { g1.appendChild(H.tile(H.img(a.albums[0].rep), a.name, a.tracks.length + " songs", function () { H.show("artist", { name: a.name }); })); }); res.appendChild(g1); }
      if (r.albums.length) { res.appendChild(h("div", { class: "hdr", text: "albums" })); var g2 = h("div", { class: "rowtiles" }); r.albums.forEach(function (a) { g2.appendChild(H.tile(H.img(a.rep), a.album, a.artist, function () { H.show("album", { key: a.key }); })); }); res.appendChild(g2); }
      if (r.songs.length) { res.appendChild(h("div", { class: "hdr", text: "songs" })); res.appendChild(H.songRows(r.songs)); }
      if (!r.songs.length && !r.albums.length && !r.artists.length) res.appendChild(h("div", { class: "empty", text: "nothing matches \"" + q + "\"" }));
    }
    function key(label, fn, wide) { return h("a", { class: "btn", "data-f": "1", style: { minWidth: wide ? "6rem" : "2.6rem", textAlign: "center", padding: ".4rem .6rem" }, text: label, onclick: fn }); }
    inp = h("input", { value: q, placeholder: "search", style: { background: "var(--panel)", color: "var(--text)", border: ".1rem solid var(--borderSoft)", padding: ".6rem 1rem", fontSize: "1.3rem", width: "30rem" } });
    inp.addEventListener("input", function () { q = inp.value; run(); });
    "abcdefghijklmnopqrstuvwxyz0123456789".split("").forEach(function (c) { kb.appendChild(key(c, function () { q += c; inp.value = q; run(); })); });
    kb.appendChild(key("space", function () { q += " "; inp.value = q; run(); }, true)); kb.appendChild(key("del", function () { q = q.slice(0, -1); inp.value = q; run(); }, true)); kb.appendChild(key("clear", function () { q = ""; inp.value = ""; run(); }, true));
    root.appendChild(h("div", { class: "subtabs" }, h("a", { class: "on", text: "search" })));
    root.appendChild(h("div", { style: { marginBottom: ".6rem" } }, inp)); root.appendChild(kb); root.appendChild(res); run();
    kb.firstChild.dataset.f = "first";
    return root;
  };

  /* ---------- settings ---------- */
  function cycle(arr, v) { return arr[(arr.indexOf(v) + 1) % arr.length]; }
  V.settings = function () {
    var p = H.prefs, root = h("div", { class: "set" }, h("div", { class: "subtabs" }, h("a", { class: "on", text: "settings" })));
    function sec(t) { root.appendChild(h("div", { class: "sec", text: t })); }
    function item(label, value, hint, fn, swatches) {
      var v = swatches ? h("span", { class: "sw" }, swatches.map(function (c) { return h("i", { style: { background: c }, class: c === value ? "on" : "" }); })) : h("span", { class: "v", text: value });
      var it = h("div", { class: "it", "data-f": "1", onclick: function () { fn(); H.savePrefs(); H.applyTheme(); H.rerender(); } }, h("div", null, h("div", { text: label }), hint ? h("div", { class: "h", text: hint }) : null), v);
      root.appendChild(it); return it;
    }
    sec("appearance");
    item("theme", p.theme, "dark or light", function () { p.theme = p.theme === "dark" ? "light" : "dark"; }).dataset.f = "first";
    item("accent colour", p.accent, "buttons, highlights, progress", function () { p.accent = cycle(H.ACCENTS, p.accent); }, H.ACCENTS);
    item("larger text", p.bigText ? "on" : "off", "for sitting further from the TV", function () { p.bigText = !p.bigText; });
    item("reduce motion", p.reduceMotion ? "on" : "off", "stops animated text colours and slide-ins", function () { p.reduceMotion = !p.reduceMotion; });
    sec("text colours (rainbow, fire, blue fire, custom)");
    H.AREAS.forEach(function (a) {
      item(a[1], p.tx[a[0]] === "custom" ? "custom" : p.tx[a[0]], p.tx[a[0]] === "custom" ? "press Square on this row to change the custom colour" : "press Cross to cycle: theme, rainbow, fire, blue fire, custom", function () { p.tx[a[0]] = cycle(H.MODES, p.tx[a[0]]); }, p.tx[a[0]] === "custom" ? H.CUSTOMS : null);
    });
    sec("library");
    item("rescan USB drives", H.scan.running ? "scanning " + H.scan.found : "scan now", "looks in /mnt/usb0.. for a Music folder (or the whole drive), then reads tags", function () { H.scan.lib = 0; H.scan.start().then(function () { H.toast(H.lib.all().length + " songs"); }); H.toast("scanning..."); });
    item("songs found", String(H.lib.demo ? 0 : H.lib.all().length), H.lib.demo ? "none yet - demo songs are showing" : "", function () {});
    item("show songs this console can't play", p.showUnplayable ? "on" : "off", "hidden by default so a queue never stops on a wma or ape", function () { p.showUnplayable = !p.showUnplayable; });
    item("forget the library", "forget", "clears the saved list, favourites and play counts stay", function () { H.lib.set([]); H.db.set("index", []); H.toast("cleared - rescan to fill it again"); });
    sec("about");
    item("diagnostics", "open", "what this console's browser can read and play", function () { H.show("diag", {}); });
    item("version", "Hop-tunes PS4 " + H.VERSION, "GPL-3.0 - the desktop app's look, rebuilt for the console", function () {});
    return root;
  };
  /* Square on a custom-colour row cycles the colour */
  H.bus.on("focus", function () {});
  var oldPlay = null;

  /* ---------- diagnostics ---------- */
  V.diag = function () {
    var root = h("div", { class: "diag" }, h("div", { class: "subtabs" }, h("a", { class: "on", text: "diagnostics" })));
    function row(k, v, ok) { root.appendChild(h("div", null, h("span", { class: "k", text: k }), h("span", { class: ok === true ? "ok" : ok === false ? "no" : "", text: String(v) }))); }
    var a = document.createElement("audio"), vd = document.createElement("video");
    row("screen", innerWidth + " x " + innerHeight + " @" + (window.devicePixelRatio || 1) + "x");
    row("controller", H.input.pad ? H.input.padId : "none seen yet (press a button)", H.input.pad);
    row("buttons seen", H.input.seen + "  last: " + (H.input.last || "-"));
    row("local storage", (function () { try { localStorage.setItem("t", "1"); localStorage.removeItem("t"); return "ok"; } catch (e) { return "blocked"; } })());
    row("indexeddb", H.db.ok === null ? "not used yet" : H.db.ok ? "ok" : "not available (memory only)", H.db.ok !== false);
    row("webgl", (function () { try { return document.createElement("canvas").getContext("webgl") ? "yes" : "no"; } catch (e) { return "no"; } })());
    [["mp3", "audio/mpeg"], ["m4a/aac", "audio/mp4"], ["flac", "audio/flac"], ["ogg vorbis", "audio/ogg"], ["opus", "audio/ogg; codecs=opus"], ["wav", "audio/wav"]].forEach(function (c) { var r = a.canPlayType(c[1]); row("audio " + c[0], r || "no", !!r); });
    [["h264", 'video/mp4; codecs="avc1.640028"'], ["hevc", 'video/mp4; codecs="hvc1.1.6.L153.B0"'], ["vp9", 'video/webm; codecs="vp9"'], ["av1", 'video/mp4; codecs="av01.0.08M.08"']].forEach(function (c) { var r = vd.canPlayType(c[1]); row("video " + c[0] + " (for later)", r || "no", !!r); });
    row("library", H.lib.tracks.length + " songs indexed, demo " + (H.lib.demo ? "on" : "off"));
    row("scan", H.scan.mode || "not run" + (H.scan.error ? " - " + H.scan.error : ""));
    row("can read drives", H.scan.canRead === null ? "unknown" : H.scan.canRead ? "yes" : "no", H.scan.canRead);
    root.appendChild(h("div", { class: "hdr", text: "drive probes" }));
    H.scan.probes.forEach(function (pr) { row(pr.root.replace("file://", ""), pr.ok ? pr.dirs + " folders, " + pr.files + " files" : "no: " + pr.err, pr.ok); if (pr.raw) root.appendChild(h("pre", { text: pr.raw })); });
    if (!H.scan.probes.length) root.appendChild(h("div", { class: "note", text: "no scan yet" }));
    root.appendChild(h("div", { class: "hdr", text: "library files (hoptunes-library.js)" }));
    if (H.scan.manifest.length) H.scan.manifest.forEach(function (m) { row(m.url.replace("file://", ""), m.count + " songs", true); }); else root.appendChild(h("div", { class: "note", text: "none found" }));
    row("last playback error", H.player.lastError || "none");
    root.appendChild(h("pre", { text: navigator.userAgent }));
    root.appendChild(h("a", { class: "btn", "data-f": "first", text: "back", onclick: function () { H.back(); } }));
    return root;
  };
})();
