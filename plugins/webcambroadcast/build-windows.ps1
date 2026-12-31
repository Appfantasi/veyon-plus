# Script PowerShell per compilazione Windows (ambiente MinGW/MSYS2 Veyon 4.11.7+)
# Nota: genera un plugin indipendente (webcambroadcast.dll) senza sostituire webcam.dll
param(
    [string]$VeyonSrc = "..\veyon",
    [string]$InstallDir = "C:\Program Files\Veyon",
    [switch]$CopyToVeyon = $false
)

$ErrorActionPreference = "Stop"
$PluginDest = Join-Path $VeyonSrc "plugins\webcambroadcast"

Write-Host "1) Copia file del plugin Webcam Broadcast Docente in $PluginDest"
New-Item -ItemType Directory -Force -Path $PluginDest | Out-Null
Copy-Item -Force *.h, *.cpp, *.json, *.sdp, CMakeLists.txt -Destination $PluginDest

$PluginsCmake = Join-Path $VeyonSrc "plugins\CMakeLists.txt"
$Entry = "add_subdirectory(webcambroadcast)"
if (-not (Select-String -Path $PluginsCmake -SimpleMatch $Entry -Quiet)) {
    Add-Content -Path $PluginsCmake -Value "`n$Entry"
}

Write-Host "2) Avvio build CMake target webcambroadcast (Release)"
cmake -B "$VeyonSrc\build" -S $VeyonSrc -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$VeyonSrc\build" --target webcambroadcast

$BuiltDll = Get-ChildItem -Path "$VeyonSrc\build\plugins\webcambroadcast" -Filter "*.dll" | Select-Object -First 1
if (-not $BuiltDll) {
    Write-Warning "Nessuna DLL trovata in $VeyonSrc\build\plugins\webcambroadcast"
} else {
    Write-Host "DLL generata: $($BuiltDll.FullName)"
    if (Get-Command objdump -ErrorAction SilentlyContinue) {
        Write-Host "Dipendenze DLL:"
        objdump -p $BuiltDll.FullName | Select-String "DLL Name:"
    }
}

Write-Host "3) Verifica presenza binari locali FFmpeg/FFplay (opzionale senza PATH)"
$TargetFfmpeg = Join-Path $InstallDir "ffmpeg"
if (Test-Path "$env:MINGW_PREFIX\bin\ffmpeg.exe") {
    Write-Host "   Trovato ffmpeg.exe in MSYS2: $env:MINGW_PREFIX\bin\ffmpeg.exe"
} else {
    Write-Host "   Ricorda di copiare ffmpeg.exe e ffplay.exe in $TargetFfmpeg"
}

if ($CopyToVeyon -and $BuiltDll) {
    Write-Host "4) Installazione plugin indipendente in $InstallDir\plugins\ (webcam.dll invariata)"
    Copy-Item -Force $BuiltDll.FullName -Destination (Join-Path $InstallDir "plugins\")
    if (Test-Path "$env:MINGW_PREFIX\bin\ffmpeg.exe") {
        New-Item -ItemType Directory -Force -Path $TargetFfmpeg | Out-Null
        Copy-Item -Force "$env:MINGW_PREFIX\bin\ffmpeg.exe", "$env:MINGW_PREFIX\bin\ffplay.exe" -Destination $TargetFfmpeg
    }
    Write-Host "Riavvia il servizio VeyonService per attivare il plugin."
} else {
    Write-Host "Completato. Esegui con -CopyToVeyon oppure copia $($BuiltDll.Name) in $InstallDir\plugins\"
}
