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
      - KiCad's symbol, footprint and template libraries at the same tag (git).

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
#>
param(
    [string]$Work = "C:\kistudio-build",
    [string]$Patch,
    [string]$Source,
    [switch]$NoInstaller,
    [switch]$NoTools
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
    "-DKICAD_BUILD_QA_TESTS=OFF", "-DKICAD_BUILD_I18N=OFF", "-DKICAD_INSTALL_DEMOS=OFF",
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

# --- installer -------------------------------------------------------------------------------
Step "Installer"
$isccPlaces = @("$env:LOCALAPPDATA\Programs\Inno Setup 6", "${env:ProgramFiles(x86)}\Inno Setup 6", "$env:ProgramFiles\Inno Setup 6")
$iscc = Find-Program "ISCC.exe" $isccPlaces
if (-not $iscc) { Install-Tool "JRSoftware.InnoSetup"; $iscc = Find-Program "ISCC.exe" $isccPlaces }
if (-not $iscc) { throw "Inno Setup is not found." }

New-Item -ItemType Directory -Force -Path "$Work\dist" | Out-Null
& $iscc /Qp "/DKiStudioVersion=$kistudioVersion" "/DKiCadVersion=$kicadVersion" "/DSourceDir=$Work\install" `
        "/DLibrariesDir=$Work\libraries" "/DLicenseDir=$Source" "/DOutputDir=$Work\dist" `
        "$Source\kistudio\packaging\windows\kistudio.iss"
if ($LASTEXITCODE -ne 0) { throw "The installer could not be made." }

Get-ChildItem "$Work\dist" | ForEach-Object { Write-Host ("{0}  ({1:N0} MB)" -f $_.FullName, ($_.Length / 1MB)) -ForegroundColor Green }
