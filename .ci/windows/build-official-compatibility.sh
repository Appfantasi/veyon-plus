#!/usr/bin/env bash
set -euo pipefail

BASEDIR="$(pwd)"
BUILDDIR="/tmp/build-official-veyon-x64"
ARTIFACT_ROOT="$BASEDIR"
PREFIX="/ucrt64"
TARGET="x86_64-w64-mingw32"

if [[ ! -f "$BASEDIR/CMakeLists.txt" || ! -d "$BASEDIR/plugins" ]]; then
  echo "Run this script from the checked-out official Veyon source root." >&2
  exit 2
fi

UPSTREAM_TAG="$(git -C "$BASEDIR" describe --tags --exact-match 2>/dev/null || true)"
if [[ "$UPSTREAM_TAG" != "v4.11.7" ]]; then
  echo "Expected official Veyon tag v4.11.7, found: $UPSTREAM_TAG" >&2
  exit 2
fi

if grep -R -n --include="*.cpp" --include="*.h" "isMessageContextAuthorized" \
  "$BASEDIR/plugins/classroomchat" "$BASEDIR/plugins/studentconnect" \
  "$BASEDIR/plugins/demo" "$BASEDIR/plugins/webcam"; then
  echo "A plugin still references the fork-only VeyonServerInterface virtual method." >&2
  exit 2
fi

"$BASEDIR/.ci/common/strip-ultravnc-sources.sh"

# Upstream Veyon passes hundreds of source paths to lupdate in one command.
# On Windows this exceeds cmd.exe's command-line limit; Qt supports @list-file.
TRANSLATIONS_MODULE_SOURCE="$BASEDIR/../veyon-plus-source/.ci/windows/CreateTranslations.cmake"
if [[ ! -s "$TRANSLATIONS_MODULE_SOURCE" ]]; then
  echo "Translation command-line compatibility helper is missing: $TRANSLATIONS_MODULE_SOURCE" >&2
  exit 2
fi
cp "$TRANSLATIONS_MODULE_SOURCE" "$BASEDIR/cmake/modules/CreateTranslations.cmake"

rm -rf "$BUILDDIR"
mkdir -p "$BUILDDIR"

export MINGW_PREFIX="$PREFIX"
export MINGW_TARGET="$TARGET"
export MINGW_TOOL_PREFIX="$PREFIX/bin/$TARGET-"
export CC="gcc"
export CXX="g++"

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
  -DWITH_QT6=ON \
  -DWITH_VEYON_PLUS_WEBCAM=ON \
  -DWITH_TRANSLATIONS=ON \
  -DCMAKE_C_FLAGS=-Wno-error=old-style-definition \
  -DCMAKE_CXX_FLAGS=-Wno-error=unused-but-set-variable

# Build the normal default target with Ninja. Do not invoke the upstream
# "windows-binaries" custom target: it combines Bash/MSYS commands (cp/find/rm)
# into a Windows cmd.exe command line and fails with "The syntax of the command
# is incorrect." Stage the official binary layout and NSIS installer from Bash.
ninja -C "$BUILDDIR"

PACKAGE_SCRIPT="$BASEDIR/../veyon-plus-source/.ci/windows/package-official-veyon.sh"
if [[ ! -s "$PACKAGE_SCRIPT" ]]; then
  echo "Official Windows package helper is missing: $PACKAGE_SCRIPT" >&2
  exit 2
fi
bash "$PACKAGE_SCRIPT" "$BASEDIR" "$BUILDDIR"

PLUGIN_ARTIFACT_DIR="$ARTIFACT_ROOT/veyon-plus-plugin-dlls"
rm -rf "$PLUGIN_ARTIFACT_DIR"
mkdir -p "$PLUGIN_ARTIFACT_DIR"

for plugin in webcam classroomchat studentconnect demo; do
  plugin_dll="$BUILDDIR/plugins/$plugin/$plugin.dll"
  if [[ ! -s "$plugin_dll" ]]; then
    echo "Expected official-source plugin DLL was not produced: $plugin_dll" >&2
    exit 1
  fi
  cp "$plugin_dll" "$PLUGIN_ARTIFACT_DIR/$plugin.dll"
done

shopt -s nullglob
installers=( "$BUILDDIR"/veyon-*win*-setup.exe )
shopt -u nullglob
if (( ${#installers[@]} == 0 )); then
  echo "Official Veyon Windows x64 setup installer was not produced." >&2
  exit 1
fi
cp "${installers[@]}" "$ARTIFACT_ROOT/"

echo "Official Veyon 4.11.7 add-on build and Bash-based Windows package staging completed."
