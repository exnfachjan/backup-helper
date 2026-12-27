# Echter Restore-Durchlauf in testenv\neu (Test-Build noetig)
$t = Resolve-Path "$PSScriptRoot\..\testenv"
function Get-TestObs { Get-Process obs64 -EA SilentlyContinue | Where-Object { $_.Path -like "$t\*" } }
Get-TestObs | ForEach-Object { $_.CloseMainWindow() | Out-Null }
for ($i = 0; $i -lt 15 -and (Get-TestObs); $i++) { Start-Sleep 1 }
Copy-Item "$t\..\dist\obs-full-backup\*" "$t\neu\plugins\obs-full-backup" -Recurse -Force
$env:OFB_RESTORE = "$t\test.zip"
$p = Start-Process "$t\neu\bin\64bit\obs64.exe" -ArgumentList '--portable', '--multi', '--disable-updater' -WorkingDirectory "$t\neu\bin\64bit" -PassThru
$env:OFB_RESTORE = $null
for ($i = 0; $i -lt 20; $i++) {
    Start-Sleep 1
    if ($p.HasExited) {
        "nach Ende laufend aus testenv:"
        Get-CimInstance Win32_Process | Where-Object { "$($_.ExecutablePath) $($_.CommandLine)" -match 'testenv|obs-studio' } | ForEach-Object { "$($_.ProcessId) $($_.Name) Eltern $($_.ParentProcessId)" }
        break
    }
}
for ($i = 0; $i -lt 12 -and -not (Get-TestObs); $i++) { Start-Sleep 1 }
Start-Sleep 5
Get-Content "$env:TEMP\obs-full-backup-restore.log" -Encoding UTF8
Get-ChildItem "$t\neu\config" | ForEach-Object Name
