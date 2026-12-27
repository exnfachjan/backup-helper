# Erzeugt die Import-Bibliotheken aus den Exportlisten in tools\importlibs.
# Mit -FromObs <OBS-Ordner> werden die Listen vorher aus den DLLs einer OBS-Version neu geschrieben.
param([string]$FromObs)
$ErrorActionPreference = 'Stop'
$out = [IO.Path]::GetFullPath("$PSScriptRoot\..\.deps\importlibs")
New-Item -ItemType Directory -Force $out | Out-Null
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -version '[17,18)' -property installationPath
$bin = Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64" | Select-Object -Last 1 -ExpandProperty FullName
foreach ($n in 'obs', 'obs-frontend-api') {
    $def = "$PSScriptRoot\importlibs\$n.def"
    if ($FromObs) {
        $syms = & "$bin\dumpbin.exe" /nologo /exports "$FromObs\bin\64bit\$n.dll" |
            ForEach-Object { if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+[0-9A-F]{8}\s+(\S+)') { $matches[1] } }
        if (-not $syms) { throw "Keine Exporte in $n.dll gefunden" }
        @("LIBRARY $n", 'EXPORTS') + $syms | Set-Content $def -Encoding ascii
    }
    & "$bin\lib.exe" /nologo /machine:x64 "/def:$def" "/out:$out\$n.lib" | Out-Null
    if ($LASTEXITCODE) { throw "lib.exe: $n" }
}
