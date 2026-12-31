/* Hop-tunes for PS4 - playback queue over one <audio> element. */
(function () {
  var H = window.H, au = document.getElementById("audio");
  var P = H.player = { queue: [], idx: -1, playing: false, shuffle: !!H.prefs.shuffle, repeat: H.prefs.repeat || "off", errors: 0, lastError: "" };
  au.volume = H.clamp(H.prefs.volume == null ? 0.9 : H.prefs.volume, 0, 1);
  var counted = false, skipping = 0;

  P.cur = function () { return P.queue[P.idx] || null; };
  function srcOf(t) { return t.demo ? H.demo.urlFor(t) : t.url; }
  function load(i, autoplay) {
    P.idx = i; var t = P.cur(); if (!t) return;
    counted = false;
    au.src = srcOf(t);
    try { au.load(); } catch (e) {}
    H.bus.emit("track", t);
    if (autoplay !== false) { var pr = au.play(); if (pr && pr.catch) pr.catch(function () {}); }
  }
  P.playList = function (tracks, i, opts) {
    if (!tracks || !tracks.length) return;
    P.queue = tracks.slice(); skipping = 0;
    if (opts && opts.shuffle) { P.queue = H.shuffle(P.queue); i = 0; }
    load(H.clamp(i || 0, 0, P.queue.length - 1));
  };
  P.playNext = function (t) { if (P.idx < 0) { P.playList([t], 0); return; } P.queue.splice(P.idx + 1, 0, t); H.bus.emit("queue"); };
  P.enqueue = function (t) { if (P.idx < 0) { P.playList([t], 0); return; } P.queue.push(t); H.bus.emit("queue"); };
  P.toggle = function () {
    if (!P.cur()) { var a = H.lib.all(); if (a.length) P.playList(H.shuffle(a), 0); return; }
    if (au.paused) { var pr = au.play(); if (pr && pr.catch) pr.catch(function () {}); } else au.pause();
  };
  P.next = function (auto) {
    if (!P.queue.length) return;
    if (auto && P.repeat === "one") { au.currentTime = 0; au.play(); return; }
    var n = P.idx + 1;
    if (n >= P.queue.length) { if (P.repeat === "all" || !auto) n = 0; else { au.pause(); au.currentTime = 0; H.bus.emit("state"); return; } }
    load(n);
  };
  P.prev = function () {
    if (!P.queue.length) return;
    if (au.currentTime > 4) { au.currentTime = 0; return; }
    load(P.idx > 0 ? P.idx - 1 : P.queue.length - 1);
  };
  P.jump = function (i) { if (i >= 0 && i < P.queue.length) load(i); };
  P.seek = function (frac) { var d = P.duration(); if (d) au.currentTime = H.clamp(frac, 0, 1) * d; };
  P.seekBy = function (s) { var d = P.duration(); au.currentTime = H.clamp(au.currentTime + s, 0, d || au.currentTime + s); };
  P.time = function () { return au.currentTime || 0; };
  P.duration = function () { var d = au.duration; if (!isFinite(d) || !d) { var t = P.cur(); d = t && t.dur || 0; } return d; };
  P.setShuffle = function (on) {
    P.shuffle = on; H.prefs.shuffle = on; H.savePrefs();
    if (on && P.queue.length > 1) { var cur = P.cur(), rest = H.shuffle(P.queue.filter(function (t) { return t !== cur; })); P.queue = [cur].concat(rest); P.idx = 0; }
    H.bus.emit("state");
  };
  P.cycleRepeat = function () { P.repeat = P.repeat === "off" ? "all" : P.repeat === "all" ? "one" : "off"; H.prefs.repeat = P.repeat; H.savePrefs(); H.bus.emit("state"); };
  P.volume = function (d) { au.volume = H.clamp(au.volume + d, 0, 1); H.prefs.volume = au.volume; H.savePrefs(); H.toast("volume " + Math.round(au.volume * 100) + "%"); };

  au.addEventListener("play", function () { P.playing = true; H.bus.emit("state"); });
  au.addEventListener("pause", function () { P.playing = false; H.bus.emit("state"); });
  au.addEventListener("ended", function () { P.next(true); });
  au.addEventListener("loadedmetadata", function () { var t = P.cur(); if (t && isFinite(au.duration) && au.duration > 0) { t.dur = au.duration; } H.bus.emit("time"); });
  au.addEventListener("timeupdate", function () {
    H.bus.emit("time");
    var t = P.cur(); if (!counted && t && au.currentTime > Math.min(25, (P.duration() || 60) * 0.4)) { counted = true; H.lib.bump(t.id); skipping = 0; }
  });
  au.addEventListener("error", function () {
    var t = P.cur(), code = au.error ? au.error.code : 0;
    P.errors++; P.lastError = (t ? t.title : "?") + " (code " + code + ")";
    H.toast("can't play " + (t ? t.title : "that file") + " - skipping");
    if (++skipping < 6 && P.queue.length > 1) setTimeout(function () { P.next(true); }, 400); else { skipping = 0; H.bus.emit("state"); }
  });
  P.playingNow = function () { return !au.paused; };
})();
