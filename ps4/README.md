# Hop-tunes for PS4

A homebrew PS4 port of Hop-tunes, music first. Target console: a PS4 on firmware 13.52 with a GoldHEN-style loader.

This folder holds everything for the port. It does not change the desktop or Android apps.

## Folders
| Folder | What it holds |
|---|---|
| `web/` | The PS4 interface (HTML, CSS and JavaScript), built to run inside OrbisWeb, a WebKit browser for the PS4. Work in progress. |
| `notes/` | Plan, decisions and build notes. Start with `notes/PLAN.md`. |
| `tools/` | Scripts that download the pinned PS4 tools (not stored here) and build the test apps. See `tools/README.md`. |
| `test-apps/` | Sources of the three native test apps (hello world, graphics, diagnostics) used to try the toolchain on a console. |

Test packages (`.pkg` files) are not stored in the repository.

## Status
Early work. See `notes/PLAN.md` for what is decided, what is still unknown and the test history.

## Licence
GPL-3.0-or-later, like the rest of Hop-tunes. The Jost font in `web/fonts` is under the SIL Open Font License (`web/fonts/OFL.txt`).
The packaged app is meant to be built on OrbisWeb (GPL), and the native tests use the OpenOrbis PS4 Toolchain (GPL-3.0).

## Rules for this folder
- No keys, tokens or passwords, and no personal information.
- No session links in files or commit messages.
