<#
.SYNOPSIS
  Builds all Game2D tools at once: Server, Client, MapEditor and Tests.

.EXAMPLE
  .\build.ps1                    # = all: Server, Client, MapEditor, Tests (Release)
  .\build.ps1 all
  .\build.ps1 server
  .\build.ps1 client editor      # several targets at once
  .\build.ps1 tests              # build Tests and run them
  .\build.ps1 all -Test          # build everything and run the tests
  .\build.ps1 all -Clean -Config Debug
#>
param(
    [Parameter(Position = 0, ValueFromRemainingArguments = $true)]
    [ValidateSet('all', 'client', 'server', 'editor', 'tests')]
    [string[]]$What = @('all'),
    [ValidateSet('Release', 'Debug')] [string]$Config = 'Release',
    [switch]$Clean,
    [switch]$Test,
    [string]$VcpkgRoot = $env:VCPKG_ROOT
)

$ErrorActionPreference = 'Stop'

$targetMap = @{ client = 'Client'; server = 'Server'; editor = 'MapEditor'; tests = 'Tests' }
$Target = @()
if ($What -notcontains 'all') { $Target = @($What | Select-Object -Unique | ForEach-Object { $targetMap[$_] }) }
if ($What -contains 'tests') { $Test = $true }
$root = $PSScriptRoot
$buildDir = Join-Path $root 'vstudio'

function Find-CMake {
    $c = Get-Command cmake -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        foreach ($vs in & $vswhere -all -products * -property installationPath) {
            $p = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
            if (Test-Path $p) { return $p }
        }
    }
    throw 'cmake not found. Install Visual Studio 2022 with C++ CMake tools or add cmake to PATH.'
}

if (-not $VcpkgRoot -or -not (Test-Path (Join-Path $VcpkgRoot 'scripts\buildsystems\vcpkg.cmake'))) {
    throw 'vcpkg not found. Set VCPKG_ROOT or pass -VcpkgRoot <path to vcpkg>.'
}
$env:VCPKG_ROOT = $VcpkgRoot
$cmake = Find-CMake
Write-Host "cmake : $cmake"
Write-Host "vcpkg : $VcpkgRoot"

if ($Clean -and (Test-Path $buildDir)) {
    Write-Host 'Removing build directory...'
    Remove-Item $buildDir -Recurse -Force
}

$sw = [Diagnostics.Stopwatch]::StartNew()
Push-Location $root
try {
    if (-not (Test-Path (Join-Path $buildDir 'CMakeCache.txt'))) {
        Write-Host "`n== Configure ==" -ForegroundColor Cyan
        & $cmake --preset windows -DGAME2D_BUILD_CLIENT=ON -DGAME2D_BUILD_EDITOR=ON -DGAME2D_BUILD_TESTS=ON
        if ($LASTEXITCODE) { throw "configure failed ($LASTEXITCODE)" }
    }

    Write-Host "`n== Build ($Config) ==" -ForegroundColor Cyan
    $buildArgs = @('--build', $buildDir, '--config', $Config, '--parallel')
    if ($Target.Count) { $buildArgs += @('--target') + $Target }
    & $cmake @buildArgs -- /nologo /v:minimal
    if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }

    $bin = Join-Path $buildDir "bin\$Config"
    Write-Host "`n== Output: $bin ==" -ForegroundColor Cyan
    foreach ($exe in 'Server', 'Client', 'MapEditor', 'Tests') {
        $f = Join-Path $bin "$exe.exe"
        if (Test-Path $f) { Write-Host ("  {0,-10} {1:yyyy-MM-dd HH:mm:ss}" -f $exe, (Get-Item $f).LastWriteTime) -ForegroundColor Green }
        else { Write-Host "  $exe (not built)" -ForegroundColor Yellow }
    }

    if ($Test) {
        Write-Host "`n== Tests ==" -ForegroundColor Cyan
        # server logs go to stderr; Windows PowerShell 5 would turn them into terminating errors
        $ErrorActionPreference = 'Continue'
        & (Join-Path $bin 'Tests.exe') --gtest_brief=1 2>&1 | ForEach-Object { "$_" }
        $code = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
        if ($code) { throw "tests failed ($code)" }
    }
} finally {
    Pop-Location
}
Write-Host ("`nDone in {0:n1}s" -f $sw.Elapsed.TotalSeconds) -ForegroundColor Green
