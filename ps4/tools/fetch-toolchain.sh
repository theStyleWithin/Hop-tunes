#!/usr/bin/env bash
# Downloads the PS4 tools into a cache folder outside the repository, checks each file against a pinned
# SHA-256, and unpacks them. Nothing is installed system-wide and nothing is added to the repository.
#
#   ps4/tools/fetch-toolchain.sh              OpenOrbis toolchain + OpenSSL 1.1 (needed by its package tool)
#   ps4/tools/fetch-toolchain.sh --orbisweb   also the OrbisWeb base package (about 660 MB)
#
# Cache folder: $HOPTUNES_PS4_CACHE, default ~/.cache/hoptunes-ps4
set -euo pipefail

HT_CACHE="${HOPTUNES_PS4_CACHE:-$HOME/.cache/hoptunes-ps4}"
DL="$HT_CACHE/dl"
mkdir -p "$DL"

OO_URL="https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.2/v0.5.2.tar.gz"
OO_SHA="92457ea5cb4b5fe80ca45a578f7899458fec5634143c7091a605cde823941334"
OO_FILE="$DL/OpenOrbis-v0.5.2.tar.gz"

# PkgTool.Core is an old .NET program that needs OpenSSL 1.1; modern systems only have 3.
SSL_URL="https://repo.anaconda.com/pkgs/main/linux-64/openssl-1.1.1w-h7f8727e_0.tar.bz2"
SSL_SHA="dff9c10efc7a4c5d1ba05309cfda77de4453d3681edc432d1f229d96f2dcc7a4"
SSL_FILE="$DL/openssl-1.1.1w.tar.bz2"

WEB_URL="https://github.com/iHaiDeeZ/OrbisWeb/releases/download/v1.10/OrbisWeb-v01.10.pkg"
WEB_SHA="43c5e90a4126cc5252e5ac7688aabe5ee9f7a3a64f028f541a49c3e63c029a76"
WEB_FILE="$DL/OrbisWeb-v01.10.pkg"

need() { command -v "$1" >/dev/null 2>&1 || { echo "missing tool: $1 ($2)" >&2; MISSING=1; }; }
MISSING=0
need curl "to download"; need sha256sum "to verify"; need tar "to unpack"; need bzip2 "to unpack OpenSSL"
need clang "package clang"; need ld.lld "package lld"; need make "package make"
[ "$MISSING" = 0 ] || exit 1

fetch() {  # url file sha
  if [ -f "$2" ] && echo "$3  $2" | sha256sum -c - >/dev/null 2>&1; then echo "already have $(basename "$2")"; return; fi
  echo "downloading $(basename "$2")"
  curl -fL --retry 3 -o "$2.part" "$1"
  if ! echo "$3  $2.part" | sha256sum -c - ; then rm -f "$2.part"; echo "checksum mismatch for $1; not using it" >&2; exit 1; fi
  mv "$2.part" "$2"
}

fetch "$OO_URL" "$OO_FILE" "$OO_SHA"
fetch "$SSL_URL" "$SSL_FILE" "$SSL_SHA"
if [ "${1:-}" = "--orbisweb" ]; then fetch "$WEB_URL" "$WEB_FILE" "$WEB_SHA"; fi

if [ ! -d "$HT_CACHE/toolchain/OpenOrbis/PS4Toolchain" ]; then
  echo "unpacking the toolchain"
  # refuse archives with absolute paths or ..
  if tar -tzf "$OO_FILE" | grep -qE '^/|(^|/)\.\./'; then echo "unsafe paths in archive" >&2; exit 1; fi
  mkdir -p "$HT_CACHE/toolchain"; tar -xzf "$OO_FILE" -C "$HT_CACHE/toolchain"
fi
if [ ! -f "$HT_CACHE/ssl11/lib/libssl.so.1.1" ]; then
  echo "unpacking OpenSSL 1.1"
  if tar -tjf "$SSL_FILE" | grep -qE '^/|(^|/)\.\./'; then echo "unsafe paths in archive" >&2; exit 1; fi
  mkdir -p "$HT_CACHE/ssl11"; tar -xjf "$SSL_FILE" -C "$HT_CACHE/ssl11"
fi
echo "ready: $HT_CACHE"
