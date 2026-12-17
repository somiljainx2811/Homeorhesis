#!/usr/bin/env bash
# Downloads the two dependencies that are not in the repository into <deps-dir>, verifies them and prints the
# directory to pass to CMake:
#   - the prebuilt wgpu-native release  -> <deps-dir>/wgpu-linux-<arch>-release
#   - three stb headers (pinned commit) -> <deps-dir>/stb
# (GLFW is fetched by CMake itself.) Anything already present is left alone.
#
#   scripts/fetch-deps.sh [deps-dir]            # default: ./.deps
#   WGPU_TAG=v29.0.0.0 scripts/fetch-deps.sh
#
# Needs only bash, curl and unzip - no sudo, no distro packages. Safe to re-run.
set -euo pipefail

DEPS="${1:-${PROJECT_DEPS_DIR:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/.deps}}"
WGPU_TAG="${WGPU_TAG:-v29.0.0.0}"
case "$(uname -m)" in aarch64|arm64) ARCH=aarch64 ;; *) ARCH=x86_64 ;; esac
NAME="wgpu-linux-$ARCH-release"
DEST="$DEPS/$NAME"
STB_COMMIT="21866938dc8288aec83f31bb02e655a0d3847cd7"

# Known-good checksums (release assets are immutable). Other tags are accepted but not verified.
declare -A SHA256=(
  ["v29.0.0.0/x86_64"]="cf614af80f23c6364a13f6569e7ae4ca7367ebf6062e3d3d6e80e205264636b4"
)

# ---- stb (single-header libraries, pinned to a commit and checksum-verified) --------------------------
declare -A STB_SHA256=(
  ["stb_image.h"]="dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020"
  ["stb_image_write.h"]="5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b"
  ["stb_truetype.h"]="428cfe93520f2aed5e413a220b0db5bba5b17e2ebe5a64e4a8efa9eeeb67ec5f"
)
mkdir -p "$DEPS/stb"
for h in "${!STB_SHA256[@]}"; do
  [ -f "$DEPS/stb/$h" ] && continue          # already there (e.g. a full stb checkout) - leave it alone
  echo "Downloading $h" >&2
  part="$DEPS/stb/$h.part"
  curl -fsSL --retry 5 --retry-delay 3 --retry-all-errors --connect-timeout 20 -o "$part" \
    "https://raw.githubusercontent.com/nothings/stb/$STB_COMMIT/$h"
  got="$(sha256sum "$part" | cut -d' ' -f1)"
  if [ "$got" != "${STB_SHA256[$h]}" ]; then
    rm -f "$part"
    echo "Checksum mismatch for $h: expected ${STB_SHA256[$h]}, got $got" >&2
    exit 1
  fi
  mv "$part" "$DEPS/stb/$h"
done

# ---- wgpu-native -----------------------------------------------------------------------------------
if [ -f "$DEST/include/webgpu/wgpu.h" ] && { [ -f "$DEST/lib/libwgpu_native.a" ] || [ -f "$DEST/lib/libwgpu_native.so" ]; }; then
  echo "wgpu-native already present in $DEST" >&2
  echo "$DEPS"
  exit 0
fi

mkdir -p "$DEPS"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
url="https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_TAG/$NAME.zip"
echo "Downloading $url" >&2
curl -fsSL --retry 5 --retry-delay 3 --retry-all-errors --connect-timeout 20 -o "$tmp/w.zip" "$url"

want="${SHA256["$WGPU_TAG/$ARCH"]:-}"
if [ -n "$want" ]; then
  got="$(sha256sum "$tmp/w.zip" | cut -d' ' -f1)"
  if [ "$got" != "$want" ]; then
    echo "Checksum mismatch for $NAME.zip ($WGPU_TAG): expected $want, got $got" >&2
    exit 1
  fi
  echo "Checksum OK" >&2
fi

rm -rf "$DEST"
mkdir -p "$DEST"
unzip -q -o "$tmp/w.zip" -d "$DEST"
[ -f "$DEST/include/webgpu/wgpu.h" ] || { echo "unexpected archive layout in $DEST" >&2; exit 1; }
echo "$DEPS"
