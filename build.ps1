# Laedt fehlende Abhaengigkeiten, baut das Plugin nach dist\obs-full-backup und fuehrt die Kerntests aus.
#   -Package   erstellt zusaetzlich die ZIP fuer die Veroeffentlichung
#   -TestHook  Steuerung ueber Umgebungsvariablen (nur fuer Tests)
param([switch]$TestHook, [switch]$Package)
$ErrorActionPreference = 'Stop'
if ($TestHook -and $Package) { throw 'Test-Builds werden nicht verpackt.' }
& "$PSScriptRoot\tools\get-deps.ps1"
if (-not (Test-Path "$PSScriptRoot\.deps\importlibs\obs-frontend-api.lib")) { & "$PSScriptRoot\tools\make-importlibs.ps1" }

$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -version '[17,18)' -property installationPath
$cmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if (-not (Test-Path $cmake)) { $cmake = (Get-Command cmake).Source }
$hook = if ($TestHook) { 'ON' } else { 'OFF' }
& $cmake -S $PSScriptRoot -B "$PSScriptRoot\build" -G 'Visual Studio 17 2022' -A x64 "-DENABLE_TEST_HOOK=$hook"
if ($LASTEXITCODE) { exit 1 }
& $cmake --build "$PSScriptRoot\build" --config Release --parallel
if ($LASTEXITCODE) { exit 1 }

$path = $env:PATH
$env:PATH = "$PSScriptRoot\.deps\qt\bin;$path"
& "$PSScriptRoot\build\Release\core-test.exe"
$failed = $LASTEXITCODE
$env:PATH = $path
if ($failed) { exit 1 }

if ($Package) {
    $version = (Get-Content "$PSScriptRoot\dist\obs-full-backup\data\manifest.json" -Raw | ConvertFrom-Json).version
    $zip = "$PSScriptRoot\dist\Backup-Helper-$version-windows-x64.zip"
    Compress-Archive -Force -DestinationPath $zip -Path "$PSScriptRoot\dist\obs-full-backup",
        "$PSScriptRoot\tools\install.cmd", "$PSScriptRoot\LICENSE", "$PSScriptRoot\THIRD-PARTY.txt"
    "Paket: $zip"
}
