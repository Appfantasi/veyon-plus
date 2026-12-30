#!/usr/bin/env bash

set -euo pipefail

BASEDIR="$(pwd)"
BUILDDIR="/tmp/build-$1"

if [[ "$1" != "x86_64" ]]; then
  echo "Only Windows x64 builds are supported by this workflow." >&2
  exit 2
fi

PREFIX="${MINGW_PREFIX:-/ucrt64}"
TARGET="${MINGW_TARGET:-x86_64-w64-mingw32}"

"$BASEDIR/.ci/common/strip-ultravnc-sources.sh"

rm -rf "$BUILDDIR"
mkdir -p "$BUILDDIR"
cd "$BUILDDIR"

extra_plugins=()
if [[ -n "${VEYON_PLUS_EXTRA_PLUGINS:-}" ]]; then
  read -r -a extra_plugins <<< "${VEYON_PLUS_EXTRA_PLUGINS//,/ }"
fi

for plugin in "${extra_plugins[@]}"; do
  if [[ "$plugin" == "internetcontrol" ]]; then
    payload_dir="$BASEDIR/packaging/extra-plugins/internetcontrol-b64"
    shopt -s nullglob
    payload_parts=("$payload_dir"/part-*.txt)
    shopt -u nullglob
    if [[ "${#payload_parts[@]}" -ne 17 ]]; then
      echo "Internet Control payload is incomplete: expected 17 base64 parts, found ${#payload_parts[@]}." >&2
      exit 1
    fi

    payload_b64="$BUILDDIR/internetcontrol.tar.xz.b64"
    payload_archive="$BUILDDIR/internetcontrol.tar.xz"
    cat "${payload_parts[@]}" > "$payload_b64"
    base64 -d "$payload_b64" > "$payload_archive"

    expected_archive_sha="364f6d2922d24dcc62f3eddd5c5343d1eb6b5530b9421d48c53b02da642f5937"
    actual_archive_sha="$(sha256sum "$payload_archive" | awk '{print tolower($1)}')"
    if [[ "$actual_archive_sha" != "$expected_archive_sha" ]]; then
      echo "Internet Control source archive SHA-256 mismatch: $actual_archive_sha" >&2
      exit 1
    fi

    mkdir -p "$BUILDDIR/external-plugins"
    tar -xJf "$payload_archive" -C "$BUILDDIR/external-plugins"
    INTERNETCONTROL_DLL="$BUILDDIR/external-plugins/internetcontrol.dll"
    if [[ ! -s "$INTERNETCONTROL_DLL" ]]; then
      echo "Internet Control DLL was not extracted." >&2
      exit 1
    fi
    expected_dll_sha="9ebe329bbd5f75816a4f0661ff12d846d1517347d0cebcb25ce9876418340c4a"
    actual_dll_sha="$(sha256sum "$INTERNETCONTROL_DLL" | awk '{print tolower($1)}')"
    if [[ "$actual_dll_sha" != "$expected_dll_sha" ]]; then
      echo "Internet Control DLL SHA-256 mismatch: $actual_dll_sha" >&2
      exit 1
    fi

    CMAKE_FLAGS="${CMAKE_FLAGS:-} -DVEYON_PLUS_INTERNETCONTROL_DLL=$INTERNETCONTROL_DLL"
    export CMAKE_FLAGS
  fi
done

export MINGW_PREFIX="$PREFIX"
export MINGW_TARGET="$TARGET"
export MINGW_TOOL_PREFIX="$PREFIX/bin/$TARGET-"
export CC="gcc"
export CXX="g++"

# Keep paths in MSYS2 form here. MSYS2 converts POSIX paths to native Windows
# paths when invoking CMake; pre-converting them to D:/... causes malformed
# paths such as /tmp/build/D:/... inside CMake package files.
cmake -S "$BASEDIR" -B "$BUILDDIR" \
  -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
  -DCMAKE_PREFIX_PATH="$PREFIX" \
  -DMINGW_PREFIX="$PREFIX" \
  -DMINGW_TARGET="$TARGET" \
  -DMINGW_TOOL_PREFIX="$PREFIX/bin/$TARGET-" \
  -DQT_TRANSLATIONS_DIR="$PREFIX/share/qt6/translations" \
  ${CMAKE_FLAGS:-}

if [[ -z "${2:-}" ]]; then
  if ! ninja create-windows-installer; then
    echo "Packaging failed. Dumping generated Windows batch files for diagnosis:"
    find "$BUILDDIR" -type f -name 'windows-binaries-*.bat' -print -exec sed -n '1,160p' {} \;
    exit 1
  fi
else
  ninja "${@:2}"
fi

PLUGIN_ARTIFACT_DIR="$BASEDIR/veyon-plus-plugin-dlls"
rm -rf "$PLUGIN_ARTIFACT_DIR"
mkdir -p "$PLUGIN_ARTIFACT_DIR"
for plugin in webcam classroomchat demo filetransfer "${extra_plugins[@]}"; do
  if [[ "$plugin" == "internetcontrol" ]]; then
    plugin_dll="$BUILDDIR/external-plugins/internetcontrol.dll"
  else
    plugin_dll="$BUILDDIR/plugins/$plugin/$plugin.dll"
  fi
  if [[ ! -s "$plugin_dll" ]]; then
    echo "Expected standalone plugin DLL was not produced: $plugin_dll" >&2
    exit 1
  fi
  cp "$plugin_dll" "$PLUGIN_ARTIFACT_DIR/$plugin.dll"
done

mv veyon-*win* "$BASEDIR"/
