#!/usr/bin/env bash
set -euo pipefail

src="$(cygpath -u "$1")"
build="$(cygpath -u "$2")"
install_name="$3"
dll_dir="$(cygpath -u "$4")"
dll_lib="$(cygpath -u "$5")"
dll_gcc="$(cygpath -u "$6")"
dll_gcc_runtime="$7"
dll_ddengine="$8"
mingw_tool_prefix="$9"

cd "$build"
rm -rf "${install_name}"*
mkdir -p "${install_name}/interception"
cp "$src"/3rdparty/interception/* "${install_name}/interception"
cp "$src/3rdparty/ddengine/$dll_ddengine" "${install_name}"
cp core/veyon-core.dll "${install_name}"
for exe in \
  cli/veyon-*.exe \
  configurator/veyon-*.exe \
  master/veyon-*.exe \
  server/veyon-*.exe \
  service/veyon-*.exe \
  worker/veyon-*.exe; do
  if [[ -f "$exe" ]]; then
    cp "$exe" "${install_name}/"
  fi
done

# The complete installer must always contain the Veyon Master application.
if [[ ! -s "${install_name}/veyon-master.exe" ]]; then
  echo "Required Veyon Master executable is missing from the installer staging directory." >&2
  exit 1
fi

mkdir -p "${install_name}/plugins"
# Include both the native Veyon File Transfer plugin (Distribuisci/Raccogli)
# and the independent Classroom Chat plugin in the complete installer.
find plugins/ -name '*.dll' -exec cp '{}' "${install_name}/plugins/" \;

# Fail packaging if either required plugin is missing.
test -s "${install_name}/plugins/classroomchat.dll"
test -s "${install_name}/plugins/filetransfer.dll"
mv "${install_name}"/plugins/lib*.dll "${install_name}"
mv "${install_name}"/plugins/vnchooks.dll "${install_name}"
mkdir -p "${install_name}/translations"
cp translations/*qm "${install_name}/translations/"
cp "$dll_dir"/libjpeg-8.dll "${install_name}"
cp "$dll_dir"/libpng16-16.dll "${install_name}"
cp "$dll_dir"/libcrypto-*-x64.dll "$dll_dir"/libssl-*-x64.dll "${install_name}"
cp "$dll_dir"/libqca-qt6.dll "${install_name}"
cp "$dll_dir"/libsasl2-3.dll "${install_name}"
cp "$dll_dir"/libldap.dll "$dll_dir"/liblber.dll "${install_name}"
cp "$dll_dir"/interception.dll "${install_name}"
cp "$dll_dir"/liblzo2-2.dll "${install_name}"
if [[ -f "$dll_dir/libturbojpeg.dll" ]]; then
  cp "$dll_dir/libturbojpeg.dll" "${install_name}"
fi
cp "$dll_dir/zlib1.dll" "$dll_dir/libz-1.dll" "$dll_dir/libwinpthread-1.dll" "${install_name}"
# Runtime compression and text-rendering libraries used by Qt and its plugins.
cp "$dll_dir/libzstd.dll" "$dll_dir/libbrotlidec.dll" "$dll_dir/libbrotlicommon.dll" "${install_name}"
cp "$dll_dir/libfreetype-6.dll" "$dll_dir/libmd4c.dll" "$dll_dir/libharfbuzz-0.dll" "${install_name}"
cp "$dll_dir/libicuuc79.dll" "$dll_dir/libicuin79.dll" "$dll_dir/libicudt79.dll" "${install_name}"
cp "$dll_dir/libb2-1.dll" "$dll_dir/libdouble-conversion.dll" "$dll_dir/libpcre2-16-0.dll" "$dll_dir/libbz2-1.dll" "${install_name}"
cp "$dll_dir/libpcre2-8-0.dll" "$dll_dir/libgraphite2.dll" "$dll_dir/libintl-8.dll" "$dll_dir/libiconv-2.dll" "${install_name}"
# GLib's UCRT64 package names the runtime with the -0 ABI suffix.
cp "$dll_dir/libglib-2.0-0.dll" "${install_name}"
# Keep the unsuffixed filename too for builds/components that request it.
cp "$dll_dir/libglib-2.0-0.dll" "${install_name}/libglib-2.0.dll"
cp "$dll_gcc/libstdc++-6.dll" "${install_name}"
cp "$dll_gcc/$dll_gcc_runtime" "${install_name}"
mkdir -p "${install_name}/crypto"
cp "$dll_dir/../share/qt6/plugins/crypto/libqca-ossl.dll" "${install_name}/crypto"
cp "$dll_dir"/Qt6Core.dll "$dll_dir"/Qt6Core5Compat.dll "$dll_dir"/Qt6Gui.dll \
  "$dll_dir"/Qt6Widgets.dll "$dll_dir"/Qt6Network.dll "$dll_dir"/Qt6Concurrent.dll \
  "$dll_dir"/Qt6HttpServer.dll "$dll_dir"/Qt6WebSockets.dll "${install_name}"
mkdir -p "${install_name}/imageformats"
cp "$dll_dir/../share/qt6/plugins/imageformats/qjpeg.dll" "${install_name}/imageformats"
mkdir -p "${install_name}/platforms"
cp "$dll_dir/../share/qt6/plugins/platforms/qwindows.dll" "${install_name}/platforms"
mkdir -p "${install_name}/styles"
cp "$dll_dir/../share/qt6/plugins/styles/"*.dll "${install_name}/styles"
mkdir -p "${install_name}/tls"
cp "$dll_dir/../share/qt6/plugins/tls/qopensslbackend.dll" "${install_name}/tls"

# UCRT64 uses the native "strip" command; the triplet-prefixed variant may not exist.
strip_tool="${mingw_tool_prefix}strip"
if ! command -v "$strip_tool" >/dev/null 2>&1; then
  strip_tool="$(command -v strip || true)"
fi
if [[ -z "$strip_tool" ]]; then
  echo "No compatible MinGW strip utility found (tried '${mingw_tool_prefix}strip' and 'strip')." >&2
  exit 1
fi
echo "Using strip utility: $strip_tool"
"$strip_tool" "${install_name}"/*.dll "${install_name}"/*.exe \
  "${install_name}"/plugins/*.dll "${install_name}"/platforms/*.dll \
  "${install_name}"/styles/*.dll "${install_name}"/crypto/*.dll
cp "$src/COPYING" "${install_name}"
cp "$src/COPYING" "${install_name}/LICENSE.TXT"
cp "$src/README.md" "${install_name}/README.TXT"
todos "${install_name}"/*.TXT
cp -ra "$src/nsis" "${install_name}"
cp "$build/nsis/veyon.nsi" "${install_name}"
find "${install_name}" -ls
