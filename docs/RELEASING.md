# Releasing Hop-tunes

A release is one git tag. Everything else is automatic and checked before it is published.

## Cut a release

1. Make sure `main` is green (build, appimage, flatpak and release-kit checks).
2. Set the version in `CMakeLists.txt` (`project(hop-tunes VERSION x.y.z ...)`), add a
   `## [x.y.z] - YYYY-MM-DD` section to `CHANGELOG.md` and a `<release>` entry to
   `packaging/io.github.thestylewithin.Hop-tunes.metainfo.xml`. Merge that.
   Optional: `docs/release-notes/x.y.z.md` holds hand-written release notes; its first line (`# title`) becomes the
   release title and the rest the release text. Without it the title is "Hop-tunes x.y.z" and the text is the changelog section.
3. Tag and push: run `tools/release.sh` (add `--dry-run` to only check). It reads the version from `CMakeLists.txt` on `origin/main`,
   checks the changelog section, the metainfo entry and that CI on that commit has finished green (the known `floor` failure is allowed),
   asks "tag and push?", then makes the annotated tag `vx.y.z` and pushes it. By hand it is
   `git tag -a vx.y.z origin/main -m "Hop-tunes x.y.z" && git push origin vx.y.z`.

## What the tag produces

| Workflow | Checks first | Then attaches to the `vx.y.z` release |
|---|---|---|
| appimage | builds on glibc 2.35; runs the app on 18 distro/display setups | `Hop-tunes-x.y.z-x86_64.AppImage`, `.zsync`, `SHA256SUMS`; release notes from CHANGELOG.md |
| flatpak | builds on the KDE 6.11 runtime; runs the app in the sandbox | `Hop-tunes-x86_64.flatpak` |
| release-kit | real `makepkg` + `namcap` + install on Arch; real `flatpak-builder` build + `flatpak-builder-lint` | `hop-tunes-x.y.z.tar.gz` (source), `hop-tunes-x.y.z-aur-kit.tar.gz`, `hop-tunes-x.y.z-flathub-kit.tar.gz`, `KIT-SHA256SUMS` |

If any check fails, that workflow attaches nothing; fix the problem, delete the tag and tag again.
A tag whose version differs from `CMakeLists.txt` is refused.

## Hand-off kits (for AUR and Flathub publishers)

Hop-tunes' author does not publish on the AUR or Flathub personally. The kits let anyone do
it without touching the code:

- **AUR kit**: `hop-tunes/` and `hop-tunes-git/` with `PKGBUILD` and `.SRCINFO`, the
  checksum of the release source tarball filled in, and `SUBMIT-AUR.md` with step-by-step
  instructions.
- **Flathub kit**: the Flathub manifest building the release source tarball (url + sha256),
  and `SUBMIT-FLATHUB.md`.

The kits are reproducible: `packaging/release-kit/make-kit.sh x.y.z . out/` on the tagged
commit produces byte-identical files.
