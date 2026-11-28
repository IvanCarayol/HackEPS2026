[CmdletBinding()]
param(
    [string]$Tunnel,
    [ValidateRange(1, 99)]
    [int]$ClockNumber = 2,
    [string]$WifiSsid,
    [switch]$RunBackend
)

$ErrorActionPreference = 'Stop'

function Read-Secret([string]$Prompt) {
    $secure = Read-Host -Prompt $Prompt -AsSecureString
    try {
        return [Net.NetworkCredential]::new('', $secure).Password
    } finally {
        $secure.Dispose()
    }
}

function ConvertTo-CppString([string]$Value) {
    if ($Value -match '[\x00-\x1f\x7f]') {
        throw 'El valor contiene caracteres de control.'
    }
    return '"' + $Value.Replace('\', '\\').Replace('"', '\"') + '"'
}

function Get-RootPem([Uri]$Address) {
    $tcp = [Net.Sockets.TcpClient]::new($Address.Host, $Address.Port)
    try {
        $tls = [Net.Security.SslStream]::new($tcp.GetStream())
        try {
            $tls.AuthenticateAsClient($Address.Host)
            $leaf = [Security.Cryptography.X509Certificates.X509Certificate2]::new($tls.RemoteCertificate)
            $chain = [Security.Cryptography.X509Certificates.X509Chain]::new()
            try {
                if (!$chain.Build($leaf)) {
                    throw 'Windows no pudo verificar la cadena TLS del túnel.'
                }
                $root = $chain.ChainElements[$chain.ChainElements.Count - 1].Certificate
                return [Convert]::ToBase64String($root.RawData, 'InsertLineBreaks')
            } finally {
                $chain.Dispose()
                $leaf.Dispose()
            }
        } finally {
            $tls.Dispose()
        }
    } finally {
        $tcp.Dispose()
    }
}

if (!$Tunnel) { $Tunnel = Read-Host 'URL HTTPS de ngrok' }
$address = [Uri]::new($Tunnel.Trim(), [UriKind]::Absolute)
if (
    $address.Scheme -ne 'https' -or $address.UserInfo -or $address.Query -or
    $address.Fragment -or $address.AbsolutePath.TrimEnd('/') -notin @('', '/agent')
) {
    throw 'Usa la URL raíz HTTPS de ngrok, opcionalmente terminada en /agent.'
}
$publicUrl = $address.GetLeftPart([UriPartial]::Authority)
if (!$WifiSsid) { $WifiSsid = "HackEPS$ClockNumber" }

$header = Join-Path $PSScriptRoot 'watch_memory_config.h'
if (Test-Path -LiteralPath $header) {
    $overwrite = Read-Host 'Ya existe watch_memory_config.h. Escribe SI para reemplazarlo'
    if ($overwrite -cne 'SI') { return }
}

$wifiPassword = Read-Secret 'Contraseña de la zona Wi-Fi'
$memoryToken = Read-Secret 'Token de memoria del backend'
if (!$wifiPassword -or $memoryToken -notmatch '^[A-Za-z0-9._~-]{32,128}$') {
    throw 'Indica la contraseña Wi-Fi y un token de memoria válido (32 a 128 caracteres).'
}
$rootPem = Get-RootPem $address
$deviceID = ConvertTo-CppString "raton$ClockNumber"
$ssid = ConvertTo-CppString $WifiSsid
$password = ConvertTo-CppString $wifiPassword
$url = ConvertTo-CppString $publicUrl
$token = ConvertTo-CppString $memoryToken

$content = @"
#pragma once

#define WATCH_DEVICE_ID $deviceID
#define WATCH_WIFI_SSID $ssid
#define WATCH_WIFI_PASS $password

static const char* const WATCH_MEMORY_URL = $url;
static const char* const WATCH_MEMORY_TOKEN = $token;
static const char* const WATCH_MEMORY_CA = R"PEM(
-----BEGIN CERTIFICATE-----
$rootPem
-----END CERTIFICATE-----
)PEM";
"@
[IO.File]::WriteAllText($header, $content + [Environment]::NewLine, [Text.UTF8Encoding]::new($false))
Write-Host "Configuración local creada para raton$ClockNumber."

if ($RunBackend) {
    $env:BRAIN_TOKEN = Read-Secret 'Token de Brain'
    if (!$env:BRAIN_TOKEN) { throw 'El backend requiere el token de Brain.' }
    $env:WATCH_MEMORY_TOKEN = $memoryToken
    $env:PUBLIC_ENDPOINT_URL = "$publicUrl/agent"
    $env:DEVICE_ID = "raton$ClockNumber"
    Push-Location (Split-Path -Parent $PSScriptRoot)
    try {
        python app.py
    } finally {
        Pop-Location
        Remove-Item Env:BRAIN_TOKEN,Env:WATCH_MEMORY_TOKEN,Env:PUBLIC_ENDPOINT_URL,Env:DEVICE_ID
    }
}
