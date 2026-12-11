#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PRELOADER_ROOT="${PRELOADER_ANDROID_ROOT:-$ROOT/vendor/preloader-android}"
PRELOADER_COMMIT="cc08b40a31471d3e2dedb267f5f17b28da2b0604"
ABI="${ANDROID_ABI:-arm64-v8a}"
BUILD_TYPE="${BUILD_TYPE:-Release}"

if [[ ! -f "$PRELOADER_ROOT/include/pl/Config.hpp" ]]; then
  mkdir -p "$(dirname "$PRELOADER_ROOT")"
  if [[ ! -d "$PRELOADER_ROOT/.git" ]]; then
    git clone https://github.com/LiteLDev/preloader-android.git "$PRELOADER_ROOT"
  fi
  git -C "$PRELOADER_ROOT" fetch --depth 1 origin "$PRELOADER_COMMIT"
  git -C "$PRELOADER_ROOT" checkout --detach FETCH_HEAD
fi

if [[ -z "${ANDROID_NDK_HOME:-}" ]]; then
  SDK_ROOT="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}"
  if [[ -n "$SDK_ROOT" && -d "$SDK_ROOT/ndk/28.2.13676358" ]]; then
    export ANDROID_NDK_HOME="$SDK_ROOT/ndk/28.2.13676358"
  fi
fi

if [[ -z "${ANDROID_NDK_HOME:-}" ||
      ! -f "$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" ]]; then
  echo "Android NDK not found. Set ANDROID_NDK_HOME to an installed NDK." >&2
  exit 1
fi

HOST_BUILD="$ROOT/build/host-$BUILD_TYPE"
ANDROID_BUILD="$ROOT/build/android-$ABI-$BUILD_TYPE"
DIST_DIR="$ROOT/dist/$ABI"
PACKAGE_DIR="$DIST_DIR/show-the-lyrics"
LEVILAMINA_ASSET="$DIST_DIR/show-the-lyrics-client-android-arm64.zip"

cmake -S "$ROOT" -B "$HOST_BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
  -DPRELOADER_ANDROID_ROOT="$PRELOADER_ROOT"
cmake --build "$HOST_BUILD" --target lyrics_config_gen

cmake -S "$ROOT" -B "$ANDROID_BUILD" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$ABI" \
  -DANDROID_PLATFORM=android-24 \
  -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
  -DPRELOADER_ANDROID_ROOT="$PRELOADER_ROOT"

cmake --build "$ANDROID_BUILD" --target show_the_lyrics

rm -rf "$PACKAGE_DIR"
mkdir -p "$PACKAGE_DIR/config"
cp "$ROOT/manifest.json" "$PACKAGE_DIR/manifest.json"
cp "$ANDROID_BUILD/out/$ABI/libshow_the_lyrics.so" \
  "$PACKAGE_DIR/libshow_the_lyrics.so"
"$HOST_BUILD/lyrics_config_gen" "$PACKAGE_DIR"

mkdir -p "$DIST_DIR"
rm -f "$DIST_DIR/show-the-lyrics.levipack" "$LEVILAMINA_ASSET"
(
  cd "$PACKAGE_DIR"
  zip -qr "$DIST_DIR/show-the-lyrics.levipack" .
  zip -qr "$LEVILAMINA_ASSET" .
)

echo "Built LeviPack: $DIST_DIR/show-the-lyrics.levipack"
echo "Built release asset: $LEVILAMINA_ASSET"
unzip -l "$DIST_DIR/show-the-lyrics.levipack"
