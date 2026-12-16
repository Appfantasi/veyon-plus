[CmdletBinding()]
param([ValidateRange(1,65535)][int]$Port = 38473)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$serverExe = Join-Path (Split-Path -Parent $PSScriptRoot) 'lan-chat-server.exe'
$certificateDirectory = Join-Path $env:ProgramData 'VeyonPlus\LANChat\certificates'
$certificate = Join-Path $certificateDirectory 'lan-chat-server.crt'
$privateKey = Join-Path $certificateDirectory 'private\server\lan-chat-server.key.pem'

if (-not (Test-Path -LiteralPath $serverExe)) {
    throw "Eseguibile server non trovato: $serverExe"
}
if (-not (Test-Path -LiteralPath $certificate)) {
    throw "Certificato server non trovato. Eseguire prima 'Genera certificati LAN Chat'. Percorso atteso: $certificate"
}
if (-not (Test-Path -LiteralPath $privateKey)) {
    throw "Chiave privata server non trovata: $privateKey"
}

Write-Host 'Avvio del server LAN Chat...'
Write-Host "Porta TCP/TLS: $Port"
Write-Host "Certificato: $certificate"
Write-Host 'Lasciare aperta questa finestra durante la lezione. Premere Ctrl+C per fermare il server.'
& $serverExe --certificate $certificate --private-key $privateKey --port $Port
if ($LASTEXITCODE -ne 0) {
    Write-Error "Il server LAN Chat è terminato con codice $LASTEXITCODE."
}
