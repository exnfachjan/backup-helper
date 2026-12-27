@echo off
rem Installs Backup Helper for the normal (not portable) OBS installation
setlocal
set "TARGET=%ProgramData%\obs-studio\plugins\obs-full-backup"
tasklist /fi "imagename eq obs64.exe" | find /i "obs64.exe" >nul && (echo Please close OBS first. & pause & exit /b 1)
robocopy "%~dp0obs-full-backup" "%TARGET%" /E /NFL /NDL /NJH /NJS >nul
if errorlevel 8 (echo Copying failed. Run this script as administrator. & pause & exit /b 1)
echo Installed: %TARGET%
echo In OBS: Tools - Backup and Restore
pause
