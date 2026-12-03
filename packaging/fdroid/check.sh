#!/usr/bin/env bash
# Checks the F-Droid listing text in fastlane/ against the limits F-Droid enforces, and that the current
# release has a changelog. Run from the repository root:  packaging/fdroid/check.sh
set -euo pipefail
d=fastlane/metadata/android/en-US
code=$(sed -n 's/.*android:versionCode="\([0-9]*\)".*/\1/p' android/AndroidManifest.xml)
fail=0
err() { echo "::error title=fdroid::$1"; fail=1; }
[ -n "$code" ] || err "no versionCode in android/AndroidManifest.xml"
[ -s $d/title.txt ] || err "title.txt missing"
[ "$(wc -m < $d/short_description.txt)" -le 80 ] || err "short_description.txt is over 80 characters"
[ "$(wc -m < $d/full_description.txt)" -le 4000 ] || err "full_description.txt is over 4000 characters"
[ -s $d/changelogs/$code.txt ] || err "no changelog for versionCode $code ($d/changelogs/$code.txt)"
[ "$(wc -c < $d/changelogs/$code.txt)" -le 500 ] || err "changelogs/$code.txt is over 500 bytes"
n=$(ls $d/images/phoneScreenshots/*.png 2>/dev/null | wc -l)
[ "$n" -ge 2 ] || err "fewer than two phone screenshots"
exit $fail
