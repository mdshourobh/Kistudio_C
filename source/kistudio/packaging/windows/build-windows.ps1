<#
.SYNOPSIS
    Builds KiStudio for Windows from source and makes its installer.

.DESCRIPTION
    Everything that is needed and is not there is downloaded:

      - Visual Studio Build Tools 2022 with the C++ tools (winget), unless a Visual Studio
        with them is installed,
      - Git, SWIG and Inno Setup (winget),
      - vcpkg (git), which downloads and builds KiCad's dependencies: wxWidgets, Python,
        OpenCASCADE, ngspice and about a hundred others,
      - KiCad's sources at the release tag, to which the KiStudio patch is applied,
      - KiCad's symbol, footprint and template libraries at the same tag (git),
      - the Python packages KiCad's Windows package has, and kicad-python (pip).

    The installer downloads KiCad's 3D models itself (690 MB), when they are chosen.

    The first run takes two to three hours on an eight-core PC, most of it for the
    dependencies, and about 40 GB of disk space.  Later runs reuse what is built.

    Windows' Smart App Control has to be off: it does not let programs run that were
    built on the PC itself, and a build runs many of them.

.PARAMETER Work
    Where to download and build.  A short path: some of the dependencies do not build
    under a long one.  Default: C:\kistudio-build

.PARAMETER Patch
    The KiStudio patch.  Default: kistudio-kicad-<version>.patch next to this script.

.PARAMETER Source
    A KiCad source tree that already has the patch applied, instead of downloading one.

.PARAMETER NoInstaller
    Stop after the program is built and complete in <Work>\install.

.PARAMETER NoTools
    Do not install missing tools with winget; fail when one is missing.

.PARAMETER SignPfx
    A code-signing certificate with its private key (.pfx), with which every program and
    library of KiStudio and the installer are signed (signtool of the Windows SDK, SHA-256,
    timestamped).  Also taken from the environment variable KISTUDIO_SIGN_PFX.  Without a
    certificate nothing is signed, and Windows SmartScreen warns about an unknown
    publisher on a PC that has not seen the installer before.  A self-signed certificate
    does not stop that warning: only one from a certificate authority does (an OV or EV
    code-signing certificate, Azure Trusted Signing, or SignPath's free signing of open
    source projects).

.PARAMETER SignPassword
    The password of the .pfx file.  Also KISTUDIO_SIGN_PASSWORD.  (The signing command,
    password included, is written to <Work>\sign.cmd for Inno Setup; keep <Work> without
    spaces and private.)

.PARAMETER SignCommand
    Instead of a .pfx: a command that signs one file, with $f where the file's path goes,
    for a certificate that is not a file (Azure Trusted Signing, a hardware token, SignPath).
    Example: signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /sha1 <thumbprint> $f
    Also KISTUDIO_SIGN_COMMAND.

.PARAMETER TimestampUrl
    The RFC 3161 timestamp server used with -SignPfx.  Default: http://timestamp.digicert.com
    (also KISTUDIO_SIGN_TIMESTAMP).
#>
param(
    [string]$Work = "C:\kistudio-build",
    [string]$Patch,
    [string]$Source,
    [switch]$NoInstaller,
    [switch]$NoTools,
    [string]$SignPfx = $env:KISTUDIO_SIGN_PFX,
    [string]$SignPassword = $env:KISTUDIO_SIGN_PASSWORD,
    [string]$SignCommand = $env:KISTUDIO_SIGN_COMMAND,
    [string]$TimestampUrl = $env:KISTUDIO_SIGN_TIMESTAMP
)

$ErrorActionPreference = "Stop"
$kicadVersion = "10.0.8"
$triplet = "x64-windows-release"

function Step { param([string]$Text) Write-Host ""; Write-Host "== $Text" -ForegroundColor Cyan }

function Find-Program {
    # A program on the PATH, or where winget and the usual installers put it.
    param([string]$Name, [string[]]$Places = @())
    $found = Get-Command $Name -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($found) { return $found.Source }
    foreach ($place in $Places) {
        $match = Get-ChildItem $place -Recurse -Filter $Name -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($match) { return $match.FullName }
    }
    return $null
}

