<#
  Tool detection shared by build.ps1 and tools\*.ps1 (dot-source it: . "$PSScriptRoot\tools\lib\Prerequisites.ps1").
  Each Find-* function returns the tool's path or $null. Add-MissingTool records a missing tool with its
  install hint; Assert-Prerequisites prints all of them at once and exits with code 2 when any is missing.
#>

$script:MissingTools = [System.Collections.Generic.List[object]]::new()

function Add-MissingTool([string]$Name, [string[]]$Hint) {
    $script:MissingTools.Add([pscustomobject]@{ Name = $Name; Hint = $Hint })
}

function Assert-Prerequisites {
    if (-not $script:MissingTools.Count) { return }
    Write-Host "`nMissing tools:" -ForegroundColor Red
    foreach ($t in $script:MissingTools) {
        Write-Host "  - $($t.Name)" -ForegroundColor Red
        foreach ($h in $t.Hint) { Write-Host "      $h" }
    }
    Write-Host ''
    exit 2
}

function Get-VsInstallPaths {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return @() }
    @(& $vswhere -all -products * -prerelease -property installationPath)
}

# MSVC compiler from Visual Studio (or Build Tools) 2022 with the C++ workload: CMake builds with it on Windows.
function Find-VisualStudio {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $null }
    $vs = & $vswhere -products * -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -latest -property installationPath
    if ($vs) { return $vs }
    $null
}

function Find-CMake {
    $c = Get-Command cmake -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    foreach ($vs in Get-VsInstallPaths) {
        $p = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
        if (Test-Path $p) { return $p }
    }
    $p = Join-Path $env:ProgramFiles 'CMake\bin\cmake.exe'
    if (Test-Path $p) { return $p }
    $null
}

function Find-VcpkgRoot([string]$Candidate) {
    foreach ($dir in @($Candidate, $env:VCPKG_ROOT, $env:VCPKG_INSTALLATION_ROOT)) {
        if ($dir -and (Test-Path "$dir\scripts\buildsystems\vcpkg.cmake")) { return (Resolve-Path $dir).Path }
    }
    $c = Get-Command vcpkg -ErrorAction SilentlyContinue
    if ($c) {
        $dir = Split-Path $c.Source -Parent
        if (Test-Path (Join-Path $dir 'scripts\buildsystems\vcpkg.cmake')) { return $dir }
    }
    $null
}

function Find-ClangFormat([string]$Candidate) {
    if ($Candidate -and (Test-Path $Candidate)) { return (Resolve-Path $Candidate).Path }
    $c = Get-Command clang-format -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    foreach ($vs in Get-VsInstallPaths) {
        $p = Join-Path $vs 'VC\Tools\Llvm\x64\bin\clang-format.exe'
        if (Test-Path $p) { return $p }
    }
    $p = Join-Path $env:ProgramFiles 'LLVM\bin\clang-format.exe'
    if (Test-Path $p) { return $p }
    $null
}

function Find-OpenCppCoverage([string]$Candidate) {
    if ($Candidate -and (Test-Path $Candidate)) { return (Resolve-Path $Candidate).Path }
    $c = Get-Command OpenCppCoverage -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    foreach ($base in @($env:ProgramFiles, ${env:ProgramFiles(x86)}, (Join-Path $env:LOCALAPPDATA 'Programs'))) {
        if (-not $base) { continue }
        $p = Join-Path $base 'OpenCppCoverage\OpenCppCoverage.exe'
        if (Test-Path $p) { return $p }
    }
    $null
}

# Configures <BuildDir> with a CMake preset when it has no cache yet, or again from scratch (--fresh) when it was
# configured with another generator (e.g. Ninja by an IDE): the presets pin "Visual Studio 17 2022".
function Invoke-CMakeConfigure([string]$CMake, [string]$Preset, [string]$BuildDir) {
    $cache = Join-Path $BuildDir 'CMakeCache.txt'
    $fresh = $false
    if (Test-Path $cache) {
        $generator = (Select-String -Path $cache -Pattern '^CMAKE_GENERATOR:INTERNAL=(.*)$').Matches.Groups[1].Value
        if ($generator -eq 'Visual Studio 17 2022') { return }
        Write-Host "$BuildDir was configured with '$generator'; configuring it again with the preset" -ForegroundColor Yellow
        $fresh = $true
    }
    Write-Host "`n== Configure (preset $Preset) ==" -ForegroundColor Cyan
    $configureArgs = @('--preset', $Preset)
    if ($fresh) { $configureArgs += '--fresh' }
    & $CMake @configureArgs
    if ($LASTEXITCODE) { throw "configure failed ($LASTEXITCODE)" }
}

# Install hints, kept in one place so every script prints the same advice.
$script:InstallHints = @{
    VisualStudio    = @(
        'Visual Studio 2022 (or Build Tools) with the "Desktop development with C++" workload:',
        'winget install Microsoft.VisualStudio.2022.BuildTools --override "--add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --passive"',
        'or in Visual Studio Installer: Modify -> "Desktop development with C++"')
    CMake           = @(
        'winget install Kitware.CMake   (or: choco install cmake)',
        'or Visual Studio Installer -> Individual components -> "C++ CMake tools for Windows"')
    Vcpkg           = @(
        'git clone https://github.com/microsoft/vcpkg D:\dev\vcpkg',
        'D:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics',
        'setx VCPKG_ROOT D:\dev\vcpkg   (then open a new terminal), or pass -VcpkgRoot <path>')
    ClangFormat     = @(
        'pip install clang-format==19.1.5   (the version CI uses)',
        'or Visual Studio Installer -> "C++ Clang Compiler for Windows", or winget install LLVM.LLVM',
        'or set CLANG_FORMAT=<path to clang-format.exe>')
    OpenCppCoverage = @(
        'winget install OpenCppCoverage.OpenCppCoverage   (or: choco install opencppcoverage)',
        'or download it from https://github.com/OpenCppCoverage/OpenCppCoverage/releases, or set OPENCPPCOVERAGE')
}
