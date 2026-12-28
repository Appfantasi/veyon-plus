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
extra_plugins=()
if [[ -n "${VEYON_PLUS_EXTRA_PLUGINS:-}" ]]; then
  read -r -a extra_plugins <<< "$VEYON_PLUS_EXTRA_PLUGINS"
fi

for plugin in webcam classroomchat demo filetransfer "${extra_plugins[@]}"; do
  plugin_dll="$BUILDDIR/plugins/$plugin/$plugin.dll"
  if [[ ! -s "$plugin_dll" ]]; then
    echo "Expected standalone plugin DLL was not produced: $plugin_dll" >&2
    exit 1
  fi
  cp "$plugin_dll" "$PLUGIN_ARTIFACT_DIR/$plugin.dll"
done

mv veyon-*win* "$BASEDIR"/
