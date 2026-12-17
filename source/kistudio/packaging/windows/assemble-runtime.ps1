<#
.SYNOPSIS
    Completes an installed KiStudio tree on Windows with what KiCad's install step leaves
    out: the libraries KiCad was built against (from vcpkg), Python with its standard
    library and wxPython, ngspice's code models and the font configuration.

.DESCRIPTION
    The layout is that of KiCad's own Windows package: everything a program loads is next
    to it in bin\, Python's home is bin\ (bin\Lib, bin\DLLs), ngspice's code models are in
    lib\ngspice.

.PARAMETER Install
    The tree "cmake --install" wrote.

.PARAMETER Vcpkg
    The triplet folder of the build's vcpkg_installed, for example
    build\vcpkg_installed\x64-windows-release.
#>
param(
    [Parameter(Mandatory = $true)][string]$Install,
    [Parameter(Mandatory = $true)][string]$Vcpkg
)

$ErrorActionPreference = "Stop"

foreach ($needed in "$Install\bin\kicad.exe", "$Vcpkg\bin", "$Vcpkg\tools\python3\python.exe") {
    if (-not (Test-Path $needed)) { throw "Not found: $needed" }
}

function Copy-Tree {
    # robocopy copies a folder as it is; its exit codes below 8 mean success.
    param([string]$From, [string]$To, [string[]]$Options = @())
    & robocopy $From $To /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 @Options | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying $From to $To failed (robocopy $LASTEXITCODE)." }
    $global:LASTEXITCODE = 0
}

# The libraries of the dependencies, next to the programs.
Copy-Tree "$Vcpkg\bin" "$Install\bin" @("/XF", "*.pdb", "*.exe", "*.py", "*.pc", "/LEV:1")

# Python: the interpreter, its extension modules and its library (with wxPython, which
# vcpkg installs into it).  KiCad's own module is already in bin\Lib\site-packages.
Copy-Item -Force "$Vcpkg\tools\python3\python.exe" "$Install\bin\"
if (Test-Path "$Vcpkg\tools\python3\pythonw.exe") { Copy-Item -Force "$Vcpkg\tools\python3\pythonw.exe" "$Install\bin\" }
Copy-Tree "$Vcpkg\tools\python3\DLLs" "$Install\bin\DLLs" @("/XF", "*.pdb")
Copy-Tree "$Vcpkg\tools\python3\Lib" "$Install\bin\Lib" @("/XD", "__pycache__", "test", "tests", "idlelib", "tkinter", "turtledemo", "/XF", "*.pdb", "*.pyc")

if (Test-Path "$Vcpkg\tools\python3\Scripts") {
    Copy-Tree "$Vcpkg\tools\python3\Scripts" "$Install\bin\Scripts"
}

# The simulator's device models.
if (Test-Path "$Vcpkg\lib\ngspice") { Copy-Tree "$Vcpkg\lib\ngspice" "$Install\lib\ngspice" }

# fontconfig's configuration.
if (Test-Path "$Vcpkg\etc\fonts") { Copy-Tree "$Vcpkg\etc\fonts" "$Install\etc\fonts" }

$files = Get-ChildItem $Install -Recurse -File
"{0} files, {1:N0} MB in {2}" -f $files.Count, (($files | Measure-Object Length -Sum).Sum / 1MB), $Install
