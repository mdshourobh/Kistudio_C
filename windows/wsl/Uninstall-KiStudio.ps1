<#
.SYNOPSIS
    For KiStudio installed inside WSL (Install-KiStudio.cmd in this folder; the Windows
    program is removed in Windows' Settings > Apps).
    Removes KiStudio's Windows shortcuts and, with -RemoveFromWsl, KiStudio itself from the
    WSL distribution.  Settings and projects are left alone.
#>
param(
    [string]$Distro = "Ubuntu-26.04",
    [switch]$RemoveFromWsl
)

$places = @(
    (Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"),
    [Environment]::GetFolderPath("Desktop")
)

$shell = New-Object -ComObject WScript.Shell

foreach ($place in $places) {
    $shortcut = Join-Path $place "KiStudio (WSL).lnk"
    if (Test-Path $shortcut) { Remove-Item -Force $shortcut; Write-Host "Removed $shortcut" }

    # An earlier version called its shortcut "KiStudio"; the Windows program's has that name.
    $earlier = Join-Path $place "KiStudio.lnk"
    if ((Test-Path $earlier) -and ($shell.CreateShortcut($earlier).TargetPath -match "wslg?\.exe$")) {
        Remove-Item -Force $earlier; Write-Host "Removed $earlier"
    }
}

$dataFolder = Join-Path $env:LOCALAPPDATA "KiStudio"
if (Test-Path $dataFolder) { Remove-Item -Recurse -Force $dataFolder }

if ($RemoveFromWsl) {
    # The package's linux\ folder: next to windows\, which this script is in or under.
    $uninstaller = $null
    for ($folder = $PSScriptRoot; $folder; $folder = Split-Path -Parent $folder) {
        $candidate = Join-Path (Join-Path $folder "linux") "uninstall-kistudio.sh"
        if (Test-Path $candidate) { $uninstaller = $candidate; break }
    }
    if (-not $uninstaller) { Write-Host "Cannot find linux\uninstall-kistudio.sh"; exit 1 }
    $quoted = "'" + ($uninstaller -replace "'", "'\''") + "'"
    $inWsl = (& wsl.exe -d $Distro -- wslpath -a $quoted | Select-Object -Last 1).Trim()
    # As the distribution's administrator, so that Linux does not ask for a password.
    & wsl.exe -d $Distro -u root -- bash ("'" + $inWsl + "'")
}
