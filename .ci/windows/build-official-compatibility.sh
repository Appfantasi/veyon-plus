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

PACKAGE_DIR="$BUILDDIR/veyon-win64-4.11.7.0"
if [[ ! -d "$PACKAGE_DIR" ]]; then
  echo "The staged official Veyon package directory is missing: $PACKAGE_DIR" >&2
  exit 1
fi

PLUGIN_RUNTIME_DIR="$ARTIFACT_ROOT/veyon-plus-plugin-runtime"
rm -rf "$PLUGIN_RUNTIME_DIR"
mkdir -p "$PLUGIN_RUNTIME_DIR/plugins/multimedia"

for runtime_dll in Qt6Multimedia.dll libopus-0.dll libpcre2-16-0.dll libbz2-1.dll libglib-2.0-0.dll libgraphite2.dll libpcre2-8-0.dll libintl-8.dll libiconv-2.dll libffi-8.dll; do
  if [[ ! -s "$PACKAGE_DIR/$runtime_dll" ]]; then
    echo "Required Demo runtime DLL was not staged: $PACKAGE_DIR/$runtime_dll" >&2
    exit 1
  fi
  cp "$PACKAGE_DIR/$runtime_dll" "$PLUGIN_RUNTIME_DIR/"
done

ffmpeg_runtime_count=0
for runtime_dll in "$PACKAGE_DIR"/av*.dll "$PACKAGE_DIR"/sw*.dll; do
  if [[ -s "$runtime_dll" ]]; then
    cp "$runtime_dll" "$PLUGIN_RUNTIME_DIR/"
    ffmpeg_runtime_count=$((ffmpeg_runtime_count + 1))
  fi
done
if (( ffmpeg_runtime_count < 5 )); then
  echo "Expected the Qt Multimedia FFmpeg runtime DLL set; found $ffmpeg_runtime_count." >&2
  exit 1
fi

multimedia_plugin="$PACKAGE_DIR/plugins/multimedia/ffmpegmediaplugin.dll"
if [[ ! -s "$multimedia_plugin" ]]; then
  echo "Qt Multimedia FFmpeg plugin is missing from the staged package." >&2
  exit 1
fi
cp "$multimedia_plugin" "$PLUGIN_RUNTIME_DIR/plugins/multimedia/"

echo "Demo Qt Multimedia/Opus runtime bundle staged in $PLUGIN_RUNTIME_DIR."

# Resolve the complete load-time dependency graph for both add-ons and the
# Qt Multimedia FFmpeg backend. Fail before Defender/package creation if any
# native DLL dependency is unresolved in the staged official runtime.
DEPENDENCY_REPORT="$ARTIFACT_ROOT/veyon-plus-plugin-runtime-dependency-check.txt"
: > "$DEPENDENCY_REPORT"
export PATH="$PACKAGE_DIR:$PREFIX/bin:$PATH"

check_runtime_dependencies() {
  local binary="$1"
  local output
  {
    echo "=== $(basename "$binary") ==="
  } >> "$DEPENDENCY_REPORT"
  if ! output="$(ldd "$binary" 2>&1)"; then
    printf '%s\n' "$output" | tee -a "$DEPENDENCY_REPORT" >&2
    echo "Dependency inspection failed for $binary" >&2
    return 1
  fi
  printf '%s\n' "$output" >> "$DEPENDENCY_REPORT"
  if grep -Fq "not found" <<< "$output"; then
    echo "Unresolved runtime dependency found for $binary" >&2
    return 1
  fi
}

for plugin in demo webcam; do
  check_runtime_dependencies "$PLUGIN_ARTIFACT_DIR/$plugin.dll"
done
while IFS= read -r -d '' runtime_binary; do
  check_runtime_dependencies "$runtime_binary"
done < <(find "$PLUGIN_RUNTIME_DIR" -type f -iname '*.dll' -print0)

echo "Demo/Webcam and multimedia runtime dependencies resolved successfully."

shopt -s nullglob
installers=( "$BUILDDIR"/veyon-*win*-setup.exe )
shopt -u nullglob
if (( ${#installers[@]} == 0 )); then
  echo "Official Veyon Windows x64 setup installer was not produced." >&2
  exit 1
fi
cp "${installers[@]}" "$ARTIFACT_ROOT/"

echo "Official Veyon 4.11.7 add-on build and Bash-based Windows package staging completed."
