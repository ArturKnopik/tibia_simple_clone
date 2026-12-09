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

. (Join-Path $PSScriptRoot 'lib\Prerequisites.ps1')
$exe = Find-ClangFormat $ClangFormat
if (-not $exe) { Add-MissingTool 'clang-format' $InstallHints.ClangFormat }
Assert-Prerequisites
$version = "$(& $exe --version)"
Write-Host "clang-format: $exe ($version)"
if ($version -notmatch 'version 19\.') {
    Write-Host 'warning: CI checks with clang-format 19.1.5; other versions may format differently (pip install clang-format==19.1.5)' -ForegroundColor Yellow
}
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
