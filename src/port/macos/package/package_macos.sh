#!/bin/bash

set -euo pipefail

if [[ $# -ne 6 ]]; then
    echo "usage: $0 REPOSITORY_ROOT WORD1_BINARY INFO_PLIST OUTPUT_DIRECTORY SDL2_LIBRARY SDL2_TTF_LIBRARY" >&2
    exit 2
fi

repository_root=$1
word_binary=$2
info_plist=$3
output_directory=$4
sdl2_library=$5
sdl2_ttf_library=$6

app_name="Microsoft Word 1.1a.app"
release_name="Microsoft Word 1.1a for macOS"
archive_name="WORD1-macos-arm64.zip"
app_output="$output_directory/$app_name"
archive_output="$output_directory/$archive_name"
checksum_output="$archive_output.sha256"

for command_name in codesign ditto dylibbundler iconutil install_name_tool \
    lipo otool plutil shasum sips strings; do
    if ! command -v "$command_name" >/dev/null 2>&1; then
        echo "required packaging command is unavailable: $command_name" >&2
        exit 1
    fi
done

if [[ ! -x "$word_binary" ]]; then
    echo "WORD1 executable is missing: $word_binary" >&2
    exit 1
fi
if ! lipo "$word_binary" -verify_arch arm64; then
    echo "WORD1 is not an arm64 executable: $word_binary" >&2
    exit 1
fi
if [[ ! -f "$info_plist" ]]; then
    echo "configured Info.plist is missing: $info_plist" >&2
    exit 1
fi
for dependency_library in "$sdl2_library" "$sdl2_ttf_library"; do
    if [[ ! -f "$dependency_library" ]]; then
        echo "packaging dependency is missing: $dependency_library" >&2
        exit 1
    fi
done

demo_documents=()
demo_manifest="$repository_root/src/port/macos/package/demo_documents.txt"
while IFS= read -r relative_document; do
    [[ -z "$relative_document" || "$relative_document" == \#* ]] && continue
    demo_documents+=("$relative_document")
done < "$demo_manifest"
if [[ ${#demo_documents[@]} -eq 0 ]]; then
    echo "demo document manifest is empty: $demo_manifest" >&2
    exit 1
fi
for relative_document in "${demo_documents[@]}"; do
    if [[ ! -f "$repository_root/$relative_document" ]]; then
        echo "demo document is missing: $relative_document" >&2
        exit 1
    fi
done

vintage_documents=()
vintage_manifest="$repository_root/src/port/macos/package/vintage_documents.txt"
while IFS= read -r relative_document; do
    [[ -z "$relative_document" || "$relative_document" == \#* ]] && continue
    vintage_documents+=("$relative_document")
done < "$vintage_manifest"
if [[ ${#vintage_documents[@]} -eq 0 ]]; then
    echo "vintage document manifest is empty: $vintage_manifest" >&2
    exit 1
fi
for relative_document in "${vintage_documents[@]}"; do
    if [[ ! -f "$repository_root/$relative_document" ]]; then
        echo "vintage document is missing: $relative_document" >&2
        exit 1
    fi
done

temporary_root=$(mktemp -d "${TMPDIR:-/tmp}/word1-package.XXXXXX")
trap 'rm -rf "$temporary_root"' EXIT

app="$temporary_root/$app_name"
contents="$app/Contents"
frameworks="$contents/Frameworks"
resources="$contents/Resources"
release_root="$temporary_root/$release_name"
demo_output="$release_root/Demo Documents"
vintage_output="$release_root/Vintage Document Corpus"
license_output="$release_root/Licenses"
dependency_prefix=$(cd "$(dirname "$sdl2_library")/.." && pwd -P)

mkdir -p "$contents/MacOS" "$frameworks" "$resources" "$demo_output" \
    "$vintage_output" \
    "$license_output"
cp "$word_binary" "$contents/MacOS/WORD1"
cp "$info_plist" "$contents/Info.plist"
cp "$repository_root/src/port/macos/package/README.txt" \
    "$release_root/README.txt"
cp "$repository_root/src/port/macos/package/VINTAGE-CORPUS.txt" \
    "$vintage_output/README.txt"

# Build the application icon from the checked-in Win32 Word icon. Keeping the
# generated .icns out of source control makes the package reproducible from
# the original archive rather than from an opaque derived binary.
iconset="$temporary_root/Word.iconset"
icon_source="$repository_root/src/port/icons/ICON2_1.ico"
icon_png="$temporary_root/Word.png"
mkdir -p "$iconset"
sips -s format png "$icon_source" --out "$icon_png" >/dev/null
while read -r filename pixels; do
    sips -z "$pixels" "$pixels" "$icon_png" \
        --out "$iconset/$filename" >/dev/null
done <<'ICON_SIZES'
icon_16x16.png 16
icon_16x16@2x.png 32
icon_32x32.png 32
icon_32x32@2x.png 64
icon_128x128.png 128
icon_128x128@2x.png 256
icon_256x256.png 256
icon_256x256@2x.png 512
icon_512x512.png 512
icon_512x512@2x.png 1024
ICON_SIZES
iconutil -c icns "$iconset" -o "$resources/Word.icns"

dylibbundler \
    -od \
    -b \
    -x "$contents/MacOS/WORD1" \
    -d "$frameworks" \
    -p '@executable_path/../Frameworks/' \
    -s "$(dirname "$sdl2_library")" \
    -s "$(dirname "$sdl2_ttf_library")"

# sdl2-compat loads SDL3 dynamically, so dylibbundler cannot discover it by
# inspecting Mach-O dependencies. A native SDL2 build does not need SDL3.
bundled_sdl2="$frameworks/libSDL2-2.0.0.dylib"
if strings "$bundled_sdl2" | grep -q 'Failed loading SDL3 library'; then
    if [[ -n "${SDL3_LIBRARY:-}" ]]; then
        sdl3_library=$SDL3_LIBRARY
    elif command -v brew >/dev/null 2>&1; then
        sdl3_library="$(brew --prefix sdl3)/lib/libSDL3.0.dylib"
    else
        sdl3_library=""
    fi
    if [[ ! -f "$sdl3_library" ]]; then
        echo "SDL3 library was not found; set SDL3_LIBRARY to libSDL3.0.dylib" >&2
        exit 1
    fi
    cp -L "$sdl3_library" "$frameworks/libSDL3.0.dylib"
    install_name_tool -id '@executable_path/../Frameworks/libSDL3.0.dylib' \
        "$frameworks/libSDL3.0.dylib"
    ln -s libSDL3.0.dylib "$frameworks/libSDL3.dylib"
fi

deployment_target=$(plutil -extract LSMinimumSystemVersion raw \
    "$contents/Info.plist")
version_exceeds() {
    awk -v actual="$1" -v required="$2" 'BEGIN {
        split(actual, a, "."); split(required, r, ".");
        for (i = 1; i <= 3; ++i) {
            av = a[i] + 0; rv = r[i] + 0;
            if (av > rv) exit 0;
            if (av < rv) exit 1;
        }
        exit 1;
    }'
}
while IFS= read -r binary; do
    minimum_version=$(otool -l "$binary" | awk '
        /LC_BUILD_VERSION/ { build = 1; next }
        build && $1 == "minos" { print $2; exit }
        /LC_VERSION_MIN_MACOSX/ { legacy = 1; next }
        legacy && $1 == "version" { print $2; exit }
    ')
    if [[ -z "$minimum_version" ]]; then
        echo "could not read the deployment target from $binary" >&2
        exit 1
    fi
    if version_exceeds "$minimum_version" "$deployment_target"; then
        echo "$binary requires macOS $minimum_version, newer than the app's macOS $deployment_target minimum" >&2
        exit 1
    fi
done < <(find "$contents/MacOS" "$frameworks" -type f -print)

while IFS= read -r library; do
    codesign --force --sign - "$library"
done < <(find "$frameworks" -type f -name '*.dylib' -print | sort)
codesign --force --deep --sign - "$app"

plutil -lint "$contents/Info.plist" >/dev/null
codesign --verify --deep --strict "$app"
if find "$contents" -type f -iname '*.doc' | grep -q .; then
    echo "demo documents must not be stored inside the application bundle" >&2
    exit 1
fi
while IFS= read -r binary; do
    if otool -L "$binary" | grep -Eq '/(opt/homebrew|usr/local)/'; then
        echo "unbundled Homebrew dependency in $binary" >&2
        exit 1
    fi
done < <(find "$contents/MacOS" "$frameworks" -type f -print)

ditto "$app" "$release_root/$app_name"
for relative_document in "${demo_documents[@]}"; do
    cp "$repository_root/$relative_document" "$demo_output/"
done
for relative_document in "${vintage_documents[@]}"; do
    cp "$repository_root/$relative_document" "$vintage_output/"
done
for dependency_name in SDL2 SDL2_ttf; do
    dependency_license="$dependency_prefix/share/licenses/$dependency_name/LICENSE.txt"
    if [[ ! -f "$dependency_license" ]]; then
        echo "dependency license is missing: $dependency_license" >&2
        exit 1
    fi
    cp "$dependency_license" "$license_output/$dependency_name.txt"
done

mkdir -p "$output_directory"
rm -rf "$app_output"
rm -f "$archive_output" "$checksum_output"
ditto "$app" "$app_output"
ditto -c -k --sequesterRsrc --keepParent "$release_root" "$archive_output"
(
    cd "$output_directory"
    shasum -a 256 "$archive_name" > "$archive_name.sha256"
)

test -x "$app_output/Contents/MacOS/WORD1"
test "$(find "$demo_output" -type f -iname '*.doc' | wc -l | tr -d ' ')" \
    -eq "${#demo_documents[@]}"

echo "Packaged app: $app_output"
echo "Packaged archive: $archive_output"
