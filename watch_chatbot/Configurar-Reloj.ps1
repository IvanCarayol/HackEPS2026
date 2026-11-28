[CmdletBinding()]
param(
    [ValidateRange(1, 99)]
    [int]$ClockNumber = 2,
    [string]$WifiSsid
)

$ErrorActionPreference = 'Stop'

function ConvertTo-CppString([string]$Value) {
    if ($Value -match '[\x00-\x1f\x7f]') {
        throw 'El valor contiene caracteres de control.'
    }
    return '"' + $Value.Replace('\', '\\').Replace('"', '\"') + '"'
}

if (!$WifiSsid) { $WifiSsid = "HackEPS$ClockNumber" }

$header = Join-Path $PSScriptRoot 'watch_device_config.h'
if (Test-Path -LiteralPath $header) {
    $overwrite = Read-Host 'Ya existe watch_device_config.h. Escribe SI para reemplazarlo'
    if ($overwrite -cne 'SI') { return }
}

$secure = Read-Host 'Contraseña de la zona Wi-Fi' -AsSecureString
try {
    $wifiPassword = [Net.NetworkCredential]::new('', $secure).Password
} finally {
    $secure.Dispose()
}
if (!$wifiPassword) { throw 'Indica la contraseña Wi-Fi.' }

$deviceID = ConvertTo-CppString "raton$ClockNumber"
$ssid = ConvertTo-CppString $WifiSsid
$password = ConvertTo-CppString $wifiPassword
$content = @"
#pragma once

#define WATCH_DEVICE_ID $deviceID
#define WATCH_WIFI_SSID $ssid
#define WATCH_WIFI_PASS $password
"@
[IO.File]::WriteAllText($header, $content + [Environment]::NewLine, [Text.UTF8Encoding]::new($false))
Write-Host "Configuración local creada para raton$ClockNumber."
