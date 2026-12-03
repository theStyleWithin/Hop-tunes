#!/usr/bin/env bash
# Builds the hand-off kits for people who publish Hop-tunes on the AUR, Flathub and Debian/Ubuntu.
#
#   make-kit.sh <version> <repo-dir> <out-dir> [source-url-base]
#
# Writes to <out-dir>:
#   hop-tunes-<v>.tar.gz              release source tarball (git archive of tag v<v>, or of
#                                     HEAD when the tag does not exist, e.g. in CI tests)
#   hop-tunes-<v>-aur-kit.tar.gz      hop-tunes/ and hop-tunes-git/: PKGBUILD + .SRCINFO,
#                                     checksums filled in, plus SUBMIT-AUR.md
#   hop-tunes-<v>-flathub-kit.tar.gz  io.github.thestylewithin.Hop-tunes.yml pointing at the
#                                     source tarball (url + sha256), plus SUBMIT-FLATHUB.md
#   hop-tunes-<v>-debian-kit.tar.gz   debian/ (control, rules, changelog, copyright), the orig tarball
#                                     and SUBMIT-DEBIAN.md: a source package for a Debian/Ubuntu packager
#   hop-tunes-<v>-fdroid-kit.tar.gz   the Android store listing (fastlane/) and a draft F-Droid metadata file; not a
#                                     finished package (the app needs Qt for Android built from source): see SUBMIT-FDROID.md
#   KIT-SHA256SUMS
# source-url-base defaults to the GitHub release download URL for v<v>.
set -euo pipefail
ver=$1; repo=$(cd "$2" && pwd); out=$3
base=${4:-https://github.com/theStyleWithin/Hop-tunes/releases/download/v$ver}
mkdir -p "$out"; out=$(cd "$out" && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
# Reproducible archives: fixed order, owner and timestamps.
pack() { tar -C "$work" --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner -cf - "$1" | gzip -n -9 > "$2"; }

# 1. Source tarball: reproducible for a given commit (git archive stores the commit time).
ref=HEAD
git -C "$repo" rev-parse -q --verify "refs/tags/v$ver" >/dev/null && ref="v$ver"
src="hop-tunes-$ver.tar.gz"
git -C "$repo" archive --format=tar --prefix="hop-tunes-$ver/" "$ref" | gzip -n -9 > "$out/$src"
sha=$(sha256sum "$out/$src" | cut -d' ' -f1)
echo "source: $src ($ref) sha256=$sha"

# 2. AUR kit.
aur="$work/hop-tunes-$ver-aur-kit"
mkdir -p "$aur"
cp -r "$repo/packaging/aur/hop-tunes" "$repo/packaging/aur/hop-tunes-git" "$aur/"
sed -i "s|^pkgver=.*|pkgver=$ver|; s|^pkgrel=.*|pkgrel=1|; s|^sha256sums=.*|sha256sums=('$sha')|" "$aur/hop-tunes/PKGBUILD"
sed -i "s|^source=.*|source=(\"$base/\$pkgname-\$pkgver.tar.gz\")|" "$aur/hop-tunes/PKGBUILD"
for p in hop-tunes hop-tunes-git; do
  if command -v makepkg >/dev/null; then (cd "$aur/$p" && makepkg --printsrcinfo > .SRCINFO)
  else (cd "$aur/$p" && bash "$repo/packaging/aur/srcinfo.sh" PKGBUILD > .SRCINFO); fi
done
sed "s/@VERSION@/$ver/g; s/@SHA256@/$sha/g" "$repo/packaging/release-kit/SUBMIT-AUR.md" > "$aur/SUBMIT-AUR.md"
cp "$repo/docs/COMPATIBILITY.md" "$aur/"
pack "hop-tunes-$ver-aur-kit" "$out/hop-tunes-$ver-aur-kit.tar.gz"

# 3. Flathub kit: same manifest as CI, but building the release tarball.
fh="$work/hop-tunes-$ver-flathub-kit"
mkdir -p "$fh"
python3 - "$repo/packaging/flatpak/io.github.thestylewithin.Hop-tunes.yml" "$fh/io.github.thestylewithin.Hop-tunes.yml" "$base/$src" "$sha" <<'PY'
import sys
src, dst, url, sha = sys.argv[1:]
text = open(src).read()
start = text.index("      # CI builds the checked-out tree.")
text = text[:start] + f"      - type: archive\n        url: {url}\n        sha256: {sha}\n"
text = text.replace("# Local build:  flatpak-builder --user --install --force-clean build-dir packaging/flatpak/io.github.thestylewithin.Hop-tunes.yml",
                    "# Local build:  flatpak-builder --user --install --force-clean build-dir io.github.thestylewithin.Hop-tunes.yml")
open(dst, "w").write(text)
PY
sed "s/@VERSION@/$ver/g; s/@SHA256@/$sha/g" "$repo/packaging/release-kit/SUBMIT-FLATHUB.md" > "$fh/SUBMIT-FLATHUB.md"
cp "$repo/docs/COMPATIBILITY.md" "$fh/"
pack "hop-tunes-$ver-flathub-kit" "$out/hop-tunes-$ver-flathub-kit.tar.gz"

# 4. Debian kit: the debian/ directory (changelog filled in) and the source tarball as the upstream ("orig") tarball.
deb="$work/hop-tunes-$ver-debian-kit"
mkdir -p "$deb"
cp -r "$repo/packaging/debian" "$deb/debian"
rm "$deb/debian/changelog.in"
date_rfc=$(date -u -d "@$(git -C "$repo" log -1 --format=%ct "$ref")" '+%a, %d %b %Y %H:%M:%S +0000')
sed "s/@VERSION@/$ver/g; s/@DATE@/$date_rfc/" "$repo/packaging/debian/changelog.in" > "$deb/debian/changelog"
cp "$out/$src" "$deb/hop-tunes_$ver.orig.tar.gz"
sed "s/@VERSION@/$ver/g; s/@SHA256@/$sha/g" "$repo/packaging/release-kit/SUBMIT-DEBIAN.md" > "$deb/SUBMIT-DEBIAN.md"
cp "$repo/docs/COMPATIBILITY.md" "$deb/"
pack "hop-tunes-$ver-debian-kit" "$out/hop-tunes-$ver-debian-kit.tar.gz"

# 5. F-Droid kit (the Android app): the listing text and a draft metadata file. Not a finished package: see SUBMIT-FDROID.md.
fd="$work/hop-tunes-$ver-fdroid-kit"
mkdir -p "$fd"
vcode=$(sed -n 's/.*android:versionCode="\([0-9]*\)".*/\1/p' "$repo/android/AndroidManifest.xml")
cp -r "$repo/fastlane" "$fd/fastlane"
sed "s/@VERSION@/$ver/g; s/@VERSIONCODE@/$vcode/g" "$repo/packaging/fdroid/io.github.thestylewithin.hoptunes.yml" > "$fd/io.github.thestylewithin.hoptunes.yml"
sed "s/@VERSION@/$ver/g; s/@VERSIONCODE@/$vcode/g" "$repo/packaging/release-kit/SUBMIT-FDROID.md" > "$fd/SUBMIT-FDROID.md"
pack "hop-tunes-$ver-fdroid-kit" "$out/hop-tunes-$ver-fdroid-kit.tar.gz"

(cd "$out" && sha256sum "$src" "hop-tunes-$ver-aur-kit.tar.gz" "hop-tunes-$ver-flathub-kit.tar.gz" "hop-tunes-$ver-debian-kit.tar.gz" "hop-tunes-$ver-fdroid-kit.tar.gz" > KIT-SHA256SUMS)
echo "kits written to $out"
