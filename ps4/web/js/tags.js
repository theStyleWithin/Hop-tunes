/* Hop-tunes for PS4 - reads tags from the first bytes of a file: ID3v2 (mp3), FLAC, MP4 (m4a). No libraries. */
(function () {
  var H = window.H;
  function be32(b, o) { return ((b[o] << 24) | (b[o + 1] << 16) | (b[o + 2] << 8) | b[o + 3]) >>> 0; }
  function le32(b, o) { return (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0; }
  function ss(b, o) { return ((b[o] & 127) << 21) | ((b[o + 1] & 127) << 14) | ((b[o + 2] & 127) << 7) | (b[o + 3] & 127); }
  function latin1(b, s, e) { var o = ""; for (var i = s; i < e && b[i] !== 0; i++) o += String.fromCharCode(b[i]); return o; }
  function utf8(b, s, e) {
    try { return new TextDecoder("utf-8").decode(b.subarray(s, e)).replace(/\u0000[\s\S]*$/, ""); }
    catch (x) { return latin1(b, s, e); }
  }
  function utf16(b, s, e, forceBE) {
    var le = !forceBE, i = s;
    if (b[i] === 0xFF && b[i + 1] === 0xFE) { le = true; i += 2; } else if (b[i] === 0xFE && b[i + 1] === 0xFF) { le = false; i += 2; }
    var out = "";
    for (; i + 1 < e; i += 2) { var c = le ? (b[i] | (b[i + 1] << 8)) : ((b[i] << 8) | b[i + 1]); if (c === 0) break; out += String.fromCharCode(c); }
    return out;
  }
  function text(b, s, e, enc) { return enc === 1 ? utf16(b, s, e, false) : enc === 2 ? utf16(b, s, e, true) : enc === 3 ? utf8(b, s, e) : latin1(b, s, e); }
  function endOfStr(b, s, e, enc) { var i = s; if (enc === 1 || enc === 2) { while (i + 1 < e && !(b[i] === 0 && b[i + 1] === 0)) i += 2; return i + 2; } while (i < e && b[i] !== 0) i++; return i + 1; }
  function num(s) { var m = /^\s*(\d+)/.exec(s || ""); return m ? parseInt(m[1], 10) : 0; }
  function year(s) { var m = /(\d{4})/.exec(s || ""); return m ? parseInt(m[1], 10) : 0; }

  function id3(b) {
    if (b.length < 10 || b[0] !== 0x49 || b[1] !== 0x44 || b[2] !== 0x33) return null;
    var ver = b[3], flags = b[5], size = ss(b, 6), pos = 10, end = Math.min(b.length, 10 + size), t = {}, pics = [];
    if (flags & 0x40 && ver >= 3) { var xs = ver === 4 ? ss(b, pos) : be32(b, pos); pos += (ver === 4 ? xs : xs + 4); }
    var idLen = ver === 2 ? 3 : 4, hdr = ver === 2 ? 6 : 10;
    while (pos + hdr <= end) {
      var id = latin1(b, pos, pos + idLen);
      if (!id || !/^[A-Z0-9]+$/.test(id)) break;
      var fs = ver === 2 ? ((b[pos + 3] << 16) | (b[pos + 4] << 8) | b[pos + 5]) : ver === 4 ? ss(b, pos + 4) : be32(b, pos + 4);
      var s = pos + hdr, e = s + fs;
      if (fs <= 0 || e > b.length) { if (id === "APIC" || id === "PIC") break; if (e > b.length) break; }
      var enc = b[s];
      switch (id) {
        case "TIT2": case "TT2": t.title = text(b, s + 1, e, enc); break;
        case "TPE1": case "TP1": t.artist = text(b, s + 1, e, enc).split(/\u0000|\/\//)[0]; break;
        case "TALB": case "TAL": t.album = text(b, s + 1, e, enc); break;
        case "TPE2": case "TP2": t.albumArtist = text(b, s + 1, e, enc); break;
        case "TRCK": case "TRK": t.track = num(text(b, s + 1, e, enc)); break;
        case "TPOS": case "TPA": t.disc = num(text(b, s + 1, e, enc)); break;
        case "TYER": case "TYE": case "TDRC": if (!t.year) t.year = year(text(b, s + 1, e, enc)); break;
        case "TCON": case "TCO": t.genre = text(b, s + 1, e, enc).replace(/^\(\d+\)/, "").trim(); break;
        case "TLEN": t.dur = num(text(b, s + 1, e, enc)) / 1000; break;
        case "APIC": case "PIC":
          var p = s + 1, mime;
          if (id === "PIC") { mime = "image/" + latin1(b, p, p + 3).toLowerCase().replace("jpg", "jpeg"); p += 3; }
          else { var me = endOfStr(b, p, e, 0); mime = latin1(b, p, me - 1) || "image/jpeg"; p = me; }
          var ptype = b[p]; p++;
          p = endOfStr(b, p, e, enc);
          if (e <= b.length && e > p) pics.push({ type: ptype, mime: /\//.test(mime) ? mime : "image/" + mime, data: b.subarray(p, e) });
          break;
      }
      pos = e;
    }
    if (pics.length) t.pic = pics.filter(function (x) { return x.type === 3; })[0] || pics[0];
    return t;
  }

  function flac(b) {
    if (b[0] !== 0x66 || b[1] !== 0x4C || b[2] !== 0x61 || b[3] !== 0x43) return null;
    var pos = 4, t = {}, last = false;
    while (!last && pos + 4 <= b.length) {
      var hd = b[pos]; last = !!(hd & 128); var type = hd & 127, len = (b[pos + 1] << 16) | (b[pos + 2] << 8) | b[pos + 3], d = pos + 4;
      if (d + len > b.length) { if (type !== 0 && type !== 4) break; if (d + len > b.length) break; }
      if (type === 0 && len >= 18) {
        var sr = (b[d + 10] << 12) | (b[d + 11] << 4) | (b[d + 12] >> 4), total = (b[d + 13] & 15) * 4294967296 + be32(b, d + 14);
        if (sr) t.dur = total / sr;
      } else if (type === 4) {
        var o = d, vl = le32(b, o); o += 4 + vl; var n = le32(b, o); o += 4;
        for (var i = 0; i < n && o + 4 <= d + len; i++) {
          var l = le32(b, o); o += 4; var s = utf8(b, o, o + l); o += l;
          var eq = s.indexOf("="); if (eq < 0) continue;
          var k = s.slice(0, eq).toUpperCase(), v = s.slice(eq + 1);
          if (k === "TITLE") t.title = v; else if (k === "ARTIST") t.artist = t.artist || v; else if (k === "ALBUM") t.album = v;
          else if (k === "ALBUMARTIST") t.albumArtist = v; else if (k === "TRACKNUMBER") t.track = num(v); else if (k === "DISCNUMBER") t.disc = num(v);
          else if (k === "DATE" || k === "YEAR") t.year = year(v); else if (k === "GENRE") t.genre = v;
        }
      } else if (type === 6) {
        var p = d, ptype = be32(b, p); p += 4; var ml = be32(b, p); p += 4; var mime = latin1(b, p, p + ml); p += ml;
        var dl = be32(b, p); p += 4 + dl + 16; var pl = be32(b, p); p += 4;
        if (p + pl <= b.length && (!t.pic || ptype === 3)) t.pic = { type: ptype, mime: mime || "image/jpeg", data: b.subarray(p, p + pl) };
      }
      pos = d + len;
    }
    return t;
  }

  function mp4(b) {
    var t = {};
    function atoms(s, e, fn) {
      var p = s;
      while (p + 8 <= e) {
        var sz = be32(b, p), type = latin1(b, p + 4, p + 8), hl = 8;
        if (sz === 1) { sz = be32(b, p + 12); hl = 16; } else if (sz === 0) sz = e - p;
        if (sz < hl) break;
        var end = p + sz;
        if (fn(type, p + hl, Math.min(end, e), end > e)) return;
        p = end;
      }
    }
    function dataOf(s, e) {
      var out = null;
      atoms(s, e, function (ty, ds, de) { if (ty === "data") { out = { flags: (b[ds + 1] << 16) | (b[ds + 2] << 8) | b[ds + 3], s: ds + 8, e: de }; return true; } });
      return out;
    }
    atoms(0, b.length, function (ty, s, e, cut) {
      if (ty !== "moov") return false;
      atoms(s, e, function (t2, s2, e2) {
        if (t2 === "mvhd") {
          var v = b[s2], ts = be32(b, s2 + (v ? 20 : 12)), du = v ? be32(b, s2 + 28) : be32(b, s2 + 16);
          if (ts) t.dur = du / ts;
        } else if (t2 === "udta") {
          atoms(s2, e2, function (t3, s3, e3) {
            if (t3 !== "meta") return false;
            atoms(s3 + 4, e3, function (t4, s4, e4) {
              if (t4 !== "ilst") return false;
              atoms(s4, e4, function (it, is, ie) {
                var d = dataOf(is, ie); if (!d) return false;
                var str = function () { return utf8(b, d.s, d.e); };
                if (it === "\u00A9nam") t.title = str(); else if (it === "\u00A9ART") t.artist = str(); else if (it === "\u00A9alb") t.album = str();
                else if (it === "aART") t.albumArtist = str(); else if (it === "\u00A9gen") t.genre = str(); else if (it === "\u00A9day") t.year = year(str());
                else if (it === "trkn" && d.e - d.s >= 4) t.track = (b[d.s + 2] << 8) | b[d.s + 3];
                else if (it === "disk" && d.e - d.s >= 4) t.disc = (b[d.s + 2] << 8) | b[d.s + 3];
                else if (it === "covr" && d.e <= b.length) t.pic = { type: 3, mime: d.flags === 14 ? "image/png" : "image/jpeg", data: b.subarray(d.s, d.e) };
                return false;
              });
              return true;
            });
            return true;
          });
        }
        return false;
      });
      return true;
    });
    return t;
  }

  H.tags = {
    read: function (b, ext) {
      try {
        if (ext === "mp3" || (b[0] === 0x49 && b[1] === 0x44 && b[2] === 0x33)) return id3(b) || {};
        if (ext === "flac") return flac(b) || {};
        if (ext === "m4a" || ext === "mp4" || ext === "aac" && b[4] === 0x66) return mp4(b) || {};
      } catch (e) { console.error("tags", e); }
      return {};
    }
  };
})();
