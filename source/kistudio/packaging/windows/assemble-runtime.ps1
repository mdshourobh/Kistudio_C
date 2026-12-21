<#
.SYNOPSIS
    Completes an installed KiStudio tree on Windows with what KiCad's install step leaves
    out: the libraries KiCad was built against (from vcpkg), Python with its standard
    library and wxPython, the Python packages KiCad's Windows package has, ngspice's code
    models, the font configuration and the toolkit's own translations.

.DESCRIPTION
    The layout is that of KiCad's own Windows package: everything a program loads is next
    to it in bin\, Python's home is bin\ (bin\Lib, bin\DLLs), ngspice's code models are in
    lib\ngspice.

.PARAMETER Install
    The tree "cmake --install" wrote.

.PARAMETER Vcpkg
    The triplet folder of the build's vcpkg_installed, for example
    build\vcpkg_installed\x64-windows-release.

.PARAMETER PythonPackages
    Packages that pip adds to KiStudio's Python (downloaded).  The default is what KiCad's
    Windows package has (pip, wheel, requests, Pillow, six, packaging) and kicad-python,
    the client of KiCad's API that scripts and AI agents talk to a running KiStudio with.
    Give an empty list to add none (a build without a network).
#>
param(
    [Parameter(Mandatory = $true)][string]$Install,
    [Parameter(Mandatory = $true)][string]$Vcpkg,
    [string[]]$PythonPackages = @("pip", "wheel", "requests", "pillow", "six", "packaging", "kicad-python")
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

# pythonw, and the two programs "python -m venv" copies into every environment it makes:
# without them no virtual environment can be made, and KiCad makes one for each plugin
# of the new kind (IPC API) with this Python.
foreach ($program in "pythonw.exe", "venvlauncher.exe", "venvwlauncher.exe") {
    if (Test-Path "$Vcpkg\tools\python3\$program") { Copy-Item -Force "$Vcpkg\tools\python3\$program" "$Install\bin\" }
}
Copy-Tree "$Vcpkg\tools\python3\DLLs" "$Install\bin\DLLs" @("/XF", "*.pdb")
Copy-Tree "$Vcpkg\tools\python3\Lib" "$Install\bin\Lib" @("/XD", "__pycache__", "test", "tests", "idlelib", "tkinter", "turtledemo", "/XF", "*.pdb", "*.pyc")

if ($PythonPackages.Count -gt 0) {
    & "$Install\bin\python.exe" -m pip install --upgrade --disable-pip-version-check --no-warn-script-location --quiet @PythonPackages
    if ($LASTEXITCODE -ne 0) { throw "pip could not add the Python packages ($($PythonPackages -join ', '))." }
}

# pip's commands.  The programs pip makes for them (pip.exe ...) have the place of the
# Python they were made with written into them, which is this build's and not where
# KiStudio is installed; these start the Python they are next to instead.
if (Test-Path "$Install\bin\Scripts") { Remove-Item -Recurse -Force "$Install\bin\Scripts" }
New-Item -ItemType Directory -Force -Path "$Install\bin\Scripts" | Out-Null

foreach ($command in "pip", "pip3") {
    Set-Content -Path "$Install\bin\Scripts\$command.bat" -Encoding ASCII -Value "@`"%~dp0..\python.exe`" -m pip %*"
}

# What Python wrote while pip ran.
Get-ChildItem "$Install\bin\Lib" -Recurse -Directory -Filter "__pycache__" | Remove-Item -Recurse -Force

# The command prompt with KiCad's commands and this Python (KiCad's kicad-cmd.bat).
# (Written again, so that its lines end as cmd.exe expects whatever the checkout did.)
Get-Content (Join-Path $PSScriptRoot "kistudio-cmd.bat") | Set-Content -Encoding ASCII "$Install\bin\kistudio-cmd.bat"

# The simulator's device models.
if (Test-Path "$Vcpkg\lib\ngspice") { Copy-Tree "$Vcpkg\lib\ngspice" "$Install\lib\ngspice" }

# fontconfig's configuration.
if (Test-Path "$Vcpkg\etc\fonts") { Copy-Tree "$Vcpkg\etc\fonts" "$Install\etc\fonts" }

# The toolkit's own translations (the standard buttons and dialogs), for the languages
# KiCad is translated into; KiCad's translations are installed by its own install step.
if ((Test-Path "$Vcpkg\share\locale") -and (Test-Path "$Install\share\kicad\internat")) {
    & robocopy "$Vcpkg\share\locale" "$Install\share\locale" "wxstd*.mo" /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying the toolkit's translations failed (robocopy $LASTEXITCODE)." }
    $global:LASTEXITCODE = 0
}

$files = Get-ChildItem $Install -Recurse -File
"{0} files, {1:N0} MB in {2}" -f $files.Count, (($files | Measure-Object Length -Sum).Sum / 1MB), $Install
