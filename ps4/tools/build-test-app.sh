#!/usr/bin/env bash
# Builds one of the native test apps in ps4/test-apps into a .pkg.
#   ps4/tools/build-test-app.sh hello-world|graphics|diag [output-folder]
# Run fetch-toolchain.sh first. Work happens in a temporary folder; the repository is not modified.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APPS="$HERE/../test-apps"
NAME="${1:?usage: build-test-app.sh hello-world|graphics|diag [output-folder]}"
OUT="$(mkdir -p "${2:-.}" && cd "${2:-.}" && pwd)"

case "$NAME" in
  hello-world) SAMPLE=hello_world; PROJ=hello_world ;;
  graphics)    SAMPLE=graphics;    PROJ=graphics ;;
  diag)        SAMPLE=graphics;    PROJ=diag ;;
  *) echo "unknown app: $NAME" >&2; exit 1 ;;
esac
[ -f "$APPS/$NAME/main.cpp" ] || { echo "no sources for $NAME" >&2; exit 1; }

WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
(
  . "$HERE/env.sh"
  [ -d "$OO_PS4_TOOLCHAIN" ] || { echo "toolchain missing: run ps4/tools/fetch-toolchain.sh first" >&2; exit 1; }
  cp -r "$OO_PS4_TOOLCHAIN/samples/_common" "$WORK/_common"
  mkdir -p "$WORK/$PROJ"
  cp -r "$OO_PS4_TOOLCHAIN/samples/$SAMPLE/." "$WORK/$PROJ/"
  if [ "$SAMPLE" != "$PROJ" ]; then mv "$WORK/$PROJ/$SAMPLE" "$WORK/$PROJ/$PROJ"; fi
  rm -f "$WORK/$PROJ"/*.sln "$WORK/$PROJ/$PROJ"/*.vcxproj* "$WORK/$PROJ/$PROJ"/build.bat
  cp "$APPS/$NAME/Makefile" "$WORK/$PROJ/Makefile"
  cp "$APPS/$NAME/main.cpp" "$WORK/$PROJ/$PROJ/main.cpp"
  cd "$WORK/$PROJ"
  rm -f eboot.bin sce_sys/param.sfo
  make
  cp ./*.pkg "$OUT/"
)
ls -l "$OUT"/*.pkg
