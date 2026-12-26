#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 2 ]]; then
  echo "Usage: package-official-veyon.sh <official-source-root> <build-dir>" >&2
  exit 2
fi

BASEDIR="$(cd "$1" && pwd)"
BUILDDIR="$(cd "$2" && pwd)"
PACKAGE_NAME="veyon-win64-4.11.7.0"
PACKAGE_DIR="$BUILDDIR/$PACKAGE_NAME"
DLLDIR="/ucrt64/bin"
DLLDIR_LIB="/ucrt64/lib"
TARGET="x86_64-w64-mingw32"
GCC_MAJOR="$(g++ -dumpversion | cut -d. -f1)"
DLLDIR_GCC="/usr/lib/gcc/$TARGET/$GCC_MAJOR-posix"
STRIP="/ucrt64/bin/$TARGET-strip"

require_file() {
  local file="$1"
  if [[ ! -s "$file" ]]; then
    echo "Required packaging input is missing: $file" >&2
    exit 1
  fi
}

copy_glob() {
  local pattern="$1"
  local destination="$2"
  local files=()
  shopt -s nullglob
  # The patterns passed here are controlled dependency paths, not user input.
  files=( $pattern )
  shopt -u nullglob
  if (( ${#files[@]} == 0 )); then
    echo "Required runtime dependency did not match: $pattern" >&2
    exit 1
  fi
  cp -f -- "${files[@]}" "$destination"
}

rm -rf "$PACKAGE_DIR"
mkdir -p "$PACKAGE_DIR/interception" "$PACKAGE_DIR/plugins"

require_file "$BASEDIR/3rdparty/ddengine/ddengine64.dll"
require_file "$BUILDDIR/core/veyon-core.dll"
require_file "$BASEDIR/COPYING"
require_file "$BASEDIR/README.md"
require_file "$BUILDDIR/nsis/veyon.nsi"

cp -a "$BASEDIR/3rdparty/interception/." "$PACKAGE_DIR/interception/"
cp "$BASEDIR/3rdparty/ddengine/ddengine64.dll" "$PACKAGE_DIR/"
cp "$BUILDDIR/core/veyon-core.dll" "$PACKAGE_DIR/"

# Stage all Veyon application executables without invoking find -exec through cmd.exe.
while IFS= read -r -d '' executable; do
  cp "$executable" "$PACKAGE_DIR/"
done < <(find "$BUILDDIR" -mindepth 2 -type f -name 'veyon-*.exe' -print0)

# Stage all native plugin DLLs, matching the official WindowsInstaller.cmake layout.
while IFS= read -r -d '' plugin_dll; do
  cp "$plugin_dll" "$PACKAGE_DIR/plugins/"
done < <(find "$BUILDDIR/plugins" -type f -name '*.dll' -print0)

shopt -s nullglob
plugin_libs=( "$PACKAGE_DIR"/plugins/lib*.dll )
vnchooks=( "$PACKAGE_DIR"/plugins/vnchooks.dll )
shopt -u nullglob
if (( ${#plugin_libs[@]} > 0 )); then
  mv "${plugin_libs[@]}" "$PACKAGE_DIR/"
fi
if (( ${#vnchooks[@]} != 1 )); then
  echo "Expected the UltraVNC vnchooks.dll in the native plugin output." >&2
  exit 1
fi
mv "${vnchooks[0]}" "$PACKAGE_DIR/"

mkdir -p "$PACKAGE_DIR/translations"
copy_glob "$BUILDDIR/translations/"'*.qm' "$PACKAGE_DIR/translations/"

copy_glob "$DLLDIR/libjpeg-8.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libpng16-16.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libcrypto-"'*.dll' "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libssl-"'*.dll' "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libqca-qt6.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libsasl2-3.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libldap.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/liblber.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/interception.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/liblzo2-2.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/zlib1.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libvncclient.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libvncserver.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libwinpthread-1.dll" "$PACKAGE_DIR/"
# Resolve GCC runtime DLLs from the active compiler first, then search the
# installed UCRT64/GCC trees. MSYS2 package layouts can move these files
# between /ucrt64/bin and the versioned GCC runtime directory.
copy_gcc_runtime() {
  local name="$1"
  local candidate
  candidate="$(g++ -print-file-name="$name")"
  if [[ ! -s "$candidate" ]]; then
    candidate="$(find /ucrt64 /usr/lib/gcc -type f -name "$name" -print -quit 2>/dev/null || true)"
  fi
  if [[ -z "$candidate" || ! -s "$candidate" ]]; then
    echo "Required GCC runtime DLL was not found: $name" >&2
    exit 1
  fi
  cp -f -- "$candidate" "$PACKAGE_DIR/"
}

copy_gcc_runtime_optional() {
  local name="$1"
  local candidate
  candidate="$(g++ -print-file-name="$name")"
  if [[ -s "$candidate" ]]; then
    cp -f -- "$candidate" "$PACKAGE_DIR/"
    return
  fi
  # Some current UCRT64 GCC builds do not ship libssp separately. Only fail
  # when a staged PE binary actually imports it.
  if find "$PACKAGE_DIR" -type f \( -iname '*.dll' -o -iname '*.exe' \) -print0 |
      xargs -0 -r objdump -p 2>/dev/null |
      grep -Fqi "DLL Name: $name"; then
    echo "A staged binary imports $name, but the runtime DLL was not found." >&2
    exit 1
  fi
  echo "Optional GCC runtime not installed and not imported: $name"
}

copy_gcc_runtime "libstdc++-6.dll"
copy_gcc_runtime_optional "libssp-0.dll"
copy_gcc_runtime "libgcc_s_seh-1.dll"

mkdir -p "$PACKAGE_DIR/crypto"
copy_glob "/ucrt64/share/qt6/plugins/crypto/libqca-ossl.dll" "$PACKAGE_DIR/crypto/"

copy_glob "$DLLDIR/Qt6Core.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Core5Compat.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Gui.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Widgets.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Network.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Concurrent.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6HttpServer.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6WebSockets.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Multimedia.dll" "$PACKAGE_DIR/"

mkdir -p "$PACKAGE_DIR/imageformats" "$PACKAGE_DIR/platforms" "$PACKAGE_DIR/styles" "$PACKAGE_DIR/tls" "$PACKAGE_DIR/multimedia"
copy_glob "/ucrt64/plugins/imageformats/qjpeg.dll" "$PACKAGE_DIR/imageformats/"
copy_glob "/ucrt64/plugins/platforms/qwindows.dll" "$PACKAGE_DIR/platforms/"
copy_glob "/ucrt64/plugins/styles/"'*.dll' "$PACKAGE_DIR/styles/"
copy_glob "/ucrt64/plugins/tls/qopensslbackend.dll" "$PACKAGE_DIR/tls/"
copy_glob "/ucrt64/share/qt6/plugins/multimedia/ffmpegmediaplugin.dll" "$PACKAGE_DIR/multimedia/"

require_file "$STRIP"
"$STRIP" \
  "$PACKAGE_DIR"/*.dll \
  "$PACKAGE_DIR"/*.exe \
  "$PACKAGE_DIR"/plugins/*.dll \
  "$PACKAGE_DIR"/platforms/*.dll \
  "$PACKAGE_DIR"/styles/*.dll \
  "$PACKAGE_DIR"/multimedia/*.dll \
  "$PACKAGE_DIR"/crypto/*.dll

cp "$BASEDIR/COPYING" "$PACKAGE_DIR/"
cp "$BASEDIR/COPYING" "$PACKAGE_DIR/LICENSE.TXT"
cp "$BASEDIR/README.md" "$PACKAGE_DIR/README.TXT"
if command -v todos >/dev/null 2>&1; then
  todos "$PACKAGE_DIR"/*.TXT
fi
cp -a "$BASEDIR/nsis" "$PACKAGE_DIR/"
cp "$BUILDDIR/nsis/veyon.nsi" "$PACKAGE_DIR/veyon.nsi"

# Invoke NSIS directly from the MSYS2 Bash script. The upstream CMake target
# routes Unix commands (find/cp/rm/mkdir) through cmd.exe on Windows Ninja.
(
  cd "$BUILDDIR"
  makensis "$PACKAGE_NAME/veyon.nsi"
)

shopt -s nullglob
installers=( "$PACKAGE_DIR"/veyon-*setup.exe )
shopt -u nullglob
if (( ${#installers[@]} != 1 )); then
  echo "Expected exactly one Veyon setup installer in $PACKAGE_DIR; found ${#installers[@]}." >&2
  exit 1
fi
mv "${installers[0]}" "$BUILDDIR/"

echo "Official Veyon 4.11.7 Windows x64 binaries and setup installer staged in $BUILDDIR."
