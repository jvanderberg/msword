#!/bin/bash

set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: $0 INSTALL_PREFIX" >&2
    exit 2
fi

mkdir -p "$1"
install_prefix=$(cd "$1" && pwd -P)
deployment_target=${MACOSX_DEPLOYMENT_TARGET:-13.0}
architecture=${CMAKE_OSX_ARCHITECTURES:-arm64}
work_root="${install_prefix}-build"
download_root="$work_root/downloads"
source_root="$work_root/source"

sdl_version=2.32.10
sdl_ttf_version=2.24.0
sdl_archive="$download_root/SDL2-$sdl_version.tar.gz"
sdl_ttf_archive="$download_root/SDL2_ttf-$sdl_ttf_version.tar.gz"

mkdir -p "$download_root" "$source_root"

download_and_verify() {
    local url=$1
    local destination=$2
    local expected_hash=$3
    if [[ ! -f "$destination" ]] || \
        [[ "$(shasum -a 256 "$destination" | awk '{print $1}')" != \
           "$expected_hash" ]]; then
        rm -f "$destination"
        curl -fL --retry 3 --output "$destination" "$url"
    fi
    local actual_hash
    actual_hash=$(shasum -a 256 "$destination" | awk '{print $1}')
    if [[ "$actual_hash" != "$expected_hash" ]]; then
        echo "checksum mismatch for $destination" >&2
        exit 1
    fi
}

download_and_verify \
    "https://github.com/libsdl-org/SDL/releases/download/release-$sdl_version/SDL2-$sdl_version.tar.gz" \
    "$sdl_archive" \
    5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
download_and_verify \
    "https://github.com/libsdl-org/SDL_ttf/releases/download/release-$sdl_ttf_version/SDL2_ttf-$sdl_ttf_version.tar.gz" \
    "$sdl_ttf_archive" \
    0b2bf1e7b6568adbdbc9bb924643f79d9dedafe061fa1ed687d1d9ac4e453bfd

if [[ ! -d "$source_root/SDL2-$sdl_version" ]]; then
    tar -xzf "$sdl_archive" -C "$source_root"
fi
if [[ ! -d "$source_root/SDL2_ttf-$sdl_ttf_version" ]]; then
    tar -xzf "$sdl_ttf_archive" -C "$source_root"
fi

cmake -S "$source_root/SDL2-$sdl_version" -B "$work_root/sdl2" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$install_prefix" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCMAKE_OSX_ARCHITECTURES="$architecture" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$deployment_target" \
    -DSDL_SHARED=ON \
    -DSDL_STATIC=OFF \
    -DSDL_TEST=OFF
cmake --build "$work_root/sdl2" --parallel 3
cmake --install "$work_root/sdl2"

cmake -S "$source_root/SDL2_ttf-$sdl_ttf_version" \
    -B "$work_root/sdl2_ttf" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$install_prefix" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCMAKE_OSX_ARCHITECTURES="$architecture" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$deployment_target" \
    -DSDL2_DIR="$install_prefix/lib/cmake/SDL2" \
    -DSDL2TTF_HARFBUZZ=OFF \
    -DSDL2TTF_INSTALL=ON \
    -DSDL2TTF_SAMPLES=OFF \
    -DSDL2TTF_TESTS=OFF \
    -DSDL2TTF_VENDORED=ON \
    -DFT_DISABLE_BROTLI=ON \
    -DFT_DISABLE_BZIP2=ON \
    -DFT_DISABLE_HARFBUZZ=ON \
    -DFT_DISABLE_PNG=ON \
    -DFT_DISABLE_ZLIB=ON
cmake --build "$work_root/sdl2_ttf" --parallel 3
cmake --install "$work_root/sdl2_ttf"

echo "Built macOS dependencies in $install_prefix"
