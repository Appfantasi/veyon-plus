[CmdletBinding()]
param(
    [string[]]$DnsName = @(),
    [string[]]$IpAddress = @(),
    [string]$OutputDirectory = "",
    [switch]$Force
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $env:ProgramData "VeyonPlus\LANChat\certificates"
}
$OutputDirectory = [System.IO.Path]::GetFullPath($OutputDirectory)

$bundledOpenSsl = Join-Path $PSScriptRoot "openssl\openssl.exe"
if (Test-Path -LiteralPath $bundledOpenSsl) {
    $script:OpenSslPath = $bundledOpenSsl
    $bundledConfig = Join-Path $PSScriptRoot "openssl\openssl.cnf"
    if (Test-Path -LiteralPath $bundledConfig) {
        $env:OPENSSL_CONF = $bundledConfig
    }
    $opensslRuntime = Join-Path $PSScriptRoot "openssl"
    $serverRuntime = Split-Path -Parent $PSScriptRoot
    $env:PATH = "$opensslRuntime;$serverRuntime;$env:PATH"
} else {
    $opensslCommand = Get-Command openssl -ErrorAction SilentlyContinue
    if (-not $opensslCommand) {
        throw "OpenSSL non trovato. Usare il pacchetto LAN Chat completo oppure installare OpenSSL e aggiungerlo al PATH."
    }
    $script:OpenSslPath = if ($opensslCommand.Source) { $opensslCommand.Source } else { $opensslCommand.Path }
}

function Invoke-OpenSsl {
    param([Parameter(Mandatory = $true)][string[]]$Arguments)

    & $script:OpenSslPath @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Comando OpenSSL non riuscito (codice $LASTEXITCODE): $($Arguments -join ' ')"
    }
}

function Set-PrivateDirectoryAcl {
    param([Parameter(Mandatory = $true)][string]$Path)

    $identity = [System.Security.Principal.WindowsIdentity]::GetCurrent().Name
    $rules = @(
        "$($identity):(OI)(CI)F",
        "*S-1-5-18:(OI)(CI)F",
        "*S-1-5-32-544:(OI)(CI)F"
    )
    & icacls.exe $Path /inheritance:r /grant:r $rules | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "Impossibile proteggere i permessi della cartella privata: $Path"
    }
}

$dnsNamesList = [System.Collections.Generic.List[string]]::new()
if (-not [string]::IsNullOrWhiteSpace($env:COMPUTERNAME)) {
    $dnsNamesList.Add($env:COMPUTERNAME)
}

try {
    $computer = Get-CimInstance -ClassName Win32_ComputerSystem -ErrorAction Stop
    if ($computer.PartOfDomain -and
        -not [string]::IsNullOrWhiteSpace($computer.Domain) -and
        $computer.Domain -ne "WORKGROUP") {
        $dnsNamesList.Add("$($env:COMPUTERNAME).$($computer.Domain)")
    }
} catch {
    Write-Warning "Impossibile rilevare automaticamente il dominio Windows. Verrà usato il nome del PC."
}

foreach ($name in $DnsName) {
    if (-not [string]::IsNullOrWhiteSpace($name)) {
        $dnsNamesList.Add($name.Trim().TrimEnd("."))
    }
}

$dnsNames = @($dnsNamesList | ForEach-Object { $_.Trim().TrimEnd(".") } |
    Where-Object { $_ } | Select-Object -Unique)
if ($dnsNames.Count -eq 0) {
    throw "Specificare almeno un nome DNS valido con -DnsName."
}

$dnsPattern = '^(?=.{1,253}$)(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?)(?:\.(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?))*$'
foreach ($name in $dnsNames) {
    if ($name -notmatch $dnsPattern) {
        throw "Nome DNS non valido: $name"
    }
}

$ipAddresses = @()
foreach ($value in $IpAddress) {
    $parsed = [System.Net.IPAddress]::Parse($value)
    if ($parsed.AddressFamily -ne [System.Net.Sockets.AddressFamily]::InterNetwork) {
        throw "Sono ammessi solo indirizzi IPv4: $value"
    }
    $ipAddresses += $parsed.ToString()
}
$ipAddresses = @($ipAddresses | Select-Object -Unique)

$privateRoot = Join-Path $OutputDirectory "private"
$caPrivateDirectory = Join-Path $privateRoot "ca"
$serverPrivateDirectory = Join-Path $privateRoot "server"
New-Item -ItemType Directory -Force -Path $OutputDirectory, $privateRoot, $caPrivateDirectory, $serverPrivateDirectory | Out-Null

$caKeyPath = Join-Path $caPrivateDirectory "lan-chat-ca.key.pem"
$caCertificatePath = Join-Path $OutputDirectory "lan-chat-ca.crt"
$serverKeyPath = Join-Path $serverPrivateDirectory "lan-chat-server.key.pem"
$serverCertificatePath = Join-Path $OutputDirectory "lan-chat-server.crt"
$csrPath = Join-Path $OutputDirectory "lan-chat-server.csr"
$extensionsPath = Join-Path $OutputDirectory "lan-chat-server-extensions.cnf"

