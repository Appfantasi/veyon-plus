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
QT_PLUGIN_DIR="/ucrt64/share/qt6/plugins"
TARGET="x86_64-w64-mingw32"
GCC_MAJOR="$(g++ -dumpversion | cut -d. -f1)"
DLLDIR_GCC="/usr/lib/gcc/$TARGET/$GCC_MAJOR-posix"
STRIP="$(command -v "$TARGET-strip" || command -v strip || true)"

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
  files=( $pattern )
  shopt -u nullglob
  if (( ${#files[@]} == 0 )); then
    echo "Required runtime dependency did not match: $pattern" >&2
    exit 1
  fi
  cp -f -- "${files[@]}" "$destination"
}

rm -rf "$PACKAGE_DIR"
mkdir -p "$PACKAGE_DIR/interception" "$PACKAGE_DIR/plugins/multimedia"

require_file "$BASEDIR/3rdparty/ddengine/ddengine64.dll"
require_file "$BUILDDIR/core/veyon-core.dll"
require_file "$BASEDIR/COPYING"
require_file "$BASEDIR/README.md"
require_file "$BUILDDIR/nsis/veyon.nsi"
require_file "$BASEDIR/nsis/welcome-page.bmp"
require_file "$BASEDIR/nsis/header.bmp"
require_file "$BASEDIR/nsis/installer.ico"
require_file "$BASEDIR/nsis/uninstaller.ico"

cp -a "$BASEDIR/3rdparty/interception/." "$PACKAGE_DIR/interception/"
cp "$BASEDIR/3rdparty/ddengine/ddengine64.dll" "$PACKAGE_DIR/"
cp "$BUILDDIR/core/veyon-core.dll" "$PACKAGE_DIR/"

while IFS= read -r -d '' executable; do
  cp "$executable" "$PACKAGE_DIR/"
done < <(find "$BUILDDIR" -mindepth 2 -type f -name 'veyon-*.exe' -print0)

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

# Qt image/text rendering runtime dependencies. Keep these beside the installer
# because NSIS packages the staged root DLL set; omitting them makes setup fail
# before Veyon can be installed on a clean Windows machine.
copy_glob "$DLLDIR/libturbojpeg.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libz-1.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libfreetype-6.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libharfbuzz-0.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libbrotlidec.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/libbrotlicommon.dll" "$PACKAGE_DIR/"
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
copy_glob "$QT_PLUGIN_DIR/crypto/libqca-ossl.dll" "$PACKAGE_DIR/crypto/"

copy_glob "$DLLDIR/Qt6Core.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Core5Compat.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Gui.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Widgets.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Network.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Concurrent.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6HttpServer.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6WebSockets.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/Qt6Multimedia.dll" "$PACKAGE_DIR/"

# Demo's optional system/microphone audio implementation links to Opus and uses
# the Qt FFmpeg multimedia backend. These DLLs must be alongside Veyon.exe.
copy_glob "$DLLDIR/libopus-0.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/av*.dll" "$PACKAGE_DIR/"
copy_glob "$DLLDIR/sw*.dll" "$PACKAGE_DIR/"

mkdir -p "$PACKAGE_DIR/imageformats" "$PACKAGE_DIR/platforms" "$PACKAGE_DIR/styles" "$PACKAGE_DIR/tls" "$PACKAGE_DIR/plugins/multimedia"
copy_glob "$QT_PLUGIN_DIR/imageformats/qjpeg.dll" "$PACKAGE_DIR/imageformats/"
copy_glob "$QT_PLUGIN_DIR/platforms/qwindows.dll" "$PACKAGE_DIR/platforms/"
copy_glob "$QT_PLUGIN_DIR/styles/"'*.dll' "$PACKAGE_DIR/styles/"
copy_glob "$QT_PLUGIN_DIR/tls/qopensslbackend.dll" "$PACKAGE_DIR/tls/"
copy_glob "$QT_PLUGIN_DIR/multimedia/ffmpegmediaplugin.dll" "$PACKAGE_DIR/plugins/multimedia/"

if [[ -z "$STRIP" || ! -x "$STRIP" ]]; then
  echo "Required strip utility was not found in the active MSYS2 toolchain." >&2
  exit 1
fi
# Strip every staged PE file that exists. A fixed list of globs fails under
# set -e when an optional/empty directory (for example multimedia/) has no DLLs.
while IFS= read -r -d '' staged_binary; do
  "$STRIP" "$staged_binary"
done < <(find "$PACKAGE_DIR" -type f \( -iname '*.dll' -o -iname '*.exe' \) -print0)

cp "$BASEDIR/COPYING" "$PACKAGE_DIR/"
cp "$BASEDIR/COPYING" "$PACKAGE_DIR/LICENSE.TXT"
cp "$BASEDIR/README.md" "$PACKAGE_DIR/README.TXT"
if command -v todos >/dev/null 2>&1; then
  todos "$PACKAGE_DIR"/*.TXT
fi
mkdir -p "$PACKAGE_DIR/nsis"
cp "$BASEDIR/nsis/welcome-page.bmp" "$PACKAGE_DIR/nsis/"
cp "$BASEDIR/nsis/header.bmp" "$PACKAGE_DIR/nsis/"
cp "$BASEDIR/nsis/installer.ico" "$PACKAGE_DIR/nsis/"
cp "$BASEDIR/nsis/uninstaller.ico" "$PACKAGE_DIR/nsis/"
cp "$BUILDDIR/nsis/veyon.nsi" "$PACKAGE_DIR/veyon.nsi"

for asset in welcome-page.bmp header.bmp installer.ico uninstaller.ico; do
  require_file "$PACKAGE_DIR/nsis/$asset"
done

# NSIS resolves the MUI artwork through its File instruction. Keep the artwork
# paths in native Windows form (drive letter + backslashes), not MSYS mixed form.
NSIS_ASSET_DIR_WIN="$(cygpath -aw "$PACKAGE_DIR/nsis")"
NSIS_EXE_WIN="$(cygpath -aw "$(command -v makensis)")"
NSIS_SCRIPT_WIN="$(cygpath -aw "$PACKAGE_DIR/veyon.nsi")"
export NSIS_ASSET_DIR_WIN NSIS_EXE_WIN NSIS_SCRIPT_WIN

# Anchor other relative installer inputs at the .nsi file location.
sed -i '1i !cd "${__FILEDIR__}"' "$PACKAGE_DIR/veyon.nsi"

echo "NSIS script directory: $PACKAGE_DIR"
echo "Native NSIS executable: $NSIS_EXE_WIN"
echo "Native NSIS script: $NSIS_SCRIPT_WIN"
echo "Native NSIS artwork directory: $NSIS_ASSET_DIR_WIN"
ls -l "$PACKAGE_DIR/nsis"

NSIS_HELPER_MSYS="$RUNNER_TEMP/veyon-package-nsis.ps1"
NSIS_HELPER_WIN="$(cygpath -aw "$NSIS_HELPER_MSYS")"
cat > "$NSIS_HELPER_MSYS" <<'VEYON_NSIS_POWERSHELL'
$ErrorActionPreference = "Stop"
$script = $env:NSIS_SCRIPT_WIN
$compiler = $env:NSIS_EXE_WIN
$assetDir = $env:NSIS_ASSET_DIR_WIN
$root = Split-Path -Parent $script
Set-Location -LiteralPath $root
Write-Host "Native PowerShell working directory: $(Get-Location)"

$artwork = @{
  MUI_WELCOMEFINISHPAGE_BITMAP = (Join-Path $assetDir "welcome-page.bmp")
  MUI_UNWELCOMEFINISHPAGE_BITMAP = (Join-Path $assetDir "welcome-page.bmp")
  MUI_ICON = (Join-Path $assetDir "installer.ico")
  MUI_UNICON = (Join-Path $assetDir "uninstaller.ico")
  MUI_HEADERIMAGE_BITMAP = (Join-Path $assetDir "header.bmp")
}

foreach ($name in $artwork.Keys) {
  $assetPath = $artwork[$name]
  if (-not (Test-Path -LiteralPath $assetPath -PathType Leaf)) {
    throw "NSIS artwork missing from native Windows path: $assetPath"
  }
  Write-Host "Verified NSIS asset: $assetPath"
  $pattern = "(?m)^!define " + [regex]::Escape($name) + " .*$"
  $replacement = "!define " + $name + " " + [char]34 + $assetPath + [char]34
  $scriptText = [IO.File]::ReadAllText($script)
  $scriptText = [regex]::Replace($scriptText, $pattern, [System.Text.RegularExpressions.MatchEvaluator]{
    param($match)
    return $replacement
  })
  [IO.File]::WriteAllText($script, $scriptText, [Text.Encoding]::Default)
}

# Include the Qt Multimedia backend in Veyon's Qt plugin path. The upstream
# Veyon 4.11.7 NSIS template uses forward slashes in source paths
# (File "plugins/*.dll"); accept either separator to remain robust.
$scriptText = [IO.File]::ReadAllText($script)
$pluginFilePattern = '(?m)^(?<indent>[ \t]*)File[ \t]+"plugins[/\\]\*\.dll"[ \t]*
$filePattern = "(?m)^([ \t]*File[ \t]+)\x22([^\x22]+)\x22"
$scriptText = [regex]::Replace($scriptText, $filePattern, [System.Text.RegularExpressions.MatchEvaluator]{
  param($match)
  $relative = $match.Groups[2].Value.Replace('\\', '\')
  $sourcePattern = Join-Path $root $relative
  $resolvedFiles = @(Get-ChildItem -Path $sourcePattern -ErrorAction SilentlyContinue)
  if ($resolvedFiles.Count -eq 0) {
    throw "NSIS input pattern has no matching staged files: $sourcePattern"
  }
  Write-Host "NSIS input pattern: $sourcePattern ($($resolvedFiles.Count) match(es))"
  return ($match.Groups[1].Value + [char]34 + $sourcePattern + [char]34)
})

# Keep the generated installer output inside the staged package directory as well.
$outputPattern = "(?m)^([ \t]*OutFile[ \t]+)\x22([^\x22]+)\x22"
$scriptText = [regex]::Replace($scriptText, $outputPattern, [System.Text.RegularExpressions.MatchEvaluator]{
  param($match)
  $outputPath = Join-Path $root $match.Groups[2].Value
  Write-Host "NSIS output file: $outputPath"
  return ($match.Groups[1].Value + [char]34 + $outputPath + [char]34)
})
[IO.File]::WriteAllText($script, $scriptText, [Text.Encoding]::Default)

Write-Host "Final NSIS artwork definitions:"
Select-String -LiteralPath $script -Pattern "^!define MUI_.*(BITMAP|ICON)"
Write-Host "Final NSIS file inputs:"
Select-String -LiteralPath $script -Pattern "^[ \t]*File "
& $compiler $script
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
VEYON_NSIS_POWERSHELL
powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$NSIS_HELPER_WIN"

shopt -s nullglob
installers=( "$PACKAGE_DIR"/veyon-*setup.exe )
shopt -u nullglob
if (( ${#installers[@]} != 1 )); then
  echo "Expected exactly one Veyon setup installer in $PACKAGE_DIR; found ${#installers[@]}." >&2
  exit 1
fi
mv "${installers[0]}" "$BUILDDIR/"

echo "Official Veyon 4.11.7 Windows x64 binaries and setup installer staged in $BUILDDIR."

$pluginFileMatch = [regex]::Match($scriptText, $pluginFilePattern)
if (-not $pluginFileMatch.Success) {
  Write-Host "NSIS plugin-related File directives:"
  Select-String -LiteralPath $script -Pattern 'plugins.*\.dll'
  throw "Could not locate the upstream NSIS plugin installation line."
}
$pluginFileLine = $pluginFileMatch.Value
$pluginIndent = $pluginFileMatch.Groups['indent'].Value
$multimediaPluginPattern = '(?m)^[ \t]*File[ \t]+"plugins[/\\]multimedia[/\\]\*\.dll"[ \t]*
$filePattern = "(?m)^([ \t]*File[ \t]+)\x22([^\x22]+)\x22"
$scriptText = [regex]::Replace($scriptText, $filePattern, [System.Text.RegularExpressions.MatchEvaluator]{
  param($match)
  $relative = $match.Groups[2].Value.Replace('\\', '\')
  $sourcePattern = Join-Path $root $relative
  $resolvedFiles = @(Get-ChildItem -Path $sourcePattern -ErrorAction SilentlyContinue)
  if ($resolvedFiles.Count -eq 0) {
    throw "NSIS input pattern has no matching staged files: $sourcePattern"
  }
  Write-Host "NSIS input pattern: $sourcePattern ($($resolvedFiles.Count) match(es))"
  return ($match.Groups[1].Value + [char]34 + $sourcePattern + [char]34)
})

# Keep the generated installer output inside the staged package directory as well.
$outputPattern = "(?m)^([ \t]*OutFile[ \t]+)\x22([^\x22]+)\x22"
$scriptText = [regex]::Replace($scriptText, $outputPattern, [System.Text.RegularExpressions.MatchEvaluator]{
  param($match)
  $outputPath = Join-Path $root $match.Groups[2].Value
  Write-Host "NSIS output file: $outputPath"
  return ($match.Groups[1].Value + [char]34 + $outputPath + [char]34)
})
[IO.File]::WriteAllText($script, $scriptText, [Text.Encoding]::Default)

Write-Host "Final NSIS artwork definitions:"
Select-String -LiteralPath $script -Pattern "^!define MUI_.*(BITMAP|ICON)"
Write-Host "Final NSIS file inputs:"
Select-String -LiteralPath $script -Pattern "^[ \t]*File "
& $compiler $script
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
VEYON_NSIS_POWERSHELL
powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$NSIS_HELPER_WIN"

shopt -s nullglob
installers=( "$PACKAGE_DIR"/veyon-*setup.exe )
shopt -u nullglob
if (( ${#installers[@]} != 1 )); then
  echo "Expected exactly one Veyon setup installer in $PACKAGE_DIR; found ${#installers[@]}." >&2
  exit 1
fi
mv "${installers[0]}" "$BUILDDIR/"

echo "Official Veyon 4.11.7 Windows x64 binaries and setup installer staged in $BUILDDIR."

if (-not [regex]::IsMatch($scriptText, $multimediaPluginPattern)) {
  $multimediaSetOutPath = $pluginIndent + 'SetOutPath ' + [char]34 + '$INSTDIR\plugins\multimedia' + [char]34
  $multimediaPluginFileLine = $pluginIndent + 'File "plugins/multimedia/*.dll"'
  $multimediaInstallBlock = $pluginFileLine + [Environment]::NewLine +
    $multimediaSetOutPath + [Environment]::NewLine + $multimediaPluginFileLine
  $scriptText = $scriptText.Replace($pluginFileLine, $multimediaInstallBlock)
}
$filePattern = "(?m)^([ \t]*File[ \t]+)\x22([^\x22]+)\x22"
$scriptText = [regex]::Replace($scriptText, $filePattern, [System.Text.RegularExpressions.MatchEvaluator]{
  param($match)
  $relative = $match.Groups[2].Value.Replace('\\', '\')
  $sourcePattern = Join-Path $root $relative
  $resolvedFiles = @(Get-ChildItem -Path $sourcePattern -ErrorAction SilentlyContinue)
  if ($resolvedFiles.Count -eq 0) {
    throw "NSIS input pattern has no matching staged files: $sourcePattern"
  }
  Write-Host "NSIS input pattern: $sourcePattern ($($resolvedFiles.Count) match(es))"
  return ($match.Groups[1].Value + [char]34 + $sourcePattern + [char]34)
})

# Keep the generated installer output inside the staged package directory as well.
$outputPattern = "(?m)^([ \t]*OutFile[ \t]+)\x22([^\x22]+)\x22"
$scriptText = [regex]::Replace($scriptText, $outputPattern, [System.Text.RegularExpressions.MatchEvaluator]{
  param($match)
  $outputPath = Join-Path $root $match.Groups[2].Value
  Write-Host "NSIS output file: $outputPath"
  return ($match.Groups[1].Value + [char]34 + $outputPath + [char]34)
})
[IO.File]::WriteAllText($script, $scriptText, [Text.Encoding]::Default)

Write-Host "Final NSIS artwork definitions:"
Select-String -LiteralPath $script -Pattern "^!define MUI_.*(BITMAP|ICON)"
Write-Host "Final NSIS file inputs:"
Select-String -LiteralPath $script -Pattern "^[ \t]*File "
& $compiler $script
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
VEYON_NSIS_POWERSHELL
powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$NSIS_HELPER_WIN"

shopt -s nullglob
installers=( "$PACKAGE_DIR"/veyon-*setup.exe )
shopt -u nullglob
if (( ${#installers[@]} != 1 )); then
  echo "Expected exactly one Veyon setup installer in $PACKAGE_DIR; found ${#installers[@]}." >&2
  exit 1
fi
mv "${installers[0]}" "$BUILDDIR/"

echo "Official Veyon 4.11.7 Windows x64 binaries and setup installer staged in $BUILDDIR."
