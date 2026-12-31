/* Hop-tunes for PS4 - screens: collection (artists, albums, songs, genres, playlists), detail pages, mini player, Now Playing, menus. */
(function () {
  var H = window.H, h = H.h, stage = H.$("#stage");
  var PIVOTS = [["collection", "collection"], ["np", "now playing"], ["quickplay", "quickplay"], ["settings", "settings"]];
  var state = H.nav = { pivot: "collection", sub: H.lsGet("sub", "albums"), view: "collection", params: {}, stack: [] };

  /* ---------- router ---------- */
  function snapshot() { var f = H.focused(), all = H.$$("[data-f]", stage); return { view: state.view, params: state.params, pivot: state.pivot, scroll: stage.scrollTop, fi: f ? all.indexOf(f) : -1 }; }
  H.show = function (view, params, opts) {
    opts = opts || {};
    if (!opts.restore && !opts.replace && state.view) { state.stack.push(snapshot()); if (state.stack.length > 30) state.stack.shift(); }
    state.view = view; state.params = params || {}; H.input.moved = false;
    if (view === "collection") state.pivot = "collection"; else if (view === "quickplay") state.pivot = "quickplay"; else if (view === "settings" || view === "diag") state.pivot = "settings";
    render();
    if (opts.restore) { stage.scrollTop = opts.restore.scroll || 0; var all = H.$$("[data-f]", stage); if (all[opts.restore.fi]) H.focus(all[opts.restore.fi], true); else H.focusFirst(stage); }
    else { stage.scrollTop = 0; H.focusFirst(stage); }
    H.bus.emit("viewchange");
  };
  H.back = function () {
    if (H.$(".menu")) { H.closeMenu(); return; }
    if (H.$(".np")) { H.toggleNP(false); return; }
    var s = state.stack.pop();
    if (s) { state.pivot = s.pivot; H.show(s.view, s.params, { restore: s }); }
    else if (state.view !== "collection") { state.sub = state.sub || "albums"; H.show("collection", {}, { replace: true }); }
  };
  H.pivotStep = function (d) {
    var names = PIVOTS.map(function (p) { return p[0]; }), i = names.indexOf(state.pivot);
    if (H.$(".np")) i = 1;
    i = (i + d + names.length) % names.length; H.openPivot(names[i]);
  };
  H.openPivot = function (name) {
    state.stack = [];
    if (name === "np") { H.toggleNP(true); drawPivots(); return; }
    if (H.$(".np")) H.toggleNP(false);
    H.show(name === "collection" ? "collection" : name, {}, { replace: true });
  };
  function drawPivots() {
    var box = H.$("#pivots"); box.innerHTML = "";
    var active = H.$(".np") ? "np" : state.pivot;
    PIVOTS.forEach(function (p) {
      var a = h("a", { text: p[1], "data-f": "1", class: p[0] === active ? "on" : "", onclick: function () { H.openPivot(p[0]); } });
      box.appendChild(a);
    });
  }
  H.bus.on("viewchange", drawPivots);

  function render() {
    stage.innerHTML = "";
    var v = H.views[state.view] || H.views.collection, node = v(state.params);
    node.classList.add("view"); stage.appendChild(node);
  }
  H.rerender = function () { var t = stage.scrollTop, f = H.focused(), all = H.$$("[data-f]", stage), fi = f ? all.indexOf(f) : -1; render(); stage.scrollTop = t; var n = H.$$("[data-f]", stage); if (H.input.moved && n[fi]) H.focus(n[fi], true); else H.focusFirst(stage); H.bus.emit("viewchange"); };

  /* ---------- pieces ---------- */
  function empty() {
    var s = H.scan, msg;
    if (s.running) msg = "looking for music on your USB drives...  " + s.found + " found";
    else msg = "no music found yet. plug in a USB drive with a Music folder (mp3, m4a, flac, ogg, wav), then press Rescan in Settings. a few demo songs are shown meanwhile.";
    return h("div", { class: "empty", text: msg });
  }
  H.empty = empty;
  function tile(img, title, sub, onclick, tag) {
    return h("a", { class: "tile", "data-f": "1", onclick: onclick }, h("div", { class: "wrap" }, img, tag ? h("span", { class: "tag", text: tag }) : null), h("div", { class: "t", text: title }), h("div", { class: "s", text: sub || "" }));
  }
  H.tile = tile;
  var CHUNK = 120;
  function songRows(tracks, opts) {
    opts = opts || {};
    var box = h("div", { class: "rows" }), shown = 0;
    box.appendChild(h("div", { class: "row head" }, h("span", { class: "n", text: "#" }), h("span", { text: "title" }), h("span", { text: "artist" }), h("span", { text: "album" }), h("span", { class: "d", text: "time" })));
    var cur = H.player.cur();
    function more() {
      var end = Math.min(tracks.length, shown + CHUNK), i, old = H.$(".more", box);
      if (old) old.remove();
      for (i = shown; i < end; i++) (function (i) {
        var t = tracks[i];
        box.appendChild(h("div", { class: "row" + (cur && cur.id === t.id ? " cur" : ""), "data-f": "1", "data-track": t.id, onclick: function () { H.player.playList(tracks, i); } },
          h("span", { class: "n", text: opts.numbers ? (t.track || i + 1) : i + 1 }), h("span", { class: "t", text: t.title }), h("span", { class: "a", text: t.artist }), h("span", { class: "b", text: t.album }), h("span", { class: "d", text: t.dur ? H.fmt(t.dur) : "" })));
      })(i);
      shown = end;
      if (shown < tracks.length) box.appendChild(h("a", { class: "more", "data-f": "1", text: "show more (" + (tracks.length - shown) + " left)", onclick: function () { var f = shown; more(); var rows = H.$$(".row", box); if (rows[f + 1]) H.focus(rows[f + 1]); } }));
    }
    more();
    return box;
  }
  H.songRows = songRows;
  function playBar(tracks, label) {
    return h("div", { style: { display: "flex", gap: "1rem", margin: "0 0 1.2rem" } },
      h("a", { class: "btn fill", "data-f": "first", text: "play", onclick: function () { H.player.playList(tracks, 0); } }),
      h("a", { class: "btn", "data-f": "1", text: "shuffle", onclick: function () { H.player.playList(tracks, 0, { shuffle: true }); } }),
      h("a", { class: "btn", "data-f": "1", text: "play next", onclick: function () { tracks.slice().reverse().forEach(function (t) { H.player.playNext(t); }); H.toast("added " + tracks.length); } }));
  }
  function header(title, sub, img) {
    return h("div", { style: { display: "flex", gap: "1.6rem", alignItems: "flex-end", marginBottom: "1.4rem" } }, img ? (img.style.width = "10rem", img.style.height = "10rem", img.style.objectFit = "cover", img) : null,
      h("div", null, h("div", { class: "hdr", text: title, style: { margin: 0, fontSize: "2.6rem", fontWeight: 300 } }), h("div", { class: "note", text: sub })));
  }
  function total(tracks) { var s = 0; tracks.forEach(function (t) { s += t.dur || 0; }); return s ? " · " + Math.round(s / 60) + " min" : ""; }

  /* ---------- views ---------- */
  var V = H.views = {};
  var SUBS = ["artists", "albums", "songs", "genres", "playlists"];
  V.collection = function () {
    var root = h("div"), tabs = h("div", { class: "subtabs" });
    SUBS.forEach(function (s) { tabs.appendChild(h("a", { text: s, "data-f": "1", class: s === state.sub ? "on" : "", onclick: function () { state.sub = s; H.lsSet("sub", s); H.show("collection", {}, { replace: true }); } })); });
    tabs.appendChild(h("span", { class: "sp" }));
    var L = H.lib, n = L.all().length;
    tabs.appendChild(h("span", { class: "count", text: n + " songs" + (L.demo ? " (demo)" : "") + (H.scan.running ? " · scanning " + H.scan.found : "") }));
    root.appendChild(tabs);
    if (L.demo || !n) root.appendChild(empty());
    var body = h("div");
    if (state.sub === "albums") {
      var g = h("div", { class: "grid" });
      L.albums().forEach(function (a) { g.appendChild(tile(H.img(a.rep), a.album, a.artist + (a.year ? " · " + a.year : ""), function () { H.show("album", { key: a.key }); })); });
      body.appendChild(g);
    } else if (state.sub === "artists") {
      var g2 = h("div", { class: "grid" });
      L.artists().forEach(function (a) { g2.appendChild(tile(H.img(a.albums[0].rep), a.name, a.albums.length + " album" + (a.albums.length === 1 ? "" : "s") + " · " + a.tracks.length + " songs", function () { H.show("artist", { name: a.name }); })); });
      body.appendChild(g2);
    } else if (state.sub === "songs") {
      body.appendChild(playBar(L.songs())); body.appendChild(songRows(L.songs()));
    } else if (state.sub === "genres") {
      var g3 = h("div", { class: "grid" });
      L.genres().forEach(function (gn) { g3.appendChild(tile(H.img(gn.tracks[0]), gn.name, gn.tracks.length + " songs", function () { H.show("genre", { name: gn.name }); })); });
      if (!L.genres().length) g3.appendChild(h("div", { class: "empty", text: "no genre tags found in your files" }));
      body.appendChild(g3);
    } else {
      var g4 = h("div", { class: "grid" });
      L.playlists().forEach(function (p) { var ts = L.listTracks(p); g4.appendChild(tile(H.img(ts[0] || { title: p.name, artist: "", album: p.id }), p.name, ts.length + " songs" + (p.smart ? " · smart" : ""), function () { H.show("playlist", { id: p.id }); })); });
      g4.appendChild(h("a", { class: "tile", "data-f": "1", onclick: function () { H.newPlaylist(); H.rerender(); } }, h("div", { class: "wrap" }, h("img", { src: H.art("+new") })), h("div", { class: "t", text: "+ new playlist" })));
      body.appendChild(g4);
    }
    root.appendChild(body);
    var f1 = H.$("[data-f]", body) || H.$(".subtabs a.on", tabs); if (f1) f1.dataset.f = "first";
    return root;
  };
  V.album = function (p) {
    var a = H.lib.albums().filter(function (x) { return x.key === p.key; })[0];
    if (!a) return h("div", { class: "empty", text: "album not found" });
    return h("div", null, header(a.album, a.artist + (a.year ? " · " + a.year : "") + " · " + a.tracks.length + " songs" + total(a.tracks), H.img(a.rep)), playBar(a.tracks), songRows(a.tracks, { numbers: true }));
  };
  V.artist = function (p) {
    var a = H.lib.artists().filter(function (x) { return x.name === p.name; })[0];
    if (!a) return h("div", { class: "empty", text: "artist not found" });
    var g = h("div", { class: "grid" });
    a.albums.forEach(function (al) { g.appendChild(tile(H.img(al.rep), al.album, (al.year || "") + " · " + al.tracks.length + " songs", function () { H.show("album", { key: al.key }); })); });
    return h("div", null, header(a.name, a.albums.length + " albums · " + a.tracks.length + " songs"), playBar(a.tracks), h("div", { class: "hdr", text: "albums" }), g);
  };
  V.genre = function (p) {
    var g = H.lib.genres().filter(function (x) { return x.name === p.name; })[0];
    if (!g) return h("div", { class: "empty", text: "genre not found" });
    return h("div", null, header(g.name, g.tracks.length + " songs" + total(g.tracks)), playBar(g.tracks), songRows(g.tracks));
  };
  V.playlist = function (p) {
    var pl = H.lib.playlists().filter(function (x) { return x.id === p.id; })[0];
    if (!pl) return h("div", { class: "empty", text: "playlist not found" });
    var ts = H.lib.listTracks(pl);
    var root = h("div", null, header(pl.name, ts.length + " songs" + total(ts)));
    if (!ts.length) { root.appendChild(h("div", { class: "empty", text: "empty. press Options on a song to add it here." })); return root; }
    root.appendChild(playBar(ts));
    var rows = songRows(ts); root.appendChild(rows);
    if (!pl.smart) root.appendChild(h("a", { class: "btn", "data-f": "1", style: { marginTop: "1.5rem" }, text: "delete playlist", onclick: function () { H.lib.saveUserLists(H.lib.userLists().filter(function (x) { return x.id !== pl.id; })); H.toast("deleted"); H.back(); } }));
    return root;
  };
  H.newPlaylist = function (first) {
    var l = H.lib.userLists(), p = { id: "u:" + Date.now(), name: "Playlist " + (l.length + 1), ids: first ? [first] : [] };
    l.push(p); H.lib.saveUserLists(l); return p;
  };

  /* ---------- menus ---------- */
  H.closeMenu = function () { var m = H.$(".menu"); if (m) { m.remove(); } var f = H.focused(); if (!f) H.focusFirst(); };
  H.menu = function (title, items) {
    H.closeMenu();
    var box = h("div", { class: "box" }, h("h5", { text: title }));
    items.forEach(function (it, i) { box.appendChild(h("div", { class: "mi", "data-f": i === 0 ? "first" : "1", text: it[0], onclick: function () { H.closeMenu(); setTimeout(it[1], 0); } })); });
    var m = h("div", { class: "menu" }, box); document.body.appendChild(m); H.focusFirst(m);
  };
  H.trackMenu = function (id) {
    var t = H.lib.byId[id] || H.demo.tracks.filter(function (x) { return x.id === id; })[0]; if (!t) return;
    var items = [
      ["play next", function () { H.player.playNext(t); H.toast("playing next"); }],
      ["add to queue", function () { H.player.enqueue(t); H.toast("added to queue"); }],
      [H.lib.isFav(t.id) ? "remove from favourites" : "add to favourites", function () { H.toast(H.lib.toggleFav(t.id) ? "favourited" : "removed"); H.bus.emit("state"); }],
      ["add to playlist...", function () {
        var l = H.lib.userLists(), it = l.map(function (p) { return [p.name, function () { p.ids.push(t.id); H.lib.saveUserLists(l); H.toast("added to " + p.name); }]; });
        it.unshift(["+ new playlist", function () { var p = H.newPlaylist(t.id); H.toast("created " + p.name); }]);
        H.menu("add to playlist", it);
      }],
      ["go to album", function () { H.toggleNP(false); H.show("album", { key: H.coverKey(t) }); }],
      ["go to artist", function () { H.toggleNP(false); H.show("artist", { name: t.albumArtist || t.artist }); }]
    ];
    if (state.view === "playlist") { var pl = H.lib.userLists().filter(function (x) { return x.id === state.params.id; })[0]; if (pl) items.push(["remove from this playlist", function () { var l = H.lib.userLists(); l.forEach(function (p) { if (p.id === pl.id) p.ids = p.ids.filter(function (x) { return x !== t.id; }); }); H.lib.saveUserLists(l); H.rerender(); }]); }
    H.menu(t.title, items);
  };

  /* ---------- mini player ---------- */
  var mini = H.$("#mini");
  function tb(icon, cls, fn, big) { return h("a", { class: "tb" + (big ? " big" : "") + (cls ? " " + cls : ""), "data-f": "1", html: H.icons[icon], onclick: fn }); }
  var m = {};
  function buildMini() {
    mini.innerHTML = "";
    m.img = h("img", { src: H.art("none") });
    m.t = h("div", { class: "t", text: "nothing playing" }); m.a = h("div", { class: "a", text: "press Cross on a song" });
    m.prev = tb("prev", "", H.player.prev); m.play = tb("play", "", H.player.toggle, true); m.next = tb("next", "", function () { H.player.next(); });
    m.heart = tb("heart", "heart", function () { var t = H.player.cur(); if (t) { H.lib.toggleFav(t.id); H.bus.emit("state"); } });
    m.bar = h("a", { class: "bar", "data-f": "1", "data-seek": "1", onclick: function (e) { var r = m.bar.getBoundingClientRect(); if (e.clientX) H.player.seek((e.clientX - r.left) / r.width); } }, h("i"));
    m.cur = h("span", { text: "0:00" }); m.dur = h("span", { text: "0:00" });
    m.lbl = h("a", { class: "lbl", "data-f": "1", text: "now playing", onclick: function () { H.toggleNP(true); } });
    mini.appendChild(h("a", { "data-f": "1", style: { display: "flex", gap: "1rem", alignItems: "center" }, onclick: function () { H.toggleNP(true); } }, m.img, h("div", { class: "meta" }, m.t, m.a)));
    [m.prev, m.play, m.next, m.heart].forEach(function (x) { mini.appendChild(x); });
    mini.appendChild(h("div", { class: "seek" }, m.cur, m.bar, m.dur)); mini.appendChild(m.lbl);
  }
  function updMini() {
    var t = H.player.cur();
    if (t) { m.t.textContent = t.title; m.a.textContent = t.artist + " - " + t.album; var src = H.coverSrc(t); if (m.img.dataset.s !== src) { m.img.src = src; m.img.dataset.s = src; } m.img.dataset.ck = H.coverKey(t); }
    m.play.innerHTML = H.icons[H.player.playing ? "pause" : "play"];
    m.heart.classList.toggle("on", !!(t && H.lib.isFav(t.id)));
  }
  function updTime() {
    var d = H.player.duration(), c = H.player.time(), f = d ? Math.min(1, c / d) : 0;
    m.bar.firstChild.style.width = (f * 100) + "%"; m.cur.textContent = H.fmt(c); m.dur.textContent = d ? H.fmt(d) : "-:--";
    if (np.on) { np.bar.firstChild.style.width = (f * 100) + "%"; np.cur.textContent = H.fmt(c); np.dur.textContent = d ? H.fmt(d) : "-:--"; }
  }

  /* ---------- now playing ---------- */
  var np = { on: false };
  H.toggleNP = function (on) {
    if (on === undefined) on = !np.on;
    var el = H.$(".np"); if (el) el.remove(); np.on = false;
    if (on) { buildNP(); np.on = true; H.focusFirst(H.$(".np")); }
    drawPivots(); H.bus.emit("viewchange");
  };
  function buildNP() {
    var t = H.player.cur(), P = H.player;
    var wall = h("div", { class: "wall" }), albums = H.lib.albums().slice(0, 28), i;
    for (i = 0; i < 28; i++) { var al = albums[i % Math.max(1, albums.length)]; wall.appendChild(H.img(al ? al.rep : { title: "x" + i, artist: "", album: "" + i })); }
    np.t = h("div", { class: "title", text: t ? t.title : "nothing playing" });
    np.artist = h("div", { class: "artist", text: t ? t.artist : "" });
    np.meta = h("div", { class: "meta", text: t ? t.album + (t.year ? " · " + t.year : "") : "choose something from your collection" });
    np.cover = t ? H.img(t, "cover") : h("img", { class: "cover", src: H.art("none") });
    np.cur = h("span", { text: "0:00" }); np.dur = h("span", { text: "0:00" });
    np.bar = h("a", { class: "bar", "data-f": "1", "data-seek": "1", onclick: function (e) { var r = np.bar.getBoundingClientRect(); if (e.clientX) P.seek((e.clientX - r.left) / r.width); } }, h("i"));
    np.play = tb("play", "", P.toggle, true);
    np.shuf = tb("shuffle", P.shuffle ? "on" : "", function () { P.setShuffle(!P.shuffle); });
    np.rep = tb("repeat", P.repeat !== "off" ? "on" : "", function () { P.cycleRepeat(); H.toast("repeat " + P.repeat); });
    np.heart = tb("heart", "heart" + (t && H.lib.isFav(t.id) ? " on" : ""), function () { var c = P.cur(); if (c) { H.lib.toggleFav(c.id); H.bus.emit("state"); } });
    np.up = h("div", { class: "upnext" });
    var el = h("div", { class: "np" }, wall,
      h("a", { class: "back", "data-f": "1", html: H.icons.back, onclick: function () { H.toggleNP(false); } }), h("div", { class: "lab", text: "NOW PLAYING" }),
      h("div", { class: "in" }, np.cover, np.artist, np.t, np.meta,
        h("div", { class: "tools" }, np.shuf, tb("prev", "", P.prev), np.play, tb("next", "", function () { P.next(); }), np.rep, np.heart),
        h("div", { class: "seek" }, np.cur, np.bar, np.dur)),
      np.up);
    document.body.appendChild(el);
    updNP(); updTime();
  }
  function updNP() {
    if (!np.on && !H.$(".np")) return;
    var t = H.player.cur(), P = H.player;
    if (t) { np.t.textContent = t.title; np.artist.textContent = t.artist; np.meta.textContent = t.album + (t.year ? " · " + t.year : ""); var src = H.coverSrc(t); np.cover.src = src; np.cover.dataset.ck = H.coverKey(t); }
    np.play.innerHTML = H.icons[P.playing ? "pause" : "play"];
    np.shuf.classList.toggle("on", P.shuffle); np.rep.classList.toggle("on", P.repeat !== "off");
    np.heart.classList.toggle("on", !!(t && H.lib.isFav(t.id)));
    np.up.innerHTML = ""; np.up.appendChild(h("h4", { text: "up next" }));
    var q = P.queue, i, shown = 0;
    for (i = P.idx + 1; i < q.length && shown < 6; i++, shown++) (function (i) { np.up.appendChild(h("div", { class: "u", onclick: function () { P.jump(i); } }, h("span", { text: shown + 1 }), q[i].title + " - " + q[i].artist)); })(i);
    if (!shown) np.up.appendChild(h("div", { class: "u", text: "end of the queue" }));
    np.up.appendChild(h("small", { text: "L2 / R2 previous and next · Square play/pause · Options song menu" }));
  }

  H.bus.on("track", function () { updMini(); updNP(); updTime(); markCur(); });
  H.bus.on("state", function () { updMini(); updNP(); });
  H.bus.on("queue", function () { updNP(); });
  H.bus.on("time", updTime);
  function markCur() { var t = H.player.cur(); H.$$(".row[data-track]").forEach(function (r) { r.classList.toggle("cur", !!t && r.dataset.track === t.id); }); }
  H.bus.on("library", H.debounce(function () { if (H.nav.view === "collection" && !H.$(".menu") && !H.$(".np") && !H.focusedInRows()) H.rerender(); }, 700));
  H.focusedInRows = function () { var f = H.focused(); return !!(f && (f.closest(".rows") || f.closest("#pivots") && false)); };
  H.bus.on("scan", H.debounce(function (s) { var c = H.$(".subtabs .count"); if (c && H.nav.view === "collection") c.textContent = H.lib.all().length + " songs" + (H.lib.demo ? " (demo)" : "") + (H.scan.running ? " · scanning " + H.scan.found : ""); }, 400));
  H.bus.on("pad", function () { var s = H.$("#status"); if (s) s.textContent = H.input.pad ? "controller connected" : "no controller"; });

  H.buildChrome = function () { buildMini(); updMini(); updTime(); drawPivots(); };
})();
