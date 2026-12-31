# Hop-tunes PS4 port: plan and decisions

## Approach
Native OpenOrbis tests (hello world, graphics, diagnostics) installed and ran on the console but showed a black screen.
Previous PS4 apps that worked on this console run inside OrbisWeb (a WebKit browser for the PS4, GPL, tested by its author
on firmware 13.52). So the port is a web interface (HTML, CSS, JavaScript) shipped inside an OrbisWeb-based package,
with the same look as Hop-tunes.

## Decisions (from the owner)
- Music first. Other media categories are left out of the first package, and some may come back later.
- No mascot.
- Text colours (rainbow, fire, blue fire, own colour) are kept, rebuilt to be light on the PS4's CPU.
- The app finds music by itself, like the PS4 media player: it scans the USB drives, with no folder adding.
- Interface: keep the Hop-tunes look (Jost font, dark and light themes, accent colours, large lowercase pivots,
  Quickplay, Collection with Artists, Albums, Songs, Genres, Playlists, Now Playing, mini player, controller navigation).
- Video comes later (1080p first; 4K only if the console can do it).

## Open questions (need a test on the console)
- Can a page inside OrbisWeb read the folder listing of `file:///mnt/usb0/`? The app tests this and falls back.
- Which audio and video formats play? The Diagnostics screen reports it.
- How to make the package start on Hop-tunes (patching the OrbisWeb start page and data folder).

## Build notes
- Tools are fetched by `ps4/tools/fetch-toolchain.sh` (pinned, checksummed, kept outside the repository). See `ps4/tools/README.md`.
- Toolchain: OpenOrbis PS4 Toolchain v0.5.2 release (hash 92457ea5cb4b5fe80ca45a578f7899458fec5634143c7091a605cde823941334).
- PkgTool.Core needs OpenSSL 1.1 and DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1.
- OrbisWeb v1.10 package used as the base: OrbisWeb-v01.10.pkg (sha256 43c5e90a4126cc5252e5ac7688aabe5ee9f7a3a64f028f541a49c3e63c029a76).

## Test history
| Test | Result |
|---|---|
| Hello world (HTPS40001) | Installed, ran, black screen, no crash (expected) |
| Graphics (HTPS40002) | Installed, ran, black screen, no crash |
| Diagnostics (HTPS40003) | Installed and ran; result not reported yet |
