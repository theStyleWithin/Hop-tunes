/* Hop-tunes for PS4 - the library (H.lib) and the music finder (H.scan).
   Finding music, in this order:
   1. Automatic: list the USB drives (file:///mnt/usb0/ ...) and read tags, when the browser allows a page to read files.
   2. A hoptunes-library.js on a drive, written by tools/make-library.py (a script tag can always load it).
   3. The built-in demo songs. */
(function () {
  var H = window.H;
  var AUDIO = { mp3: "audio/mpeg", m4a: "audio/mp4", aac: "audio/aac", flac: "audio/flac", ogg: "audio/ogg", oga: "audio/ogg", opus: "audio/ogg; codecs=opus", wav: "audio/wav" };
  var playable = {};
  H.canPlay = function (ext) {
    if (playable[ext] === undefined) { var a = document.createElement("audio"); playable[ext] = !!AUDIO[ext] && !!a.canPlayType && a.canPlayType(AUDIO[ext]) !== ""; }
    return playable[ext];
  };
  H.audioExt = function (name) { var m = /\.([A-Za-z0-9]+)$/.exec(name); return m && AUDIO[m[1].toLowerCase()] ? m[1].toLowerCase() : null; };

  /* ---------- library model ---------- */
  var lib = H.lib = { tracks: [], byId: {}, ver: 0, demo: false, dirty: false };
  var memo = {};
  var stats = H.lsGet("stats", {});
  var saveStats = H.debounce(function () { H.lsSet("stats", stats); }, 800);
  function touch() { lib.ver++; memo = {}; }
  lib.set = function (arr) { lib.tracks = arr; lib.byId = {}; arr.forEach(function (t) { lib.byId[t.id] = t; }); touch(); };
  lib.add = function (t) { if (lib.byId[t.id]) return false; lib.tracks.push(t); lib.byId[t.id] = t; lib.dirty = true; return true; };
  lib.removeWhere = function (fn) { var n = lib.tracks.length; lib.tracks = lib.tracks.filter(function (t) { return !fn(t); }); lib.byId = {}; lib.tracks.forEach(function (t) { lib.byId[t.id] = t; }); if (lib.tracks.length !== n) { lib.dirty = true; touch(); } };
  lib.save = H.debounce(function () { if (lib.demo) return; H.db.set("index", lib.tracks); lib.dirty = false; }, 1500);
  lib.load = function () { return H.db.get("index").then(function (a) { if (a && a.length) lib.set(a); return lib.tracks.length; }); };
  lib.all = function () {
    var key = "all" + (lib.demo ? "d" : "r") + H.prefs.showUnplayable;
    if (memo[key]) return memo[key];
    var src = lib.demo ? H.demo.tracks : lib.tracks;
    return (memo[key] = H.prefs.showUnplayable || lib.demo ? src : src.filter(function (t) { return H.canPlay(t.ext); }));
  };
  function cmpTrack(a, b) { return (a.disc || 1) - (b.disc || 1) || (a.track || 0) - (b.track || 0) || a.title.toLowerCase().localeCompare(b.title.toLowerCase()); }
  lib.albums = function () {
    if (memo.albums) return memo.albums;
    var map = {}, out = [];
    lib.all().forEach(function (t) {
      var k = H.coverKey(t); var a = map[k];
      if (!a) { a = map[k] = { key: k, album: t.album || "unknown album", artist: t.albumArtist || t.artist || "unknown artist", year: t.year || 0, genre: t.genre || "", tracks: [], rep: t }; out.push(a); }
      a.tracks.push(t);
    });
    out.forEach(function (a) { a.tracks.sort(cmpTrack); a.rep = a.tracks[0]; });
    out.sort(function (a, b) { return a.artist.toLowerCase().localeCompare(b.artist.toLowerCase()) || a.album.toLowerCase().localeCompare(b.album.toLowerCase()); });
    return (memo.albums = out);
  };
  lib.artists = function () {
    if (memo.artists) return memo.artists;
    var map = {}, out = [];
    lib.albums().forEach(function (a) {
      var n = a.artist, r = map[n];
      if (!r) { r = map[n] = { name: n, albums: [], tracks: [] }; out.push(r); }
      r.albums.push(a); r.tracks = r.tracks.concat(a.tracks);
    });
    out.sort(function (a, b) { return a.name.toLowerCase().localeCompare(b.name.toLowerCase()); });
    return (memo.artists = out);
  };
  lib.genres = function () {
    if (memo.genres) return memo.genres;
    var map = {}, out = [];
    lib.all().forEach(function (t) { var g = (t.genre || "").trim(); if (!g) return; var r = map[g.toLowerCase()]; if (!r) { r = map[g.toLowerCase()] = { name: g, tracks: [] }; out.push(r); } r.tracks.push(t); });
    out.sort(function (a, b) { return a.name.toLowerCase().localeCompare(b.name.toLowerCase()); });
    return (memo.genres = out);
  };
  lib.songs = function () {
    if (memo.songs) return memo.songs;
    return (memo.songs = lib.all().slice().sort(function (a, b) { return a.title.toLowerCase().localeCompare(b.title.toLowerCase()); }));
  };
  lib.stat = function (id) { return stats[id] || {}; };
  lib.bump = function (id) { var s = stats[id] || (stats[id] = {}); s.p = (s.p || 0) + 1; s.l = Date.now(); saveStats(); memo.hist = null; };
  lib.isFav = function (id) { return !!(stats[id] && stats[id].f); };
  lib.toggleFav = function (id) { var s = stats[id] || (stats[id] = {}); s.f = !s.f; saveStats(); return s.f; };
  lib.history = function (n) {
    return lib.all().filter(function (t) { return stats[t.id] && stats[t.id].l; }).sort(function (a, b) { return stats[b.id].l - stats[a.id].l; }).slice(0, n || 12);
  };
  lib.smart = function () {
    return [
      { id: "s:recent", name: "recently added", smart: true, tracks: function () { return lib.all().slice().sort(function (a, b) { return (b.added || 0) - (a.added || 0); }).slice(0, 100); } },
      { id: "s:most", name: "most played", smart: true, tracks: function () { return lib.all().filter(function (t) { return (stats[t.id] || {}).p; }).sort(function (a, b) { return stats[b.id].p - stats[a.id].p; }).slice(0, 100); } },
      { id: "s:fav", name: "favourites", smart: true, tracks: function () { return lib.all().filter(function (t) { return lib.isFav(t.id); }); } },
      { id: "s:unplayed", name: "unplayed", smart: true, tracks: function () { return lib.all().filter(function (t) { return !(stats[t.id] || {}).p; }); } }
    ];
  };
  lib.userLists = function () { return H.lsGet("playlists", []); };
  lib.saveUserLists = function (l) { H.lsSet("playlists", l); };
  lib.listTracks = function (p) {
    if (p.smart) return p.tracks();
    return (p.ids || []).map(function (id) { return lib.byId[id] || (lib.demo && H.demo.tracks.filter(function (t) { return t.id === id; })[0]); }).filter(Boolean);
  };
  lib.playlists = function () { return lib.smart().concat(lib.userLists()); };
  lib.search = function (q) {
    q = q.toLowerCase().trim(); if (!q) return { songs: [], albums: [], artists: [] };
    var has = function (s) { return (s || "").toLowerCase().indexOf(q) >= 0; };
    return {
      songs: lib.all().filter(function (t) { return has(t.title) || has(t.artist) || has(t.album); }).slice(0, 80),
      albums: lib.albums().filter(function (a) { return has(a.album) || has(a.artist); }).slice(0, 24),
      artists: lib.artists().filter(function (a) { return has(a.name); }).slice(0, 12)
    };
  };

  /* ---------- reading folders and files (needs the browser to allow it) ---------- */
  var scan = H.scan = { running: false, found: 0, tagged: 0, queued: 0, probes: [], error: "", canRead: null, manifest: [], lastRun: 0, mode: "" };
  var SKIP = /^(\.|\$|system volume information|lost\+found|recycle|android|windows|program files|node_modules|ps4$|ps5$|savedata)/i;

  function xhrText(url, bytes) {
    return new Promise(function (res, rej) {
      var x = new XMLHttpRequest();
      try {
        x.open("GET", url, true);
        if (bytes) { x.overrideMimeType("text/plain; charset=x-user-defined"); }
        x.onload = function () { if (x.status === 0 || (x.status >= 200 && x.status < 300)) res(x.responseText); else rej(new Error("status " + x.status)); };
        x.onerror = function () { rej(new Error("blocked or missing")); };
        if (bytes) x.onprogress = function () { if (x.responseText && x.responseText.length >= bytes) { var t = x.responseText; x.abort(); res(t); } };
        x.send();
      } catch (e) { rej(e); }
    });
  }
  function fetchText(url) {
    if (window.fetch && !/^file:/.test(url)) return fetch(url, { cache: "no-store" }).then(function (r) { if (!r.ok) throw new Error("status " + r.status); return r.text(); });
    return xhrText(url);
  }
  function parseListing(text, base) {
    var items = {}, dirs = [], files = [], m;
    function add(resolved) {
      if (resolved.indexOf(base) !== 0 || resolved === base) return;
      var rel = resolved.slice(base.length), isDir = /\/$/.test(rel), body = rel.replace(/\/$/, "");
      if (!body || body.indexOf("/") >= 0 || items[resolved]) return;
      items[resolved] = 1;
      var name; try { name = decodeURIComponent(body); } catch (e) { name = body; }
      (isDir ? dirs : files).push({ name: name, url: isDir && resolved.slice(-1) !== "/" ? resolved + "/" : resolved });
    }
    var reA = /href\s*=\s*(?:"([^"]*)"|'([^']*)')/gi;
    while ((m = reA.exec(text))) { var h = m[1] != null ? m[1] : m[2]; if (/^(#|\?|javascript:|mailto:)/i.test(h)) continue; try { add(new URL(h.replace(/&amp;/g, "&"), base).href); } catch (e) {} }
    var reR = /addRow\("((?:[^"\\]|\\.)*)","((?:[^"\\]|\\.)*)",(\d)/g;
    while ((m = reR.exec(text))) { try { add(new URL(m[2] + (m[3] === "1" ? "/" : ""), base).href); } catch (e) {} }
    return { dirs: dirs, files: files };
  }
  scan.listDir = function (url) {
    if (url.slice(-1) !== "/") url += "/";
    return fetchText(url).then(function (t) { var r = parseListing(t, url); r.raw = t.slice(0, 240); r.ok = true; return r; });
  };
  function readHead(url, n) {
    return xhrText(url, n).then(function (s) {
      var len = Math.min(s.length, n), b = new Uint8Array(len);
      for (var i = 0; i < len; i++) b[i] = s.charCodeAt(i) & 255;
      return b;
    });
  }
  function fromPath(rel) {
    var parts = rel.split("/").filter(Boolean), file = parts.pop() || "", t = {};
    var base = file.replace(/\.[^.]+$/, "");
    var m = /^(\d{1,3})\s*[-_.)]?\s+(.*)$/.exec(base);
    if (m) { t.track = parseInt(m[1], 10); base = m[2]; }
    t.title = base.replace(/_/g, " ").trim() || file;
    if (parts.length >= 2) { t.artist = parts[parts.length - 2]; t.album = parts[parts.length - 1]; }
    else if (parts.length === 1) { t.album = parts[0]; }
    return t;
  }
  function makeTrack(url, rel, tags) {
    var p = fromPath(rel), t = {
      id: url, url: url, ext: H.audioExt(url) || "mp3", added: Date.now(),
      title: tags.title || p.title, artist: tags.artist || p.artist || tags.albumArtist || "unknown artist",
      album: tags.album || p.album || "unknown album", albumArtist: tags.albumArtist || "", track: tags.track || p.track || 0,
      disc: tags.disc || 1, year: tags.year || 0, genre: tags.genre || "", dur: tags.dur || 0
    };
    return t;
  }
  function saveCover(t, pic) {
    var key = H.coverKey(t);
    if (!pic || !pic.data || H.hasCover(key)) return;
    var buf = pic.data.buffer.slice(pic.data.byteOffset, pic.data.byteOffset + pic.data.byteLength);
    if (buf.byteLength > 900000) return;
    H.setCover(key, buf, pic.mime || "image/jpeg");
  }

  scan.roots = function () {
    if (H.q.roots) return H.q.roots.split(",");
    var r = [], i; for (i = 0; i < 8; i++) r.push("file:///mnt/usb" + i + "/");
    r.push("file:///data/Wisp/Downloads/", "file:///data/Music/");
    return r;
  };

  /* step 2: the library file written on a PC. Script tags may load any file: URL. */
  function loadScript(url) {
    return new Promise(function (res) {
      var s = document.createElement("script"); s.async = true;
      window.HOP_LIBRARY = undefined;
      s.onload = function () { var d = window.HOP_LIBRARY; s.remove(); res(d || null); };
      s.onerror = function () { s.remove(); res(null); };
      s.src = url; document.head.appendChild(s);
    });
  }
  function manifestUrls() {
    if (H.q.lib) return H.q.lib.split(",");
    var u = [], i, names = ["hoptunes-library.js", "Music/hoptunes-library.js", "hoptunes/hoptunes-library.js"];
    for (i = 0; i < 8; i++) names.forEach(function (n) { u.push("file:///mnt/usb" + i + "/" + n); });
    names.forEach(function (n) { u.push("file:///data/Wisp/Downloads/" + n); u.push("file:///data/" + n); });
    return u;
  }
  scan.loadManifests = function () {
    var urls = manifestUrls(), found = 0, chain = Promise.resolve();
    scan.manifest = [];
    urls.forEach(function (u) {
      chain = chain.then(function () { return loadScript(u); }).then(function (d) {
        if (!d || !d.tracks) return;
        var base = u.replace(/[^\/]*$/, ""), root = d.base != null ? d.base : "";
        scan.manifest.push({ url: u, count: d.tracks.length });
        d.tracks.forEach(function (r) {
          var url = /^file:/.test(r.p) ? r.p : base + root + r.p.split("/").map(encodeURIComponent).join("/");
          var t = { id: url, url: url, ext: H.audioExt(r.p) || "mp3", added: r.a || Date.now(), title: r.t || fromPath(r.p).title, artist: r.ar || "unknown artist", album: r.al || "unknown album",
            albumArtist: r.aa || "", track: r.n || 0, disc: r.d || 1, year: r.y || 0, genre: r.g || "", dur: r.l || 0, coverUrl: r.c ? (/^file:/.test(r.c) ? r.c : base + r.c.split("/").map(encodeURIComponent).join("/")) : "" };
          if (lib.add(t)) found++;
        });
      });
    });
    return chain.then(function () { return found; });
  };

  /* step 1: scan by reading the drives */
  scan.run = function () {
    if (scan.running) return Promise.resolve();
    scan.running = true; scan.found = 0; scan.tagged = 0; scan.queued = 0; scan.probes = []; scan.error = ""; scan.mode = "reading drives"; scan.lastRun = Date.now();
    H.bus.emit("scan", scan);
    var seen = {}, queue = [], bases = [], roots = scan.roots();
    var chain = roots.reduce(function (p, root) {
      return p.then(function () {
        return scan.listDir(root).then(function (r) {
          scan.canRead = true;
          scan.probes.push({ root: root, ok: true, dirs: r.dirs.length, files: r.files.length, raw: r.raw });
          if (!r.dirs.length && !r.files.length) return;
          var music = r.dirs.filter(function (d) { return /^music$/i.test(d.name); })[0];
          bases.push(music ? music.url : root);
        }, function (e) { scan.probes.push({ root: root, ok: false, err: String(e && e.message || e) }); });
      });
    }, Promise.resolve());
    return chain.then(function () {
      if (!bases.length) { scan.mode = scan.canRead === null ? "blocked" : "no drives"; return; }
      scan.mode = "listing folders";
      return crawl(bases, seen, queue);
    }).then(function () {
      scan.mode = "reading tags"; scan.queued = queue.length; H.bus.emit("scan", scan);
      var gone = [];
      bases.forEach(function (b) { lib.tracks.forEach(function (t) { if (t.url.indexOf(b) === 0 && !seen[t.url]) gone.push(t.id); }); });
      if (gone.length) lib.removeWhere(function (t) { return gone.indexOf(t.id) >= 0; });
      return tagAll(queue.filter(function (q) { return !lib.byId[q.url]; }));
    }).catch(function (e) { scan.error = String(e && e.message || e); }).then(function () {
      scan.running = false; scan.mode = "done"; lib.save(); touch(); H.bus.emit("scan", scan); H.bus.emit("library");
    });
  };
  function crawl(bases, seen, queue) {
    var work = bases.map(function (b) { return { url: b, depth: 0, base: b }; }), cap = 30000;
    function step() {
      var w = work.shift(); if (!w || queue.length > cap) return Promise.resolve();
      return scan.listDir(w.url).then(function (r) {
        r.files.forEach(function (f) { var ext = H.audioExt(f.name); if (ext) { seen[f.url] = 1; queue.push({ url: f.url, rel: f.url.slice(w.base.length), ext: ext }); } });
        if (w.depth < 6) r.dirs.forEach(function (d) { if (!SKIP.test(d.name)) work.push({ url: d.url, depth: w.depth + 1, base: w.base }); });
        scan.queued = queue.length; if (queue.length % 50 === 0) H.bus.emit("scan", scan);
      }, function () {}).then(step);
    }
    return step();
  }
  function tagAll(items) {
    var idx = 0, active = 0, lastUi = 0;
    return new Promise(function (done) {
      function next() {
        while (active < 3 && idx < items.length) { (function (it) { active++; one(it).then(function () { active--; next(); }); })(items[idx++]); }
        if (!active && idx >= items.length) done();
      }
      function one(it) {
        var n = it.ext === "mp3" ? 600000 : it.ext === "flac" ? 600000 : 400000;
        return readHead(it.url, n).then(function (b) { return H.tags.read(b, it.ext); }, function () { return {}; }).then(function (tags) {
          var rel; try { rel = decodeURIComponent(it.rel); } catch (e) { rel = it.rel; }
          var t = makeTrack(it.url, rel, tags);
          if (lib.add(t)) { scan.found++; if (tags.title) scan.tagged++; saveCover(t, tags.pic); }
          if (Date.now() - lastUi > 600) { lastUi = Date.now(); touch(); H.bus.emit("scan", scan); H.bus.emit("library"); lib.save(); }
        });
      }
      next();
    });
  }

  /* what the person sees at start: saved index first, then the library file, then a read of the drives */
  scan.start = function () {
    return lib.load().then(function () {
      H.bus.emit("library");
      return scan.loadManifests();
    }).then(function (n) {
      if (n) { lib.save(); touch(); H.bus.emit("library"); }
      return scan.run();
    }).then(function () {
      lib.demo = lib.tracks.length === 0; touch(); H.bus.emit("library");
    });
  };
})();
