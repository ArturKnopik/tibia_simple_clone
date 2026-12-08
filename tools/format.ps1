<#
.SYNOPSIS
  Formats all C++ sources with clang-format (.clang-format in the project root).

.EXAMPLE
  .\tools\format.ps1           # rewrite files in place
  .\tools\format.ps1 -Check    # only report files that need formatting (exit code 1), as the CI does
#>
param(
    [switch]$Check,
    [string]$ClangFormat = $env:CLANG_FORMAT
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$dirs = 'shared', 'Server', 'Client', 'MapEditor', 'Gui', 'Tests'

function Find-ClangFormat {
    if ($ClangFormat -and (Test-Path $ClangFormat)) { return $ClangFormat }
    $c = Get-Command clang-format -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        foreach ($vs in & $vswhere -all -products * -property installationPath) {
            $p = Join-Path $vs 'VC\Tools\Llvm\x64\bin\clang-format.exe'
            if (Test-Path $p) { return $p }
        }
    }
    throw 'clang-format not found. Install "C++ Clang tools" in Visual Studio, `pip install clang-format==19.1.5`, or set CLANG_FORMAT.'
}

$exe = Find-ClangFormat
Write-Host "clang-format: $exe ($(& $exe --version))"
$files = foreach ($d in $dirs) {
    Get-ChildItem (Join-Path $root $d) -Recurse -Include *.cpp, *.h -File | Select-Object -ExpandProperty FullName
}

if ($Check) {
    & $exe --dry-run --Werror --style=file @files
    if ($LASTEXITCODE) { Write-Host 'Formatting problems found. Run .\tools\format.ps1 to fix them.' -ForegroundColor Red; exit 1 }
    Write-Host "All $($files.Count) files are formatted." -ForegroundColor Green
} else {
    & $exe -i --style=file @files
    Write-Host "Formatted $($files.Count) files." -ForegroundColor Green
}
