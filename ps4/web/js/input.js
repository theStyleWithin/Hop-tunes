/* Hop-tunes for PS4 - gamepad (DualShock 4 through OrbisWeb), keyboard and pointer, all moving the same focus ring.
   Cross select, Circle back, Square play/pause, Triangle search, L1/R1 switch main page, L2/R2 previous/next song,
   Options song menu, D-pad and left stick move. Left/right on the seek bar skip 10 s. */
(function () {
  var H = window.H, cur = null;
  var inp = H.input = { pad: false, padId: "", last: "", seen: 0 };

  function scope() { return H.$(".menu") || H.$(".np") || H.$("#app"); }
  function visible(el) { var r = el.getBoundingClientRect(); return r.width > 0 && r.height > 0 && r.bottom > -4 && r.top < window.innerHeight + 4000; }
  H.focus = function (el, noScroll) {
    if (!el) return;
    if (cur && cur !== el) cur.classList.remove("fx");
    cur = el; el.classList.add("fx");
    if (!noScroll) {
      var st = H.$("#stage");
      if (st && st.contains(el)) {
        var r = el.getBoundingClientRect(), s = st.getBoundingClientRect(), pad = 24;
        if (r.top < s.top + pad) st.scrollTop -= (s.top + pad - r.top);
        else if (r.bottom > s.bottom - pad) st.scrollTop += (r.bottom - s.bottom + pad);
      }
    }
    H.bus.emit("focus", el);
  };
  H.focused = function () { return cur && document.body.contains(cur) ? cur : null; };
  H.focusFirst = function (root) {
    var els = H.$$("[data-f]", root || scope()).filter(visible);
    var pick = els.filter(function (e) { return e.dataset.f === "first"; })[0] || els.filter(function (e) { return !e.closest("#pivots") && !e.closest("#mini"); })[0] || els[0];
    if (pick) H.focus(pick, true);
  };
  function move(dx, dy) {
    var f = H.focused(), sc = scope(); inp.moved = true;
    var all = H.$$("[data-f]", sc).filter(visible);
    if (!all.length) return;
    if (!f || all.indexOf(f) < 0) { H.focusFirst(sc); return; }
    var a = f.getBoundingClientRect(), ax = a.left + a.width / 2, ay = a.top + a.height / 2, best = null, bs = 1e18;
    all.forEach(function (e) {
      if (e === f) return;
      var r = e.getBoundingClientRect(), x = r.left + r.width / 2, y = r.top + r.height / 2, ddx = x - ax, ddy = y - ay, prim, sec;
      if (dx) { if (ddx * dx <= 2) return; prim = Math.abs(ddx); var vg = Math.max(0, Math.max(a.top - r.bottom, r.top - a.bottom)); if (vg > 0 && vg > a.height) return; sec = vg + Math.abs(ddy) * 0.15; }
      else { if (ddy * dy <= 2) return; prim = Math.abs(ddy); var hg = Math.max(0, Math.max(a.left - r.right, r.left - a.right)); sec = hg + Math.abs(ddx) * 0.05; if (hg > a.width * 1.5 + 200) return; }
      var s = prim + sec * 3; if (s < bs) { bs = s; best = e; }
    });
    if (best) H.focus(best);
    else if (dy > 0) { var st = H.$("#stage"); if (st && !H.$(".np") && !H.$(".menu")) st.scrollTop += 120; }
  }
  H.activate = function () { var f = H.focused(); if (f) f.click(); };

  var ACT = {
    up: function () { move(0, -1); }, down: function () { move(0, 1); },
    left: function () { var f = H.focused(); if (f && f.dataset.seek) H.player.seekBy(-10); else move(-1, 0); },
    right: function () { var f = H.focused(); if (f && f.dataset.seek) H.player.seekBy(10); else move(1, 0); },
    select: H.activate,
    back: function () { H.back(); },
    play: function () { H.player.toggle(); },
    search: function () { H.show("search", {}); },
    menu: function () { var f = H.focused(); if (f && f.dataset.track) H.trackMenu(f.dataset.track); else if (H.player.cur()) H.trackMenu(H.player.cur().id); },
    l1: function () { H.pivotStep(-1); }, r1: function () { H.pivotStep(1); },
    l2: function () { H.player.prev(); }, r2: function () { H.player.next(); },
    np: function () { H.toggleNP(); },
    volup: function () { H.player.volume(0.05); }, voldn: function () { H.player.volume(-0.05); }
  };
  var fsTried = 0;
  function goFull() { if (fsTried > 3 || document.fullscreenElement || document.webkitFullscreenElement) return; fsTried++; try { var d = document.documentElement, f = d.requestFullscreen || d.webkitRequestFullscreen; if (f) { var r = f.call(d); if (r && r.catch) r.catch(function () {}); } } catch (e) {} }
  inp.fire = function (a) { inp.last = a; goFull(); if (ACT[a]) ACT[a](); };

  /* keyboard */
  var KEYS = { ArrowUp: "up", ArrowDown: "down", ArrowLeft: "left", ArrowRight: "right", Enter: "select", Escape: "back", Backspace: "back", " ": "play", "/": "search", "[": "l1", "]": "r1", ",": "l2", ".": "r2", n: "np", m: "menu", "+": "volup", "=": "volup", "-": "voldn" };
  window.addEventListener("keydown", function (e) {
    if (e.target && e.target.tagName === "INPUT") { if (e.key === "Escape") e.target.blur(); return; }
    var a = KEYS[e.key]; if (!a) return;
    e.preventDefault(); inp.fire(a);
  });
  /* pointer: a click focuses what it hit */
  document.addEventListener("mousemove", function () { document.body.classList.add("ptr"); }, { passive: true });
  document.addEventListener("click", function (e) { var f = e.target.closest && e.target.closest("[data-f]"); if (f && f !== cur) H.focus(f, true); }, true);

  /* gamepad */
  var held = {}, nextRep = {}, REP_FIRST = 380, REP_NEXT = 110;
  var MAP = { 0: "select", 1: "back", 2: "play", 3: "search", 4: "l1", 5: "r1", 6: "l2", 7: "r2", 9: "menu", 12: "up", 13: "down", 14: "left", 15: "right", 10: "np", 11: "np" };
  var REPEAT = { up: 1, down: 1, left: 1, right: 1 };
  function poll() {
    var pads = navigator.getGamepads ? navigator.getGamepads() : [], p = null, i;
    for (i = 0; i < pads.length; i++) if (pads[i] && pads[i].connected) { p = pads[i]; break; }
    if (p) {
      if (!inp.pad) { inp.pad = true; inp.padId = p.id; H.bus.emit("pad"); }
      var now = Date.now(), want = {};
      for (var b in MAP) if (p.buttons[b] && p.buttons[b].pressed) want[MAP[b]] = 1;
      var ax = p.axes[0] || 0, ay = p.axes[1] || 0;
      if (ax < -0.6) want.left = 1; if (ax > 0.6) want.right = 1; if (ay < -0.6) want.up = 1; if (ay > 0.6) want.down = 1;
      if (p.axes.length > 3) { var ry = p.axes[3] || 0; if (ry < -0.7) want.volup = 1; if (ry > 0.7) want.voldn = 1; }
      for (var a in want) {
        if (!held[a]) { held[a] = 1; nextRep[a] = now + REP_FIRST; inp.seen++; inp.fire(a); }
        else if ((REPEAT[a] || a === "volup" || a === "voldn") && now >= nextRep[a]) { nextRep[a] = now + REP_NEXT; inp.fire(a); }
      }
      for (var h in held) if (!want[h]) delete held[h];
    } else if (inp.pad) { inp.pad = false; H.bus.emit("pad"); }
    window.requestAnimationFrame(poll);
  }
  window.addEventListener("gamepadconnected", function () { /* some browsers only list pads after the first press */ });
  window.requestAnimationFrame(poll);
})();