function Install-Tool {
    param([string]$Id, [string[]]$Options = @())
    if ($NoTools) { throw "$Id is missing (and -NoTools was given)." }
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        throw "$Id is missing and winget is not available to install it."
    }
    Write-Host "Installing $Id with winget..."
    & winget install --id $Id -e --source winget --accept-package-agreements --accept-source-agreements --disable-interactivity @Options
}

function Invoke-InBuildEnvironment {
    # Runs a command line with the compiler's environment (vcvars64).
    param([string]$CommandLine, [string]$Log)
    cmd /c "call `"$vcvars`" >nul && $CommandLine > `"$Log`" 2>&1"
    if ($LASTEXITCODE -ne 0) {
        Get-Content $Log -Tail 30
        throw "Failed (exit code $LASTEXITCODE); the whole output is in $Log"
    }
}

# --- code signing ------------------------------------------------------------------------------
# The command that signs one file, with $f for the file, or nothing when there is no
# certificate.  Inno Setup takes the same command for the installer.
if (-not $TimestampUrl) { $TimestampUrl = "http://timestamp.digicert.com" }
$signCommandLine = $null

if ($SignCommand) {
    if ($SignCommand -notmatch '\$f') { throw "-SignCommand needs `$f where the file to sign goes." }
    $signCommandLine = $SignCommand
} elseif ($SignPfx) {
    if (-not (Test-Path $SignPfx)) { throw "The certificate $SignPfx is not found." }
    $signtoolPlaces = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | ForEach-Object { Join-Path $_.FullName "x64" }
    $signtool = Find-Program "signtool.exe" $signtoolPlaces
    if (-not $signtool) { throw "signtool.exe (Windows SDK) is not found; install the Windows 10/11 SDK with the Build Tools, or give -SignCommand." }
    $pfx = (Resolve-Path $SignPfx).Path
    $signCommandLine = "`"$signtool`" sign /fd SHA256 /tr `"$TimestampUrl`" /td SHA256 /d `"KiStudio`" /f `"$pfx`""
    if ($SignPassword) { $signCommandLine += " /p `"$SignPassword`"" }
    $signCommandLine += " `$f"
}

# Inno Setup is given the same command through a small batch file (Work\sign.cmd), which
# keeps the quoting simple on its command line.
$signBatch = $null
if ($signCommandLine) {
    New-Item -ItemType Directory -Force -Path $Work | Out-Null
    $signBatch = "$Work\sign.cmd"
    @("@echo off", $signCommandLine.Replace('$f', '%1')) | Set-Content -Path $signBatch -Encoding ASCII
}

