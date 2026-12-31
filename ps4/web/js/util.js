/* Hop-tunes for PS4 - helpers. Plain scripts, no modules: file:// pages cannot import modules. */
(function () {
  var H = window.H = window.H || {};
  H.VERSION = "0.1.0";
  H.$ = function (s, r) { return (r || document).querySelector(s); };
  H.$$ = function (s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); };
  H.h = function (tag, attrs) {
    var el = document.createElement(tag), i;
    if (attrs) for (var k in attrs) {
      var v = attrs[k];
      if (v == null || v === false) continue;
      if (k === "class") el.className = v;
      else if (k === "text") el.textContent = v;
      else if (k === "html") el.innerHTML = v;
      else if (k.slice(0, 2) === "on") el.addEventListener(k.slice(2), v);
      else if (k === "style" && typeof v === "object") for (var s in v) el.style[s] = v[s];
      else el.setAttribute(k, v === true ? "" : v);
    }
    for (i = 2; i < arguments.length; i++) add(el, arguments[i]);
    return el;
    function add(p, c) {
      if (c == null || c === false) return;
      if (Array.isArray(c)) { c.forEach(function (x) { add(p, x); }); return; }
      p.appendChild(c.nodeType ? c : document.createTextNode(String(c)));
    }
  };
  H.fmt = function (s) {
    if (!isFinite(s) || s < 0) return "-:--";
    s = Math.floor(s); var m = Math.floor(s / 60), r = s % 60;
    return m + ":" + (r < 10 ? "0" : "") + r;
  };
  H.hash = function (str) {
    var x = 2166136261 >>> 0;
    for (var i = 0; i < str.length; i++) { x ^= str.charCodeAt(i); x = Math.imul(x, 16777619) >>> 0; }
    return x >>> 0;
  };
  H.clamp = function (v, a, b) { return Math.max(a, Math.min(b, v)); };
  H.debounce = function (fn, ms) { var t; return function () { var a = arguments, c = this; clearTimeout(t); t = setTimeout(function () { fn.apply(c, a); }, ms); }; };
  H.shuffle = function (arr) { var a = arr.slice(), i, j, t; for (i = a.length - 1; i > 0; i--) { j = Math.floor(Math.random() * (i + 1)); t = a[i]; a[i] = a[j]; a[j] = t; } return a; };
  H.bus = (function () {
    var m = {};
    return {
      on: function (e, f) { (m[e] = m[e] || []).push(f); },
      off: function (e, f) { if (m[e]) m[e] = m[e].filter(function (x) { return x !== f; }); },
      emit: function (e, d) { (m[e] || []).slice().forEach(function (f) { try { f(d); } catch (x) { console.error(x); } }); }
    };
  })();
  var toastTimer;
  H.toast = function (msg) {
    var t = document.getElementById("toast"); if (!t) return;
    t.textContent = msg; t.className = "on";
    clearTimeout(toastTimer); toastTimer = setTimeout(function () { t.className = ""; }, 2200);
  };
  H.q = (function () { var o = {}; location.search.replace(/^\?/, "").split("&").forEach(function (p) { if (!p) return; var kv = p.split("="); o[decodeURIComponent(kv[0])] = decodeURIComponent(kv[1] || ""); }); return o; })();
  H.icons = {
    prev: '<svg viewBox="0 0 24 24"><path d="M6 5v14M19 5L9 12l10 7z"/></svg>',
    next: '<svg viewBox="0 0 24 24"><path d="M18 5v14M5 5l10 7-10 7z"/></svg>',
    play: '<svg viewBox="0 0 24 24"><path d="M7 4.5l13 7.5-13 7.5z" fill="currentColor"/></svg>',
    pause: '<svg viewBox="0 0 24 24"><path d="M8 5v14M16 5v14" stroke-width="2.4"/></svg>',
    heart: '<svg viewBox="0 0 24 24"><path d="M12 20s-7-4.6-9-9.2C1.8 7.2 4 4.5 7 4.5c2 0 3.7 1.2 5 3 1.3-1.8 3-3 5-3 3 0 5.2 2.7 4 6.3-2 4.6-9 9.2-9 9.2z"/></svg>',
    shuffle: '<svg viewBox="0 0 24 24"><path d="M3 7h4c4 0 6 10 10 10h4M3 17h4c1.5 0 2.7-1.2 3.8-2.8M14 8.3C15 7.5 16 7 17 7h4M18 4l3 3-3 3M18 14l3 3-3 3"/></svg>',
    repeat: '<svg viewBox="0 0 24 24"><path d="M4 11V9a3 3 0 013-3h12M16 3l3 3-3 3M20 13v2a3 3 0 01-3 3H5M8 21l-3-3 3-3"/></svg>',
    back: '<svg viewBox="0 0 24 24"><path d="M15 5l-7 7 7 7"/></svg>'
  };
})();