$hasCaKey = Test-Path -LiteralPath $caKeyPath
$hasCaCertificate = Test-Path -LiteralPath $caCertificatePath
if ($hasCaKey -ne $hasCaCertificate) {
    throw "La CA è incompleta: devono essere presenti sia la chiave privata CA sia lan-chat-ca.crt. Ripristinare la coppia originale; non crearne una nuova senza ridistribuire il certificato CA."
}

Set-PrivateDirectoryAcl -Path $caPrivateDirectory
Set-PrivateDirectoryAcl -Path $serverPrivateDirectory

if (-not $hasCaKey) {
    Write-Host "Creazione della CA locale. OpenSSL chiederà una passphrase per proteggere la chiave privata CA."
    Invoke-OpenSsl @(
        "genpkey", "-algorithm", "RSA", "-aes-256-cbc",
        "-pkeyopt", "rsa_keygen_bits:4096", "-out", $caKeyPath
    )
    Invoke-OpenSsl @(
        "req", "-x509", "-new", "-key", $caKeyPath,
        "-sha256", "-days", "3650", "-out", $caCertificatePath,
        "-subj", "/CN=Veyon Plus LAN Chat Local CA",
        "-addext", "basicConstraints=critical,CA:TRUE,pathlen:0",
        "-addext", "keyUsage=critical,keyCertSign,cRLSign",
        "-addext", "subjectKeyIdentifier=hash"
    )
}

$hasServerKey = Test-Path -LiteralPath $serverKeyPath
$hasServerCertificate = Test-Path -LiteralPath $serverCertificatePath
if (($hasServerKey -or $hasServerCertificate) -and -not $Force) {
    throw "Esiste già un certificato server o una chiave server. Per rigenerarli mantenendo la stessa CA, ripetere con -Force."
}
if ($Force) {
    Remove-Item -LiteralPath $serverKeyPath, $serverCertificatePath, $csrPath -Force -ErrorAction SilentlyContinue
}

Write-Host "Creazione della chiave e del certificato TLS del server."
Invoke-OpenSsl @(
    "genpkey", "-algorithm", "RSA",
    "-pkeyopt", "rsa_keygen_bits:3072", "-out", $serverKeyPath
)
$commonName = $dnsNames[0]
Invoke-OpenSsl @(
    "req", "-new", "-key", $serverKeyPath, "-out", $csrPath,
    "-subj", "/CN=$commonName"
)

$extensionLines = [System.Collections.Generic.List[string]]::new()
$extensionLines.Add("[server_cert]")
$extensionLines.Add("basicConstraints=critical,CA:FALSE")
$extensionLines.Add("keyUsage=critical,digitalSignature,keyEncipherment")
$extensionLines.Add("extendedKeyUsage=serverAuth")
$extensionLines.Add("subjectKeyIdentifier=hash")
$extensionLines.Add("authorityKeyIdentifier=keyid,issuer")
$extensionLines.Add("subjectAltName=@alt_names")
$extensionLines.Add("")
$extensionLines.Add("[alt_names]")

$index = 1
foreach ($name in $dnsNames) {
    $extensionLines.Add("DNS.$index=$name")
    $index++
}
$index = 1
foreach ($address in $ipAddresses) {
    $extensionLines.Add("IP.$index=$address")
    $index++
}
[System.IO.File]::WriteAllLines($extensionsPath, $extensionLines.ToArray(), [System.Text.Encoding]::ASCII)

Invoke-OpenSsl @(
    "x509", "-req", "-in", $csrPath,
    "-CA", $caCertificatePath, "-CAkey", $caKeyPath, "-CAcreateserial",
    "-out", $serverCertificatePath, "-days", "825", "-sha256",
    "-extfile", $extensionsPath, "-extensions", "server_cert"
)
Invoke-OpenSsl @("verify", "-CAfile", $caCertificatePath, "-purpose", "sslserver", $serverCertificatePath)

foreach ($name in $dnsNames) {
    Invoke-OpenSsl @("x509", "-in", $serverCertificatePath, "-noout", "-checkhost", $name)
}
foreach ($address in $ipAddresses) {
    Invoke-OpenSsl @("x509", "-in", $serverCertificatePath, "-noout", "-checkip", $address)
}

Remove-Item -LiteralPath $csrPath, $extensionsPath -Force -ErrorAction SilentlyContinue

Write-Host ""
Write-Host "Certificati LAN Chat creati e verificati."
Write-Host "CA pubblica da distribuire ai client: $caCertificatePath"
Write-Host "Certificato server: $serverCertificatePath"
Write-Host "Chiave server privata: $serverKeyPath"
Write-Host "Nomi DNS inclusi nel certificato: $($dnsNames -join ', ')"
if ($ipAddresses.Count -gt 0) {
    Write-Host "Indirizzi IPv4 inclusi nel certificato: $($ipAddresses -join ', ')"
}
Write-Host "Copiare sui PC studenti soltanto lan-chat-ca.crt. Non distribuire mai la cartella private."
Write-Host "La chiave privata server è senza passphrase per consentire l'avvio non interattivo; i permessi NTFS della cartella private sono stati limitati."
