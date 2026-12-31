/* Hop-tunes for PS4 - theme, accent, and the animated text colours.
   The desktop app paints text with shaders. Here ONE timer (8 per second) writes plain colours onto a few elements. */
(function () {
  var H = window.H, root = document.documentElement;
  H.ACCENTS = ["#4fd1c5", "#f2c94c", "#ff6b8b", "#7aa2ff", "#9be15d", "#ff9f43", "#c792ea"];
  H.CUSTOMS = ["#ffd166", "#ff6b8b", "#4fd1c5", "#7aa2ff", "#c792ea", "#9be15d", "#ffffff"];
  H.MODES = ["theme", "rainbow", "fire", "bluefire", "custom"];
  H.AREAS = [["pivots", "Main headings"], ["tabs", "Sub tabs"], ["titles", "Section titles"], ["rows", "Playing song in lists"], ["nowplaying", "Now Playing title"], ["accent", "Accent colour"]];
  var SEL = { pivots: "#pivots a.on", tabs: ".subtabs a.on", titles: ".hdr, .dj h3, .upnext h4", rows: ".row.cur .t", nowplaying: ".np .title" };
  var timer = null, t0 = Date.now();

  H.applyTheme = function () {
    var p = H.prefs;
    root.setAttribute("data-theme", p.theme === "light" ? "light" : "dark");
    root.classList.toggle("reduce", !!p.reduceMotion);
    root.style.fontSize = p.bigText ? "1.45vw" : "";
    root.style.setProperty("--accent", p.accent);
    var light = p.theme === "light";
    root.style.setProperty("--ink", light ? "#ffffff" : "#111113");
    H.fxRefresh();
  };

  function anim() { var m = H.prefs.tx; for (var k in m) if (m[k] === "rainbow" || m[k] === "fire" || m[k] === "bluefire") return true; return false; }
  function colour(mode, i, t, a) {
    var light = H.prefs.theme === "light", l = light ? -14 : 0, s;
    if (mode === "rainbow") return "hsl(" + Math.floor((t * 60 + i * 28) % 360) + ",85%," + (62 + l) + "%)";
    if (mode === "fire") { s = Math.sin(t * 3.1 + i * 0.9); return "hsl(" + Math.floor(14 + 22 * (s * 0.5 + 0.5)) + ",100%," + Math.floor(54 + l + 8 * Math.sin(t * 5 + i)) + "%)"; }
    if (mode === "bluefire") { s = Math.sin(t * 3.1 + i * 0.9); return "hsl(" + Math.floor(196 + 26 * (s * 0.5 + 0.5)) + ",100%," + Math.floor(58 + l + 8 * Math.sin(t * 5 + i)) + "%)"; }
    return H.prefs.txColor[a] || "#ffd166";
  }
  function tick() {
    var t = (Date.now() - t0) / 1000, m = H.prefs.tx, a, els, i, mode;
    for (a in SEL) {
      mode = m[a]; els = document.querySelectorAll(SEL[a]);
      for (i = 0; i < els.length; i++) els[i].style.color = mode === "theme" ? "" : colour(mode, i, t, a);
    }
    mode = m.accent;
    if (mode === "theme") root.style.setProperty("--accent", H.prefs.accent);
    else { var c = colour(mode, 0, t, "accent"); root.style.setProperty("--accent", c); }
  }
  H.fxRefresh = function () {
    clearInterval(timer); timer = null;
    var m = H.prefs.tx, any = false, k;
    for (k in m) if (m[k] !== "theme") any = true;
    if (!any) { tick(); return; }
    tick();
    if (anim() && !H.prefs.reduceMotion) timer = setInterval(tick, 125);
  };
  /* new elements appear when views change: colour them at once */
  H.bus.on("viewchange", function () { tick(); });
})();