function Sign-Files {
    # Signs files with the command above, a few at a time; nothing without a certificate.
    param([string[]]$Files)
    if (-not $signCommandLine -or -not $Files) { return }
    $toSign = @($Files | Where-Object { (Get-AuthenticodeSignature $_).Status -ne "Valid" })
    Write-Host ("Signing {0} files ({1} already signed)" -f $toSign.Count, ($Files.Count - $toSign.Count))
    foreach ($file in $toSign) {
        $command = $signCommandLine.Replace('$f', "`"$file`"")
        cmd /c "$command >nul 2>&1"
        if ($LASTEXITCODE -ne 0) {
            cmd /c "$command"
            throw "Signing failed for $file (exit code $LASTEXITCODE)."
        }
    }
}

# --- Smart App Control ---------------------------------------------------------------------
$sac = (Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy" -ErrorAction SilentlyContinue).VerifiedAndReputablePolicyState
if ($sac -eq 1) {
    throw "Smart App Control is on.  It blocks programs that are built on this PC, which a build needs to run.  Turn it off (Windows Security > App & browser control), or build on another PC."
}

# --- tools ---------------------------------------------------------------------------------
Step "Tools"
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = if (Test-Path $vswhere) { & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath } else { $null }

if (-not $vs) {
    Install-Tool "Microsoft.VisualStudio.2022.BuildTools" @("--override", "--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended")
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw "Visual Studio's C++ tools are still not found." }
}

$vcvars = "$vs\VC\Auxiliary\Build\vcvars64.bat"
Write-Host "Visual Studio: $vs"

$git = Find-Program "git.exe" @("$env:ProgramFiles\Git\cmd")
if (-not $git) { Install-Tool "Git.Git"; $git = Find-Program "git.exe" @("$env:ProgramFiles\Git\cmd") }
if (-not $git) { throw "Git is not found." }

$swigPlaces = @("$env:LOCALAPPDATA\Microsoft\WinGet\Packages", "$env:ProgramFiles\WinGet\Packages")
$swig = Find-Program "swig.exe" $swigPlaces
if (-not $swig) { Install-Tool "SWIG.SWIG"; $swig = Find-Program "swig.exe" $swigPlaces }
if (-not $swig) { throw "SWIG is not found." }
Write-Host "SWIG: $swig"

New-Item -ItemType Directory -Force -Path $Work, "$Work\logs" | Out-Null

# --- vcpkg ---------------------------------------------------------------------------------
$vcpkg = if ($env:VCPKG_ROOT -and (Test-Path "$env:VCPKG_ROOT\vcpkg.exe")) { $env:VCPKG_ROOT } else { "$Work\vcpkg" }

if (-not (Test-Path "$vcpkg\vcpkg.exe")) {
    Step "vcpkg"
    if (-not (Test-Path "$vcpkg\.git")) { & $git clone https://github.com/microsoft/vcpkg.git $vcpkg }
    & "$vcpkg\bootstrap-vcpkg.bat" -disableMetrics
}

Write-Host "vcpkg: $vcpkg"

# --- sources -------------------------------------------------------------------------------
if (-not $Source) {
    $Source = "$Work\src"

    if (-not (Test-Path "$Source\kistudio\CMakeLists.txt")) {
        Step "KiCad $kicadVersion sources, with the KiStudio patch"
        if (-not $Patch) { $Patch = Join-Path $PSScriptRoot "kistudio-kicad-$kicadVersion.patch" }
        if (-not (Test-Path $Patch)) { throw "The patch is not found: $Patch" }

        if (-not (Test-Path "$Source\CMakeLists.txt")) {
            # Text files as they are in the repository: the patch is made against those.
            & $git -c core.autocrlf=false clone --depth 1 --branch $kicadVersion https://gitlab.com/kicad/code/kicad.git $Source
        }

        & $git -C $Source -c core.autocrlf=false apply --whitespace=nowarn (Resolve-Path $Patch)
        if ($LASTEXITCODE -ne 0) { throw "The patch did not apply." }

        # Built as from a release archive, so that the version is KiCad's release version.
        Remove-Item -Recurse -Force "$Source\.git"
    }
}

Write-Host "Sources: $Source"

# KiStudio's version is written once, in kistudio\VERSION.txt.
$kistudioVersion = (Get-Content "$Source\kistudio\VERSION.txt" -TotalCount 1).Trim()
Write-Host "KiStudio version: $kistudioVersion"

# --- configure, build, install ---------------------------------------------------------------
Step "Configure (the first time this builds KiCad's dependencies, which takes hours)"
$arguments = @(
    "-G", "Ninja", "-S", $Source, "-B", "$Work\build",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_TOOLCHAIN_FILE=$($vcpkg -replace '\\', '/')/scripts/buildsystems/vcpkg.cmake",
    "-DVCPKG_TARGET_TRIPLET=$triplet", "-DVCPKG_HOST_TRIPLET=$triplet",
    "-DCMAKE_INSTALL_PREFIX=$($Work -replace '\\', '/')/install",
    "-DSWIG_EXECUTABLE=$($swig -replace '\\', '/')",
    "-DKICAD_VERSION_EXTRA=kistudio-$kistudioVersion",
    "-DKICAD_BUILD_QA_TESTS=OFF", "-DKICAD_INSTALL_DEMOS=ON",
    # KiCad's own update check announces stock KiCad releases; KiStudio looks at its own
    # releases on GitHub (kistudio/shell/kistudio_update.cpp).
    "-DKICAD_UPDATE_CHECK=OFF",
    # KiCad's translations, made with the gettext tools vcpkg builds.
    "-DKICAD_BUILD_I18N=ON",
    "-DGETTEXT_MSGFMT_EXECUTABLE=$($Work -replace '\\', '/')/build/vcpkg_installed/$triplet/tools/gettext/bin/msgfmt.exe",
    "-DGETTEXT_MSGMERGE_EXECUTABLE=$($Work -replace '\\', '/')/build/vcpkg_installed/$triplet/tools/gettext/bin/msgmerge.exe",
    "-DKICAD_SCRIPTING_WXPYTHON=ON", "-DKICAD_WIN32_DPI_AWARE=ON", "-DKISTUDIO_UI=ON"
)
$env:VCPKG_ROOT = $vcpkg
Invoke-InBuildEnvironment ("cmake " + (($arguments | ForEach-Object { "`"$_`"" }) -join " ")) "$Work\logs\configure.log"

Step "Build"
Invoke-InBuildEnvironment "cmake --build `"$Work\build`"" "$Work\logs\build.log"

Step "Install to $Work\install"
if (Test-Path "$Work\install") { Remove-Item -Recurse -Force "$Work\install" }
Invoke-InBuildEnvironment "cmake --install `"$Work\build`"" "$Work\logs\install.log"
& "$Source\kistudio\packaging\windows\assemble-runtime.ps1" -Install "$Work\install" -Vcpkg "$Work\build\vcpkg_installed\$triplet"

if ($signCommandLine) {
    Step "Sign programs and libraries"
    Sign-Files (Get-ChildItem "$Work\install" -Recurse -Include *.exe, *.dll, *.pyd | ForEach-Object { $_.FullName })
} else {
    Write-Host "Not signed: no certificate was given (-SignPfx or -SignCommand); see Get-Help for the choices." -ForegroundColor Yellow
}

Write-Host ("Built: KiStudio $kistudioVersion, KiCad " + (& "$Work\install\bin\kicad-cli.exe" version))

if ($NoInstaller) { return }

# --- KiCad's libraries -----------------------------------------------------------------------
Step "KiCad's symbol, footprint and template libraries ($kicadVersion)"
$libraries = "$Work\libraries\share\kicad"
New-Item -ItemType Directory -Force -Path $libraries | Out-Null

foreach ($library in @{ name = "kicad-symbols"; folder = "symbols" }, @{ name = "kicad-footprints"; folder = "footprints" }, @{ name = "kicad-templates"; folder = "template" }) {
    $checkout = "$Work\library-sources\$($library.name)"

    if (-not (Test-Path "$checkout\.git")) {
        & $git -c core.autocrlf=false clone --depth 1 --branch $kicadVersion "https://gitlab.com/kicad/libraries/$($library.name).git" $checkout
        if ($LASTEXITCODE -ne 0) { throw "Could not download $($library.name)." }
    }

    # KiCad's own install rules put the libraries where KiCad looks for them, and pack
    # the symbol libraries into one file each, as KiCad's packages have them (with the
    # Python that was just built).
    Invoke-InBuildEnvironment "cmake -G Ninja -S `"$checkout`" -B `"$Work\library-build\$($library.name)`" -DCMAKE_INSTALL_PREFIX=`"$Work\libraries`" -DPython3_EXECUTABLE=`"$($Work -replace '\\', '/')/install/bin/python.exe`" && cmake --build `"$Work\library-build\$($library.name)`" && cmake --install `"$Work\library-build\$($library.name)`"" "$Work\logs\$($library.name).log"
}

# --- what the installer lists ------------------------------------------------------------------
# The first page of the installer lists what is installed, with the versions of this build.
$python = "$Work\install\bin\python.exe"
$pythonVersion = (& $python -c "import platform; print(platform.python_version())").Trim()
# Only what is installed with KiStudio (not what the user installed for KiCad in Documents).
$packages = & $python -m pip list --path "$Work\install\bin\Lib\site-packages" --format=freeze --disable-pip-version-check 2>$null | Sort-Object
$wxVersion = (& $python -c "import wx; print(wx.version())" 2>$null)
$contents = "$Work\install-contents.txt"
$templates = (Get-ChildItem "$libraries\template" -Directory -ErrorAction SilentlyContinue).Count
$symbolLibraries = (Get-ChildItem "$libraries\symbols" -ErrorAction SilentlyContinue).Count
$footprintLibraries = (Get-ChildItem "$libraries\footprints" -Directory -ErrorAction SilentlyContinue).Count
$demos = (Get-ChildItem "$Work\install\share\kicad\demos" -Directory -ErrorAction SilentlyContinue).Count
$languages = (Get-ChildItem "$Work\install\share\kicad\internat" -Directory -ErrorAction SilentlyContinue).Count
@(
    "KiStudio $kistudioVersion is KiCad $kicadVersion with the KiStudio workspace. It is complete by itself:",
    "KiCad does not have to be installed. This is what it puts on the PC.",
    "",
    "PROGRAMS (bin)",
    "  KiStudio (kicad.exe): projects, schematic and PCB editors, 3D viewer and tools in one window",
    "  eeschema, pcbnew, gerbview, pl_editor, pcb_calculator, bitmap2component: KiCad's programs",
    "  kicad-cli: plots, Gerbers, drill files, BOM, netlists, ERC and DRC, STEP and 3D exports",
    "  ngspice: the circuit simulator, with its code models",
    "",
    "PYTHON $pythonVersion (bin\python.exe, pythonw.exe), what KiCad's scripting and plugins run with",
    "  pcbnew (KiCad's board API), wxPython $wxVersion, venv (virtual environments for IPC plugins)",
    ($packages | ForEach-Object { "  $_" }),
    "  'KiStudio Command Prompt' in the Start menu: kicad-cli, python and pip of this installation",
    "",
    "LIBRARIES (share\kicad), component 'KiCad's libraries'",
    "  $symbolLibraries symbol libraries, $footprintLibraries footprint libraries, $templates project templates",
    "",
    "3D MODELS (share\kicad\3dmodels), component '3D models'",
    "  7,256 STEP models of KiCad $kicadVersion, downloaded from gitlab.com/kicad during setup",
    "  (690 MB download, 3.4 GB on disk). When KiCad $($kicadVersion.Substring(0, $kicadVersion.LastIndexOf('.'))) is installed on the PC, its models",
    "  can be used instead, through a link, without downloading.",
    "",
    "DEMO PROJECTS (share\kicad\demos), component 'demo projects': $demos projects",
    "TRANSLATIONS (share\kicad\internat), component 'translations': $languages languages",
    "",
    "YOUR FOLDERS (Documents\KiCad\$($kicadVersion.Substring(0, $kicadVersion.LastIndexOf('.'))))",
    "  projects, symbols, footprints, 3dmodels, template, plugins, scripting, 3rdparty (kept on removal)",
    "  Settings: %APPDATA%\kicad\$($kicadVersion.Substring(0, $kicadVersion.LastIndexOf('.'))), shared with an installed KiCad of the same series",
    "",
    "FOR SCRIPTS, AI AGENTS AND MCP SERVERS (chosen on the next pages)",
    "  kicad, kicad-cli, pcbnew ... on the PATH (cmd folder)",
    "  KICAD_PYTHON, KICAD_CLI_PATH, KICAD_APP_PATH: where KiCad MCP servers look for KiCad",
    "  KiCad's API server turned on (Preferences > Plugins): agents work in the open KiStudio",
    "  .kicad_pro, .kicad_sch and .kicad_pcb open in KiStudio"
) | ForEach-Object { $_ } | Set-Content -Path $contents -Encoding UTF8

# --- installer -------------------------------------------------------------------------------
Step "Installer"
$isccPlaces = @("$env:LOCALAPPDATA\Programs\Inno Setup 6", "${env:ProgramFiles(x86)}\Inno Setup 6", "$env:ProgramFiles\Inno Setup 6")
$iscc = Find-Program "ISCC.exe" $isccPlaces
if (-not $iscc) { Install-Tool "JRSoftware.InnoSetup"; $iscc = Find-Program "ISCC.exe" $isccPlaces }
if (-not $iscc) { throw "Inno Setup is not found." }

New-Item -ItemType Directory -Force -Path "$Work\dist" | Out-Null
$signArguments = @()
if ($signBatch) { $signArguments = @("/Skistudio=$signBatch `$f", "/DSignTool=1") }
& $iscc /Qp "/DKiStudioVersion=$kistudioVersion" "/DKiCadVersion=$kicadVersion" "/DSourceDir=$Work\install" `
        "/DPythonVersion=$pythonVersion" "/DContentsFile=$contents" `
        "/DLibrariesDir=$Work\libraries" "/DLicenseDir=$Source" "/DOutputDir=$Work\dist" `
        @signArguments `
        "$Source\kistudio\packaging\windows\kistudio.iss"
if ($LASTEXITCODE -ne 0) { throw "The installer could not be made." }

Get-ChildItem "$Work\dist" | ForEach-Object { Write-Host ("{0}  ({1:N0} MB)" -f $_.FullName, ($_.Length / 1MB)) -ForegroundColor Green }
