# Laedt die Abhaengigkeiten nach .deps und prueft ihre Pruefsummen. Vorhandenes wird uebersprungen.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$deps = [IO.Path]::GetFullPath("$PSScriptRoot\..\.deps")
$list = @(
    @{ dir = 'miniz'; test = 'miniz.c'
       url = 'https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip'
       sha = 'f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a' }
    @{ dir = 'obs'; test = 'obs-studio-33.0.3\libobs\obs-module.h'
       # nur die Header; das ganze Archiv enthaelt Verknuepfungen, die Windows ohne Sonderrechte nicht anlegt
       only = 'obs-studio-33.0.3/libobs', 'obs-studio-33.0.3/frontend/api'
       url = 'https://github.com/obsproject/obs-studio/archive/refs/tags/33.0.3.zip'
       sha = '85a9d6d3dcdb6c972a445e8f0b3c03e1db9d914e9666c3a94bf0a15df4cadce7' }
    @{ dir = 'qt'; test = 'lib\cmake\Qt6\Qt6Config.cmake'
       url = 'https://github.com/obsproject/obs-deps/releases/download/2026-10-23/windows-deps-qt6-2026-10-23-x64.zip'
       sha = '78cd7a138464bb6edcdd3b85fcd63a5a7c69e369629963f3bc395bab74fb3f47' }
)
New-Item -ItemType Directory -Force $deps | Out-Null
foreach ($d in $list) {
    $dir = "$deps\$($d.dir)"
    if (Test-Path "$dir\$($d.test)") { "$($d.dir): vorhanden"; continue }
    $zip = "$deps\$($d.dir).zip"
    "$($d.dir): lade $($d.url)"
    Invoke-WebRequest $d.url -OutFile $zip -UseBasicParsing
    if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $d.sha) { Remove-Item $zip; throw "Falsche Pruefsumme: $($d.url)" }
    New-Item -ItemType Directory -Force $dir | Out-Null
    # tar gehoert zu Windows und ist viel schneller als Expand-Archive
    & "$env:SystemRoot\System32\tar.exe" -xf $zip -C $dir @($d.only | Where-Object { $_ })
    if ($LASTEXITCODE) { throw "Entpacken fehlgeschlagen: $zip" }
    Remove-Item $zip
}
