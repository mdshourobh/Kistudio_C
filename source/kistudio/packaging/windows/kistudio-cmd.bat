@REM KiStudio Command Prompt: KiCad's commands and KiStudio's Python in this window.
@REM
@REM After KiCad's kicad-cmd.bat (Copyright (c) 2021 Mark Roszko, KiCad Developer Team).
@REM
@REM This program is free software; you can redistribute it and/or modify it under the
@REM terms of the GNU General Public License as published by the Free Software Foundation;
@REM either version 3 of the License, or (at your option) any later version.

@echo off

@REM This file is in bin\, next to the programs.
set "_BIN_DIR=%~dp0"
set KICAD_VERSION=

@REM The series (10.0) names the user's folders.
for /f "USEBACKQ" %%a in (`powershell -NoProfile -NoLogo "&{(Get-Item '%_BIN_DIR%kicad.exe').VersionInfo | %% {write-host ('{0}.{1}' -f $_.ProductMajorPart,$_.ProductMinorPart)}}"`) do (
    set KICAD_VERSION=%%a
)

echo ************************************************
echo * KiStudio Command Prompt (KiCad %KICAD_VERSION%)
echo ************************************************

@REM The Documents folder, which may have been moved (OneDrive).
for /f "skip=2 tokens=2,*" %%A IN ('reg.exe query "HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders" /v "Personal"') do (
    call set "_USER_DOCUMENTS_PATH=%%B"
)

@REM Where "pip install" puts the commands of the packages it adds for this user.
set _PYTHON_USER_SCRIPTS_DIR=
for /D %%A in ("%_USER_DOCUMENTS_PATH%\KiCad\%KICAD_VERSION%\3rdparty\Python3*") do (set "_PYTHON_USER_SCRIPTS_DIR=%%~A\Scripts")

set "PATH=%_BIN_DIR%;%_PYTHON_USER_SCRIPTS_DIR%;%_BIN_DIR%Scripts;%PATH%"
set "PYTHONHOME=%_BIN_DIR%"
set PYTHONUTF8=1

echo kicad-cli, python and pip are KiStudio's in this window.

if defined KIPRJMOD (cd /d "%KIPRJMOD%") else (if exist "%_USER_DOCUMENTS_PATH%\KiCad\%KICAD_VERSION%" cd /d "%_USER_DOCUMENTS_PATH%\KiCad\%KICAD_VERSION%")

set _BIN_DIR=
set _USER_DOCUMENTS_PATH=
set _PYTHON_USER_SCRIPTS_DIR=

exit /B 0
