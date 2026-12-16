[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$serverExe = Join-Path (Split-Path -Parent $PSScriptRoot) 'lan-chat-server.exe'
if (-not (Test-Path -LiteralPath $serverExe)) {
    throw "Eseguibile server non trovato: $serverExe"
}

Write-Host 'Creazione account LAN Chat'
Write-Host 'Usare un nome semplice, senza spazi (es. docente, studente01).'
$username = (Read-Host 'Nome account').Trim()
if ([string]::IsNullOrWhiteSpace($username) -or $username -match '\s') {
    throw 'Il nome account non può essere vuoto o contenere spazi.'
}
Write-Host 'Ruolo account:'
Write-Host '  1 - Docente (amministratore LAN Chat)'
Write-Host '  2 - Studente'
$choice = (Read-Host 'Selezionare 1 oppure 2').Trim()
switch ($choice) {
    '1' { $role = 'teacher' }
    '2' { $role = 'student' }
    default { throw 'Scelta non valida. Nessun account creato.' }
}
Write-Host 'La password sarà richiesta due volte e non verrà mostrata.'
& $serverExe --add-account $username --role $role
if ($LASTEXITCODE -ne 0) {
    throw "Creazione account non riuscita (codice $LASTEXITCODE). Verificare che l'account non esista già e riprovare."
}
Write-Host "Account '$username' creato correttamente."
