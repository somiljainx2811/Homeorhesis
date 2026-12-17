#!/usr/bin/env bash
# Downloads the one dependency that is not in the repository - the prebuilt wgpu-native release - into
# <deps-dir>/wgpu-linux-<arch>-release, verifies it and prints the directory to pass to CMake.
# (stb is bundled in third_party/stb and GLFW is fetched by CMake itself.)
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

# Known-good checksums (release assets are immutable). Other tags are accepted but not verified.
declare -A SHA256=(
  ["v29.0.0.0/x86_64"]="cf614af80f23c6364a13f6569e7ae4ca7367ebf6062e3d3d6e80e205264636b4"
)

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
