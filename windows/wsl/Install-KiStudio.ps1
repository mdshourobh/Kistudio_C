<#
.SYNOPSIS
    Installs KiStudio on Windows 10/11 inside WSL 2 (the other way; the usual one is the
    Windows program, KiStudio-...-setup.exe).

.DESCRIPTION
    KiStudio runs on Windows through WSL 2 (the Windows Subsystem for Linux): the programs
    are the Linux build, and their windows appear on the Windows desktop like any other
    window.  This script gets everything that is needed and is not there yet:

      1. WSL itself (administrator rights and one restart of Windows; run the installer
         again afterwards),
      2. the Ubuntu 26.04 distribution, downloaded from Microsoft, with a Linux user,
      3. KiStudio inside that distribution, with the packages it needs and KiCad's
         libraries, downloaded by Ubuntu's package manager,
      4. a "KiStudio (WSL)" shortcut in the Start menu (and on the Desktop with
         -DesktopShortcut).

    What is already there is used as it is.  Run it from the windows\wsl\ folder of the
    KiStudio package: double-click Install-KiStudio.cmd, or
        powershell -ExecutionPolicy Bypass -File Install-KiStudio.ps1

.PARAMETER Distro
    Name of the WSL distribution to install into.  Default: Ubuntu-26.04.  Another name
    makes a distribution of that name from the Ubuntu 26.04 image, for KiStudio alone.

.PARAMETER Image
    The distribution image to download when -Distro is not there (a name from
    "wsl --list --online").  Default: Ubuntu-26.04, which is what KiStudio is built for.

.PARAMETER LinuxUser
    Name of the Linux user to create in a new distribution.  Asked for when left out.

.PARAMETER LinuxPassword
    That user's password, as a secure string.  Asked for when left out.

.PARAMETER DesktopShortcut
    Also put a KiStudio shortcut on the Desktop.

.PARAMETER NoShortcut
    Do not create or change shortcuts.

.PARAMETER With3DModels
    Also install KiCad's 3D model library (several GB).

.PARAMETER ShortcutsOnly
    Only (re)create the shortcuts; KiStudio is already installed in the distribution.
#>
param(
    [string]$Distro = "Ubuntu-26.04",
    [string]$Image = "Ubuntu-26.04",
    [string]$LinuxUser,
    [securestring]$LinuxPassword,
    [switch]$DesktopShortcut,
    [switch]$NoShortcut,
    [switch]$With3DModels,
    [switch]$ShortcutsOnly
)

$ErrorActionPreference = "Stop"

# wsl.exe prints its own messages in UTF-16 unless asked for UTF-8 (older versions do not
# know the request, so stray NUL characters are removed as well).
$env:WSL_UTF8 = "1"

function Invoke-Wsl {
    # Runs wsl.exe and returns its output lines.  What it writes to the error stream is
    # dropped; Windows PowerShell would stop the script on it.
    param([string[]]$Arguments)
    $previousPreference = $ErrorActionPreference
    $previousEncoding = [Console]::OutputEncoding
    try {
        $ErrorActionPreference = "Continue"
        [Console]::OutputEncoding = [System.Text.Encoding]::UTF8
        $output = & wsl.exe @Arguments 2>$null
    } finally {
        [Console]::OutputEncoding = $previousEncoding
        $ErrorActionPreference = $previousPreference
    }
    return ,@($output | ForEach-Object { "$_" -replace "`0", "" } | Where-Object { $_.Trim() })
}

function Invoke-WslShown {
    # Runs wsl.exe with its output on the screen and returns its exit code.
    param([string[]]$Arguments)
    $previousPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "Continue"
        & wsl.exe @Arguments 2>&1 | ForEach-Object { Write-Host ("    " + ("$_" -replace "`0", "")) }
        return $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previousPreference
    }
}

function ConvertTo-LinuxQuoted {
    # A word for the Linux shell that it takes exactly as it is.
    param([string]$Text)
    return "'" + ($Text -replace "'", "'\''") + "'"
}

