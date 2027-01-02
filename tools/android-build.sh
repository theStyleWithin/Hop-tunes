#!/usr/bin/env bash
# Builds the Android app (arm64-v8a, debug-signed) from this checkout, and the toolchain it needs if missing.
# Used by .github/workflows/android.yml; also runs on any Linux box with JDK 17+, cmake, ninja, python3, git, curl, unzip.
#
#   tools/android-build.sh            # toolchain (cached in $ANDROID_ENV) + app
#   tools/android-build.sh env        # toolchain only
#
# $ANDROID_ENV (default ~/android-env) holds sdk/, qt/, prefix/ (TagLib, SQLite, libwebp), ssl/ and src/. Everything
# downloaded is checked: the sha1 Google lists for cmdline-tools, aqtinstall (Qt's published sha256), and the pinned
# sha256 values below (source archives and the OpenSSL libraries). The result is NOT release-signed: the owner
# signs by hand with their own key (docs/RELEASING.md). No key or password is ever needed or read here.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

# The Android manifest keeps its own version by hand. If it lags the project version, the APK reports an old version and
# Android does not treat it as an update (it sat at 1.17.1 through three releases). Fail before the long build.
proj_ver=$(sed -n 's/^project(hop-tunes VERSION \([0-9][0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt" | head -1)
man_ver=$(sed -n 's/.*android:versionName="\([^"]*\)".*/\1/p' "$ROOT/android/AndroidManifest.xml" | head -1)
if [ -z "$proj_ver" ] || [ "$proj_ver" != "$man_ver" ]; then
  echo "::error title=Android version out of date::android/AndroidManifest.xml says versionName '${man_ver:-?}' but CMakeLists.txt says '${proj_ver:-?}'. Update versionName and versionCode in the manifest (versionCode = the minor number)." >&2
  exit 1
fi
E=${ANDROID_ENV:-$HOME/android-env}
mkdir -p "$E"; cd "$E"

QT_VERSION=6.8.3
CMDLINE_TOOLS=9862592               # pinned; the sha1 is the one listed in Google's repository2-3.xml index
SHA1_CMDLINE_TOOLS=a787f0c35d3970f2ad634f7d91a2e7bc49e2c7f5
NDK_VERSION=26.1.10909125
KDAB_OPENSSL_COMMIT=b71f147          # KDAB/android_openssl "Update binaries with correct symver values" (OpenSSL 3.1.8)
SHA_TAGLIB=c8da2b10f1bfec2cd7dbfcd33f4a2338db0765d851a50583d410bacf055cfd0b
SHA_SQLITE=77823cb110929c2bcb0f5d48e4833b5c59a8a6e40cdea3936b99e199dbbe5784
SHA_WEBP=61f873ec69e3be1b99535634340d5bde750b2e4447caa1db9f61be3fd49ab1e5
SHA_LIBSSL=01d2bd0baac626efd3309f35f99c4b826dd9b885a7e4d14d5b12b3603d3a407f
SHA_LIBCRYPTO=1e6c12ae0c2dadfe9d178d7f80f0ab248a1877a234066098bf5594e5205e5740

step() { echo; echo "=== $(date -u +%H:%M:%S) $*"; }
check() { echo "$2  $1" | sha256sum -c - >/dev/null || { echo "CHECKSUM MISMATCH: $1" >&2; exit 1; }; }
retry() { local n; for n in 1 2 3 4 5; do "$@" && return 0; echo "attempt $n failed: $*" >&2; sleep $((n * 20)); done; return 1; }

export ANDROID_HOME=$E/sdk ANDROID_SDK_ROOT=$E/sdk ANDROID_NDK_ROOT=$E/sdk/ndk/$NDK_VERSION

step "cmdline-tools"
mkdir -p dl sdk/cmdline-tools
if [ ! -x sdk/cmdline-tools/latest/bin/sdkmanager ]; then
  retry curl -fsS "https://dl.google.com/android/repository/commandlinetools-linux-${CMDLINE_TOOLS}_latest.zip" -o dl/cmdtools.zip
  echo "$SHA1_CMDLINE_TOOLS  dl/cmdtools.zip" | sha1sum -c - || { echo "cmdline-tools checksum mismatch" >&2; exit 1; }
  rm -rf dl/ct && unzip -q dl/cmdtools.zip -d dl/ct && mv dl/ct/cmdline-tools sdk/cmdline-tools/latest
fi
SM=$E/sdk/cmdline-tools/latest/bin/sdkmanager

step "SDK packages (accepts the Android SDK licence)"
yes | $SM --licenses >/dev/null 2>&1 || true
if [ ! -d sdk/ndk/$NDK_VERSION ] || [ ! -d sdk/build-tools/34.0.0 ] || [ ! -d sdk/platforms/android-34 ]; then
  retry $SM "platform-tools" "platforms;android-34" "build-tools;34.0.0" "ndk;$NDK_VERSION" | tail -3
fi

step "Qt $QT_VERSION (aqtinstall checks Qt's published sha256)"
[ -d venv ] || python3 -m venv venv
venv/bin/pip -q install aqtinstall
[ -d qt/$QT_VERSION/gcc_64 ] || retry venv/bin/aqt install-qt linux desktop $QT_VERSION linux_gcc_64 -m qtshadertools -O qt
[ -d qt/$QT_VERSION/android_arm64_v8a ] || retry venv/bin/aqt install-qt linux android $QT_VERSION android_arm64_v8a -m qtmultimedia qtshadertools -O qt
QT_HOST=$E/qt/$QT_VERSION/gcc_64; QT_AND=$E/qt/$QT_VERSION/android_arm64_v8a

step "TagLib, SQLite, libwebp for arm64-v8a"
PREFIX=$E/prefix; mkdir -p "$PREFIX" src
TC=$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake
COMMON=(-DCMAKE_TOOLCHAIN_FILE="$TC" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_INSTALL_PREFIX="$PREFIX"
        -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5)
fetch() { [ -f "src/$2" ] || retry curl -fsSL "$1" -o "src/$2"; check "src/$2" "$3"; }
if [ ! -f "$PREFIX/lib/libtag.a" ]; then
  fetch https://github.com/taglib/taglib/releases/download/v1.13.1/taglib-1.13.1.tar.gz taglib-1.13.1.tar.gz $SHA_TAGLIB
  tar -xzf src/taglib-1.13.1.tar.gz -C src
  cmake -S src/taglib-1.13.1 -B src/tl-build -G Ninja "${COMMON[@]}" -DBUILD_TESTING=OFF -DBUILD_BINDINGS=OFF -DBUILD_EXAMPLES=OFF >/dev/null
  ninja -C src/tl-build install >/dev/null
fi
if [ ! -f "$PREFIX/lib/libsqlite3.a" ]; then
  fetch https://www.sqlite.org/2024/sqlite-amalgamation-3460100.zip sqlite-amalgamation-3460100.zip $SHA_SQLITE
  unzip -qo src/sqlite-amalgamation-3460100.zip -d src
  LLVM=$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin
  mkdir -p "$PREFIX/include" "$PREFIX/lib"
  "$LLVM/aarch64-linux-android24-clang" -O2 -fPIC -DSQLITE_THREADSAFE=1 -c src/sqlite-amalgamation-3460100/sqlite3.c -o src/sqlite3.o
  "$LLVM/llvm-ar" rcs "$PREFIX/lib/libsqlite3.a" src/sqlite3.o
  cp src/sqlite-amalgamation-3460100/sqlite3.h src/sqlite-amalgamation-3460100/sqlite3ext.h "$PREFIX/include/"
fi
if [ ! -f "$PREFIX/lib/libwebp.a" ]; then
  fetch https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.4.0.tar.gz libwebp-1.4.0.tar.gz $SHA_WEBP
  tar -xzf src/libwebp-1.4.0.tar.gz -C src
  cmake -S src/libwebp-1.4.0 -B src/webp-build -G Ninja "${COMMON[@]}" -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF \
    -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF >/dev/null
  ninja -C src/webp-build install >/dev/null
fi

step "OpenSSL 3 for the networked apps (KDAB/android_openssl @ $KDAB_OPENSSL_COMMIT, pinned sha256)"
if [ ! -f ssl/libssl_3.so ]; then
  rm -rf src/kdab && retry git clone -q https://github.com/KDAB/android_openssl src/kdab
  git -C src/kdab checkout -q $KDAB_OPENSSL_COMMIT
  mkdir -p ssl && cp src/kdab/ssl_3/arm64-v8a/libssl_3.so src/kdab/ssl_3/arm64-v8a/libcrypto_3.so ssl/
fi
check ssl/libssl_3.so $SHA_LIBSSL; check ssl/libcrypto_3.so $SHA_LIBCRYPTO

[ "${1:-}" = env ] && { step "toolchain ready in $E"; exit 0; }

step "app: configure"
rm -rf app-build
"$QT_AND/bin/qt-cmake" -S "$ROOT" -B app-build -G Ninja -DQT_HOST_PATH="$QT_HOST" -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
  -DHOPTUNES_ANDROID_PREFIX="$PREFIX" -DHOPTUNES_ANDROID_OPENSSL_DIR="$E/ssl" -DHOPTUNES_BUILD_TESTS=OFF
step "app: compile and package (Gradle may need retries when Maven Central rate-limits)"
retry ninja -C app-build apk
APK=$(find app-build -name hop-tunes.apk | head -1)
step "DONE: $E/$APK"
"$E/sdk/build-tools/34.0.0/aapt2" dump badging "$APK" | grep -E "^package|native-code"
