# Packaging Hop-tunes @VERSION@ for Debian and Ubuntu

This kit is a ready Debian source package: `debian/` plus the upstream tarball
`hop-tunes_@VERSION@.orig.tar.gz` (sha256 `@SHA256@`, the same file as the GitHub release's
`hop-tunes-@VERSION@.tar.gz`). Hop-tunes' release pipeline built it with `dpkg-buildpackage` on Debian 12
and ran `lintian` on the result (on Debian 12 and on Debian 13); the release `.deb` (the same recipe plus the two optional engines) was then
installed on Debian 12, Debian 13 and Ubuntu 24.04 (Debian 13 has its own build, because its libraries are named differently) and run through the app's self-test. It is a starting point: a Debian maintainer must
review it (the Maintainer line is a placeholder) before it is uploaded anywhere.

## Build it

```sh
sudo apt install build-essential debhelper devscripts fakeroot
tar xzf hop-tunes-@VERSION@-debian-kit.tar.gz && cd hop-tunes-@VERSION@-debian-kit
tar xzf hop-tunes_@VERSION@.orig.tar.gz            # makes hop-tunes-@VERSION@/
cp -r debian hop-tunes-@VERSION@/
cd hop-tunes-@VERSION@
sudo apt build-dep ./                              # or: sudo mk-build-deps -i
dpkg-buildpackage -us -uc -b                       # the .deb lands one folder up
sudo apt install ../hop-tunes_@VERSION@-1_*.deb
hop-tunes --version                                # prints "hop-tunes @VERSION@"
```

## What this package is, and is not

- It is the **policy build**: nothing is downloaded while building. Hop-tunes' two optional engines
  are therefore not inside it: **Notesy** (the offline chat friend) needs `llama-server` from
  llama.cpp, and **voice commands** need the Vosk library and its model. Both are off by default and
  say plainly what is missing. The AppImage, the Flatpak, the Windows installer and the `.deb` attached
  to the GitHub release (built with `HOPTUNES_FULL=1`) carry them.
- Qt 6.4 or newer is required (Debian 12 and Ubuntu 22.04 backports or later, Ubuntu 24.04, Debian 13).
- `debian/copyright` is short: the whole of Hop-tunes is under the REE 2.0 licence (not OSI-approved: check the maintainer accepts it for main or contrib). A Debian maintainer should
  review it against `THIRD_PARTY_NOTICES.md` in the source.

## Later releases

Each Hop-tunes release has a fresh kit: replace `debian/changelog` and the orig tarball, keep your own
Maintainer line.
