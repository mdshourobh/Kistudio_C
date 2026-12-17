@echo off
rem Starts the KiStudio installer for Windows.  Extra arguments are passed on, for example
rem     Install-KiStudio.cmd -DesktopShortcut
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-KiStudio.ps1" %*
echo.
pause