function ConvertTo-PlainText {
    param([securestring]$Secret)
    $pointer = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($Secret)
    try {
        return [Runtime.InteropServices.Marshal]::PtrToStringBSTR($pointer)
    } finally {
        [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($pointer)
    }
}

function Invoke-LinuxScript {
    # Runs shell commands in the distribution as its administrator and returns the exit
    # code.  PowerShell ends lines the Windows way; the carriage returns are taken off.
    param([string]$Script)
    $previousEncoding = $OutputEncoding
    try {
        $OutputEncoding = New-Object System.Text.UTF8Encoding $false
        $Script | & wsl.exe -d $Distro -u root -- sh -c "tr -d '\r' | sh -s" | Out-Host
        return $LASTEXITCODE
    } finally {
        $OutputEncoding = $previousEncoding
    }
}

function Get-Distributions {
    return @(Invoke-Wsl @("--list", "--quiet") | ForEach-Object { $_.Trim() })
}

function Test-WslInstalled {
    # Windows 11 has a wsl.exe that only offers to install WSL; "--version" is answered by
    # the real one alone.
    if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) { return $false }
    $previousPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "Continue"
        & wsl.exe --version 2>$null | Out-Null
        return ($LASTEXITCODE -eq 0)
    } finally {
        $ErrorActionPreference = $previousPreference
    }
}

function New-LinuxUser {
    # A new distribution has only "root".  Programs are not meant to run as root, so a
    # user is made, as Ubuntu's own first start does, and becomes the distribution's.
    param([string]$Name, [securestring]$Password)

    $pattern = "^[a-z_][a-z0-9_-]{0,31}$"
    $suggestion = ($env:USERNAME.ToLower() -replace "[^a-z0-9_-]", "")
    if ($suggestion -notmatch "^[a-z_]") { $suggestion = "user" }

    while (-not $Name) {
        $answer = Read-Host "Linux user name [$suggestion]"
        if (-not $answer) { $answer = $suggestion }

        if ($answer -cmatch $pattern) {
            $Name = $answer
        } else {
            Write-Host "Use small letters, digits, - and _, starting with a letter." -ForegroundColor Yellow
        }
    }

    if ($Name -cnotmatch $pattern) { throw "Not a Linux user name: $Name" }

    while (-not $Password) {
        $first = Read-Host "Password for $Name (Linux asks for it when you install software there)" -AsSecureString
        $second = Read-Host "The same password again" -AsSecureString
        $firstText = ConvertTo-PlainText $first

        if ($firstText -and $firstText -ceq (ConvertTo-PlainText $second)) {
            $Password = $first
        } else {
            Write-Host "The two do not match, or are empty." -ForegroundColor Yellow
        }
    }

    # The commands go to the Linux shell through its input: what is written after
    # "wsl.exe --" passes through another shell first, which would take the "$" away.
    $commands = @'
set -e
id -u NAME >/dev/null 2>&1 || useradd --create-home --shell /bin/bash NAME

# The groups Ubuntu gives its first user (those that exist here).
for group in adm cdrom sudo dip plugdev video audio; do
    if getent group "$group" >/dev/null; then usermod -aG "$group" NAME; fi
done

# The user the distribution starts with (read when the distribution starts).
if grep -q '^\[user\]' /etc/wsl.conf 2>/dev/null; then
    sed -i '/^default *=/d' /etc/wsl.conf
    sed -i '/^\[user\]/a default=NAME' /etc/wsl.conf
else
    printf '\n[user]\ndefault=NAME\n' >> /etc/wsl.conf
fi
'@
    if ((Invoke-LinuxScript ($commands -creplace "NAME", $Name)) -ne 0) {
        throw "Could not create the Linux user $Name."
    }

    # The password goes the same way, not through a command line.
    $previousEncoding = $OutputEncoding
    try {
        $OutputEncoding = New-Object System.Text.UTF8Encoding $false
        "${Name}:$(ConvertTo-PlainText $Password)" | & wsl.exe -d $Distro -u root -- sh -c "tr -d '\r' | chpasswd"
        if ($LASTEXITCODE -ne 0) { throw "Could not set the password of $Name." }
    } finally {
        $OutputEncoding = $previousEncoding
    }

    & wsl.exe --terminate $Distro | Out-Null
    $now = "$(Invoke-Wsl @('-d', $Distro, '--', 'id', '-un') | Select-Object -Last 1)".Trim()
    if ($now -ne $Name) { throw "The distribution still starts as '$now', not as $Name." }
    Write-Host "Linux user: $Name"
}

