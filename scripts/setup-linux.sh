#!/bin/sh
# Install Linux build dependencies for Hemora Engine (Debian/Ubuntu).
set -eu

SUDO=""
if [ "$(id -u)" -ne 0 ]; then
    SUDO="sudo"
fi

$SUDO apt-get update
$SUDO apt-get install -y clang lld libsdl3-dev libvulkan1 mesa-vulkan-drivers xvfb unzip curl

WGPU_VERSION="v29.0.1.1"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

curl -fsSL -o "$TMP/wgpu.zip" \
    "https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_VERSION/wgpu-linux-x86_64-release.zip"
unzip -q "$TMP/wgpu.zip" -d "$TMP/wgpu"

$SUDO mkdir -p /usr/local/lib
$SUDO cp "$TMP/wgpu/lib/libwgpu_native.so" /usr/local/lib/
$SUDO ldconfig 2>/dev/null || true

mkdir -p pkg/gpu/vendor/include/webgpu
cp "$TMP/wgpu/include/webgpu/"*.h pkg/gpu/vendor/include/webgpu/

echo "Hemora dependencies installed."
echo "Install Blood from https://blood-lang.org, then run: blood test"
