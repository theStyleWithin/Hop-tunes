/* Hop-tunes for PS4 - generated album art (used when a track has no cover): five simple motifs on flat colours. */
(function () {
  var H = window.H, cache = {};
  var pal = [["#1f5163", "#f2c94c"], ["#cfd8de", "#37474f"], ["#7a3345", "#f4a261"], ["#1f2f3f", "#e8f1f5"], ["#120d1c", "#ff6b8b"], ["#2d4a3e", "#f6e7c1"], ["#3a2f5b", "#9ad1d4"], ["#5a3a2e", "#f0c27b"]];
  H.art = function (seed) {
    seed = seed || "?";
    if (cache[seed]) return cache[seed];
    var n = H.hash(seed), c = pal[n % pal.length], motif = (n >> 3) % 5, bg = c[0], fg = c[1], body = "", i;
    if (motif === 0) for (i = 1; i <= 6; i++) body += '<circle cx="100" cy="100" r="' + (i * 14) + '" fill="none" stroke="' + fg + '" stroke-width="5"/>';
    else if (motif === 1) for (i = 0; i < 9; i++) body += '<rect x="30" y="' + (24 + i * 18) + '" width="' + (60 + ((n >> i) % 5) * 22) + '" height="9" fill="' + fg + '"/>';
    else if (motif === 2) body = '<circle cx="100" cy="92" r="50" fill="' + fg + '"/><rect x="0" y="120" width="200" height="80" fill="#000" opacity=".35"/>';
    else if (motif === 3) for (i = 1; i < 5; i++) body += '<ellipse cx="100" cy="100" rx="' + (i * 22) + '" ry="' + (i * 9) + '" fill="none" stroke="' + fg + '" stroke-width="2"/>';
    else for (i = 0; i < 25; i++) if (((n >> (i % 20)) ^ i) & 1) body += '<rect x="' + (14 + (i % 5) * 34) + '" y="' + (14 + Math.floor(i / 5) * 34) + '" width="28" height="28" fill="' + fg + '" opacity="' + (0.5 + ((i * 7) % 5) / 10) + '"/>';
    var svg = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 200"><rect width="200" height="200" fill="' + bg + '"/>' + body + '</svg>';
    return (cache[seed] = "data:image/svg+xml;charset=utf-8," + encodeURIComponent(svg));
  };
  /* covers read from tags: key -> blob URL (null = none). loaded lazily from IndexedDB */
  var covers = {}, pending = {};
  H.coverKey = function (t) { return (t.albumArtist || t.artist || "") + "\u0001" + (t.album || ""); };
  H.coverSrc = function (t, img) {
    var key = H.coverKey(t), seed = key;
    if (covers[key]) return covers[key];
    if (covers[key] === undefined && !pending[key]) {
      pending[key] = true;
      H.db.get("cover:" + key).then(function (rec) {
        pending[key] = false;
        if (rec && rec.buf) { try { covers[key] = URL.createObjectURL(new Blob([rec.buf], { type: rec.mime || "image/jpeg" })); } catch (e) { covers[key] = null; } }
        else covers[key] = null;
        if (covers[key]) H.bus.emit("cover", key);
      });
    }
    return H.art(seed);
  };
  H.setCover = function (key, buf, mime) { H.db.set("cover:" + key, { buf: buf, mime: mime }); try { covers[key] = URL.createObjectURL(new Blob([buf], { type: mime })); H.bus.emit("cover", key); } catch (e) {} };
  H.hasCover = function (key) { return !!covers[key]; };
  /* an <img> that upgrades itself to the real cover when it is read */
  H.img = function (t, cls) {
    var im = document.createElement("img"); if (cls) im.className = cls;
    im.alt = ""; im.decoding = "async"; im.src = H.coverSrc(t);
    im.dataset.ck = H.coverKey(t);
    return im;
  };
  H.bus.on("cover", function (key) {
    H.$$("img[data-ck]").forEach(function (im) { if (im.dataset.ck === key && covers[key] && im.src !== covers[key]) im.src = covers[key]; });
  });
})();