Write-Host "KiStudio installer for Windows (through WSL 2)" -ForegroundColor Cyan

# --- WSL ---------------------------------------------------------------------------------
if (-not (Test-WslInstalled)) {
    Write-Host ""
    Write-Host "WSL (the Windows Subsystem for Linux) is not installed on this PC." -ForegroundColor Yellow
    Write-Host "Installing it needs administrator rights; Windows will ask for them now."

    try {
        $process = Start-Process -FilePath "wsl.exe" -ArgumentList "--install", "--no-distribution" `
                                 -Verb RunAs -Wait -PassThru
        $installed = ($process.ExitCode -eq 0)
    } catch {
        $installed = $false
    }

    if (-not $installed) {
        Write-Host ""
        Write-Host "WSL was not installed.  To do it by hand, open PowerShell as Administrator and run:"
        Write-Host "    wsl --install --no-distribution"
        Write-Host "Then restart Windows and run this installer again."
        exit 1
    }

    Write-Host ""
    Write-Host "WSL is installed.  Restart Windows now, then run this installer again:" -ForegroundColor Green
    Write-Host "it continues with Ubuntu and KiStudio."
    exit 3010
}

if (-not ((Invoke-Wsl @("--version")) -match "WSLg")) {
    Write-Host ""
    Write-Host "This WSL has no WSLg, which shows Linux windows on the Windows desktop." -ForegroundColor Yellow
    Write-Host "Update it (this closes running Linux programs):  wsl --update"
    Write-Host "and run this installer again."
    exit 1
}

# --- the distribution --------------------------------------------------------------------
if ((Get-Distributions) -notcontains $Distro) {
    if ($ShortcutsOnly) {
        Write-Host "The WSL distribution '$Distro' is not installed." -ForegroundColor Red
        exit 1
    }

    Write-Host ""
    Write-Host "Downloading and installing $Image as '$Distro' (from Microsoft, about 0.5 GB)..." -ForegroundColor Cyan
    $arguments = @("--install", "-d", $Image, "--no-launch")
    if ($Distro -ne $Image) { $arguments += @("--name", $Distro) }
    $code = Invoke-WslShown $arguments

    if ((Get-Distributions) -notcontains $Distro) {
        Write-Host ""
        Write-Host "The distribution could not be installed (exit code $code)." -ForegroundColor Red
        Write-Host "Check the Internet connection, and that virtualization is switched on in the PC's"
        Write-Host "firmware.  An older WSL may need:  wsl --update   By hand:"
        Write-Host "    wsl --install -d $Image"
        Write-Host "Create your Linux user when Ubuntu opens, type 'exit', and run this installer again."
        exit 1
    }
}

if (-not $ShortcutsOnly) {
    # A distribution that still starts as root and has no user of its own gets one.
    $startsAs = "$(Invoke-Wsl @('-d', $Distro, '--', 'id', '-un') | Select-Object -Last 1)".Trim()

    if (-not $startsAs) {
        Write-Host "The distribution '$Distro' does not start.  Try:  wsl -d $Distro" -ForegroundColor Red
        exit 1
    }

    if ($startsAs -eq "root") {
        # Ubuntu's first user has the number 1000.
        $existing = "$(Invoke-Wsl @('-d', $Distro, '-u', 'root', '--', 'getent', 'passwd', '1000') | Select-Object -Last 1)".Trim()

        if (-not $existing) {
            Write-Host ""
            Write-Host "The distribution has no user yet; creating one." -ForegroundColor Cyan
            New-LinuxUser -Name $LinuxUser -Password $LinuxPassword
        }
    }
}

# --- KiStudio inside the distribution ----------------------------------------------------
if (-not $ShortcutsOnly) {
    # The package's linux\ folder: next to windows\, which this script is in or under.
    $installer = $null

    for ($folder = $PSScriptRoot; $folder; $folder = Split-Path -Parent $folder) {
        $candidate = Join-Path (Join-Path $folder "linux") "install-kistudio.sh"
        if (Test-Path $candidate) { $installer = $candidate; break }
    }

    if (-not $installer) {
        Write-Host "Cannot find linux\install-kistudio.sh" -ForegroundColor Red
        Write-Host "Keep the package's folders together (linux\ next to windows\)."
        exit 1
    }

    # The package is read where it is, through the distribution's view of the Windows disk.
    $installerInWsl = Invoke-Wsl @("-d", $Distro, "--", "wslpath", "-a", (ConvertTo-LinuxQuoted $installer))

    if (-not $installerInWsl) {
        Write-Host "Could not find the package from inside $Distro." -ForegroundColor Red
        Write-Host "Is the folder on a local disk (C:, D: ...)?  Network folders are not visible there."
        exit 1
    }

    $installerInWsl = $installerInWsl[-1].Trim()
    $options = @()
    if ($With3DModels) { $options += "--with-3d-models" }

    Write-Host ""
    Write-Host "Installing KiStudio in $Distro; Ubuntu downloads the packages it needs." -ForegroundColor Cyan
    # As the distribution's administrator, which WSL allows from Windows without asking
    # for the Linux password.
    & wsl.exe -d $Distro -u root -- bash (ConvertTo-LinuxQuoted $installerInWsl) @options

    if ($LASTEXITCODE -ne 0) {
        Write-Host "The installation inside $Distro did not finish (exit code $LASTEXITCODE)." -ForegroundColor Red
        exit 1
    }
}

# --- shortcuts ---------------------------------------------------------------------------
if (-not $NoShortcut) {
    # wslg.exe starts a Linux program without a console window.
    $launcher = @("$env:ProgramFiles\WSL\wslg.exe", "$env:WINDIR\System32\wslg.exe") |
                Where-Object { Test-Path $_ } | Select-Object -First 1

    if (-not $launcher) { $launcher = "$env:WINDIR\System32\wsl.exe" }
    $arguments = "-d $Distro --cd `"~`" -- /opt/kistudio/bin/kistudio"

    $dataFolder = Join-Path $env:LOCALAPPDATA "KiStudio"
    New-Item -ItemType Directory -Force -Path $dataFolder | Out-Null
    $icon = Join-Path $dataFolder "kistudio.ico"
    Copy-Item -Force (Join-Path $PSScriptRoot "kistudio.ico") $icon

    $shell = New-Object -ComObject WScript.Shell
    $places = @(Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs")
    if ($DesktopShortcut) { $places += [Environment]::GetFolderPath("Desktop") }

    # Its own name, so that it stands next to the shortcut of the Windows program.
    $shortcutName = "KiStudio (WSL).lnk"

    foreach ($place in $places) {
        # An earlier version of this installer called its shortcut "KiStudio".
        $earlier = Join-Path $place "KiStudio.lnk"
        if ((Test-Path $earlier) -and ($shell.CreateShortcut($earlier).TargetPath -match "wslg?\.exe$")) {
            Remove-Item -Force $earlier
        }

        $shortcut = $shell.CreateShortcut((Join-Path $place $shortcutName))
        $shortcut.TargetPath = $launcher
        $shortcut.Arguments = $arguments
        $shortcut.IconLocation = "$icon,0"
        $shortcut.Description = "KiStudio in WSL - schematic and PCB design (KiCad engine)"
        $shortcut.WorkingDirectory = $env:USERPROFILE
        $shortcut.Save()
        Write-Host "Shortcut: $(Join-Path $place $shortcutName)"
    }
}

$version = Invoke-Wsl @("-d", $Distro, "--", "/opt/kistudio/bin/kistudio", "--version") | Select-Object -Last 1
Write-Host ""
Write-Host "Installed: $version" -ForegroundColor Green
if (-not $NoShortcut) { Write-Host "Start it from the Start menu: KiStudio (WSL)." }
