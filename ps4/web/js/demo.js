/* Hop-tunes for PS4 - a small built-in library of generated songs, so the app works before any music is found. */
(function () {
  var H = window.H, urls = {};
  var albums = [
    ["Harbor Lights Collective", "Tidewater", 2022, "Ambient", ["Salt on the Window", "Lantern Keeper", "Breakwater", "Gulls at Noon", "Undertow"]],
    ["Harbor Lights Collective", "Fog Signals", 2021, "Ambient", ["Slack Water", "Low Beam", "Harbor Bell", "Morning Haze"]],
    ["Ines Valdera", "Copper Season", 2023, "Indie", ["Amber Road", "Late Orchard", "Copper Season", "Kitchen Light"]],
    ["Juno Okafor", "Paper Satellites", 2020, "Electronic", ["Orbit Study", "Paper Satellites", "Quiet Array", "Signal Garden"]],
    ["The Lanternists", "Night Market", 2019, "Pop", ["Neon Rain", "Noodle Cart", "Last Train Home", "Paper Lanterns"]]
  ];
  var tracks = [], n = 0;
  albums.forEach(function (a, ai) {
    a[4].forEach(function (title, i) {
      tracks.push({ id: "demo:" + (n++), demo: true, url: "", title: title, artist: a[0], album: a[1], albumArtist: a[0], track: i + 1, disc: 1, year: a[2], genre: a[3], dur: 8, added: 1 + ai, ext: "wav" });
    });
  });
  var scale = [0, 2, 4, 7, 9, 12, 14, 16];
  function wav(seed, secs) {
    var rate = 22050, len = rate * secs, data = new Int16Array(len), base = 196 * Math.pow(2, ((seed % 5) - 2) / 12), r = seed * 9301 + 49297, step = 0.5;
    var noteLen = Math.floor(rate * step), i, nt = 0;
    for (i = 0; i < len; i++) {
      if (i % noteLen === 0) { r = (r * 9301 + 49297) % 233280; nt = scale[r % scale.length]; }
      var local = (i % noteLen) / noteLen, f = base * Math.pow(2, nt / 12), env = Math.min(1, local * 12) * Math.pow(1 - local, 1.4);
      var v = Math.sin(2 * Math.PI * f * i / rate) * 0.5 + Math.sin(2 * Math.PI * f * 2 * i / rate) * 0.15 + Math.sin(2 * Math.PI * base * 0.5 * i / rate) * 0.18;
      data[i] = Math.max(-32767, Math.min(32767, v * env * 9000));
    }
    var buf = new ArrayBuffer(44 + len * 2), dv = new DataView(buf);
    function s(o, t) { for (var k = 0; k < t.length; k++) dv.setUint8(o + k, t.charCodeAt(k)); }
    s(0, "RIFF"); dv.setUint32(4, 36 + len * 2, true); s(8, "WAVE"); s(12, "fmt "); dv.setUint32(16, 16, true); dv.setUint16(20, 1, true);
    dv.setUint16(22, 1, true); dv.setUint32(24, rate, true); dv.setUint32(28, rate * 2, true); dv.setUint16(32, 2, true); dv.setUint16(34, 16, true);
    s(36, "data"); dv.setUint32(40, len * 2, true);
    for (i = 0; i < len; i++) dv.setInt16(44 + i * 2, data[i], true);
    return new Blob([buf], { type: "audio/wav" });
  }
  H.demo = {
    tracks: tracks,
    urlFor: function (t) {
      if (!urls[t.id]) urls[t.id] = URL.createObjectURL(wav(H.hash(t.id), t.dur || 8));
      return urls[t.id];
    }
  };
})();
