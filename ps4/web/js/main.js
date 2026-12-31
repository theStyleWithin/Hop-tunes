/* Hop-tunes for PS4 - start up. */
(function () {
  var H = window.H;
  function boot() {
    H.applyTheme();
    H.buildChrome();
    H.show("collection", {}, { replace: true });
    H.bus.emit("pad");
    if (H.q.np) setTimeout(function () { H.toggleNP(true); }, 300);
    H.scan.start().catch(function (e) { console.error(e); });
    if (H.q.autoplay) setTimeout(function () { var a = H.lib.all(); if (a.length) H.player.playList(a, 0); }, 800);
  }
  window.addEventListener("error", function (e) { try { H.toast("error: " + (e.message || "?")); } catch (x) {} });
  if (document.readyState === "loading") document.addEventListener("DOMContentLoaded", boot); else boot();
})();
