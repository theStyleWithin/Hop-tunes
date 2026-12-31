/* Hop-tunes for PS4 - preferences (localStorage) and the library index (IndexedDB, with a memory fallback). */
(function () {
  var H = window.H;
  var KEY = "hop.prefs.v1";
  var defaults = {
    theme: "dark", accent: "#4fd1c5", reduceMotion: false, visualizer: false, bigText: false,
    tx: { pivots: "theme", tabs: "theme", titles: "theme", rows: "theme", accent: "theme", nowplaying: "theme" },
    txColor: { pivots: "#ffd166", tabs: "#ffd166", titles: "#ffd166", rows: "#ffd166", accent: "#ffd166", nowplaying: "#ffd166" },
    reactMusic: false, volume: 0.9, shuffle: false, repeat: "off", showUnplayable: false
  };
  function merge(a, b) { var o = {}, k; for (k in a) o[k] = (a[k] && typeof a[k] === "object" && !Array.isArray(a[k])) ? merge(a[k], (b && b[k]) || {}) : (b && b[k] !== undefined ? b[k] : a[k]); return o; }
  var prefs;
  try { prefs = merge(defaults, JSON.parse(localStorage.getItem(KEY) || "{}")); } catch (e) { prefs = merge(defaults, {}); }
  H.prefs = prefs;
  H.savePrefs = H.debounce(function () { try { localStorage.setItem(KEY, JSON.stringify(prefs)); } catch (e) {} }, 300);
  H.lsGet = function (k, d) { try { var v = localStorage.getItem("hop." + k); return v == null ? d : JSON.parse(v); } catch (e) { return d; } };
  H.lsSet = function (k, v) { try { localStorage.setItem("hop." + k, JSON.stringify(v)); } catch (e) {} };

  /* tiny key/value store over IndexedDB; falls back to memory when IndexedDB is missing */
  var mem = {}, dbp = null;
  function open() {
    if (dbp) return dbp;
    dbp = new Promise(function (res) {
      try {
        var r = indexedDB.open("hoptunes", 1);
        r.onupgradeneeded = function () { r.result.createObjectStore("kv"); };
        r.onsuccess = function () { res(r.result); };
        r.onerror = function () { res(null); };
      } catch (e) { res(null); }
    });
    return dbp;
  }
  H.db = {
    ok: null,
    get: function (k) {
      return open().then(function (db) {
        if (!db) { H.db.ok = false; return mem[k]; }
        H.db.ok = true;
        return new Promise(function (res) {
          try { var q = db.transaction("kv").objectStore("kv").get(k); q.onsuccess = function () { res(q.result); }; q.onerror = function () { res(undefined); }; } catch (e) { res(undefined); }
        });
      });
    },
    set: function (k, v) {
      return open().then(function (db) {
        if (!db) { mem[k] = v; return false; }
        return new Promise(function (res) {
          try { var t = db.transaction("kv", "readwrite"); t.objectStore("kv").put(v, k); t.oncomplete = function () { res(true); }; t.onerror = function () { res(false); }; } catch (e) { mem[k] = v; res(false); }
        });
      });
    }
  };
})();
