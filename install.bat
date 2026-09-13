@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0support.ps1" -Mode Install %*
echo.
echo If access was denied, right-click install.bat and Run as administrator.
pause
