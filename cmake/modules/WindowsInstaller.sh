#!/usr/bin/env bash
set -euo pipefail

build="$(cygpath -u "$1")"
install_name="$2"
makensis="$(cygpath -u "$3")"

if [[ ! -x "$makensis" ]]; then
  echo "NSIS compiler not found or not executable: $makensis" >&2
  exit 1
fi

if [[ ! -f "$build/$install_name/veyon.nsi" ]]; then
  echo "NSIS script not found: $build/$install_name/veyon.nsi" >&2
  exit 1
fi

echo "Using NSIS compiler: $makensis"
cd "$build/$install_name"
"$makensis" "veyon.nsi"
cd "$build"

shopt -s nullglob
installer_files=( "$install_name"/veyon-*setup.exe )
if (( ${#installer_files[@]} == 0 )); then
  echo "NSIS completed but no installer matching '$install_name/veyon-*setup.exe' was generated." >&2
  exit 1
fi

mv "${installer_files[@]}" ..
rm -rf "$install_name"
printf 'Created installer(s):\n'
printf '  %s\n' "${installer_files[@]##*/}"
