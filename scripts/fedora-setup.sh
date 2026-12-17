#!/usr/bin/env bash
# Installs the build tools, fetches any missing dependencies (wgpu-native, stb) into your shared
# Project_Dependency folder and builds Homeorhesis. Safe to re-run; existing dependencies are left alone.
#
#   scripts/fedora-setup.sh                 # uses ~/Development/Productivity/Project_Dependency
#   PROJECT_DEPS_DIR=/some/dir scripts/fedora-setup.sh
#   WGPU_TAG=v29.0.0.0 scripts/fedora-setup.sh   # which wgpu-native to download if none is present
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEPS="${PROJECT_DEPS_DIR:-$HOME/Development/Productivity/Project_Dependency}"
WGPU_TAG="${WGPU_TAG:-v29.0.0.0}"
ARCH="$(uname -m)"; case "$ARCH" in aarch64|arm64) WGPU_ARCH=aarch64 ;; *) WGPU_ARCH=x86_64 ;; esac
WGPU_DIR="$DEPS/wgpu-linux-$WGPU_ARCH-release"

if command -v dnf >/dev/null 2>&1; then
  echo "==> Installing packages (needs sudo)"
  sudo dnf install -y gcc gcc-c++ cmake ninja-build git curl unzip \
    libX11-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel libxkbcommon-devel \
    wayland-devel wayland-protocols-devel mesa-vulkan-drivers vulkan-loader
fi

mkdir -p "$DEPS/stb"
for h in stb_truetype.h stb_image.h stb_image_write.h; do
  [ -f "$DEPS/stb/$h" ] || { echo "==> Downloading $h"; curl -fsSL -o "$DEPS/stb/$h" "https://raw.githubusercontent.com/nothings/stb/master/$h"; }
done

if [ ! -f "$WGPU_DIR/lib/libwgpu_native.a" ] && [ ! -f "$WGPU_DIR/lib/libwgpu_native.so" ]; then
  echo "==> Downloading wgpu-native $WGPU_TAG"
  tmp="$(mktemp -d)"
  curl -fsSL -o "$tmp/w.zip" "https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_TAG/wgpu-linux-$WGPU_ARCH-release.zip"
  mkdir -p "$WGPU_DIR"; unzip -q -o "$tmp/w.zip" -d "$WGPU_DIR"; rm -rf "$tmp"
else
  echo "==> Using existing wgpu-native in $WGPU_DIR"
fi

echo "==> Configuring and building"
cmake -S "$ROOT" -B "$ROOT/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DPROJECT_DEPS_DIR="$DEPS"
cmake --build "$ROOT/build"
echo
echo "Done. Run:  $ROOT/build/homeorhesis"
