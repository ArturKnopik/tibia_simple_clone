<#
.SYNOPSIS
  Code coverage of the unit/integration tests (Windows): builds Tests in Debug with GAME2D_COVERAGE=ON,
  runs them under OpenCppCoverage and writes an HTML report, a Cobertura XML and a text summary.

.DESCRIPTION
  Build directory: build-coverage\ (separate from vstudio\, so the normal Release build is not touched).
  Output (default build-coverage\coverage\):
    html\index.html   HTML report (per file, line by line)
    coverage.xml      Cobertura XML (CI tools, IDE plugins)
    summary.txt       per-module line coverage, also printed to the console
    tests.xml         GoogleTest results
  Counted sources: shared, Server, Client, MapEditor, Gui (tests and third-party code are excluded).
  Exit codes: 0 ok, 1 build/test failure or coverage below -FailUnder, 2 missing tools.

.EXAMPLE
  .\tools\coverage.ps1                         # build, test, report
  .\tools\coverage.ps1 -Open                   # ... and open the HTML report
  .\tools\coverage.ps1 -Filter 'Tile*:Protocol*' -NoBuild
  .\tools\coverage.ps1 -FailUnder 60           # exit 1 when line coverage < 60 %
#>
param(
    [string]$Filter,                       # --gtest_filter
    [switch]$NoBuild,                      # reuse the last coverage build
    [switch]$Clean,                        # remove build-coverage\ first
    [switch]$Open,                         # open the HTML report when done
    [double]$FailUnder = 0,                # minimum total line coverage in percent
    [string]$OutDir,
    [string]$VcpkgRoot = $env:VCPKG_ROOT,
    [string]$OpenCppCoverage = $env:OPENCPPCOVERAGE
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$buildDir = Join-Path $root 'build-coverage'
if (-not $OutDir) { $OutDir = Join-Path $buildDir 'coverage' }
$modules = 'shared', 'Server', 'Client', 'MapEditor', 'Gui'
$config = 'Debug'

. (Join-Path $PSScriptRoot 'lib\Prerequisites.ps1')
$cmake = Find-CMake
if (-not $cmake) { Add-MissingTool 'cmake' $InstallHints.CMake }
$vs = Find-VisualStudio
if (-not $vs) { Add-MissingTool 'Visual Studio 2022 C++ build tools (MSVC)' $InstallHints.VisualStudio }
$vcpkgDir = Find-VcpkgRoot $VcpkgRoot
if (-not $vcpkgDir) { Add-MissingTool 'vcpkg (VCPKG_ROOT)' $InstallHints.Vcpkg }
$occ = Find-OpenCppCoverage $OpenCppCoverage
if (-not $occ) { Add-MissingTool 'OpenCppCoverage' $InstallHints.OpenCppCoverage }
Assert-Prerequisites
$env:VCPKG_ROOT = $vcpkgDir
Write-Host "msvc            : $vs"
Write-Host "cmake           : $cmake"
Write-Host "vcpkg           : $vcpkgDir"
Write-Host "OpenCppCoverage : $occ"

$sw = [Diagnostics.Stopwatch]::StartNew()
if ($Clean -and (Test-Path $buildDir)) {
    Write-Host 'Removing build-coverage...'
    Remove-Item $buildDir -Recurse -Force
}

Push-Location $root
try {
    if (-not $NoBuild) {
        if (-not (Test-Path (Join-Path $buildDir 'CMakeCache.txt'))) {
            Write-Host "`n== Configure (coverage) ==" -ForegroundColor Cyan
            # Client/editor stay on: Tests links game_client_core, map_editor_core and game_gui
            & $cmake --preset windows -B $buildDir -DGAME2D_COVERAGE=ON -DGAME2D_BUILD_CLIENT=ON -DGAME2D_BUILD_EDITOR=ON -DGAME2D_BUILD_TESTS=ON
            if ($LASTEXITCODE) { throw "configure failed ($LASTEXITCODE)" }
        }
        Write-Host "`n== Build Tests ($config) ==" -ForegroundColor Cyan
        & $cmake --build $buildDir --config $config --target Tests --parallel -- /nologo /v:minimal
        if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
    }

    $testsExe = Join-Path $buildDir "bin\$config\Tests.exe"
    if (-not (Test-Path $testsExe)) { throw "$testsExe not found; run without -NoBuild" }

    if (Test-Path $OutDir) { Remove-Item $OutDir -Recurse -Force }
    New-Item -ItemType Directory -Force $OutDir | Out-Null
    $htmlDir = Join-Path $OutDir 'html'
    $xml = Join-Path $OutDir 'coverage.xml'
    $testsXml = Join-Path $OutDir 'tests.xml'

    Write-Host "`n== Tests under OpenCppCoverage ==" -ForegroundColor Cyan
    $occArgs = @('--quiet', '--working_dir', $root, '--modules', $testsExe)
    foreach ($m in $modules) { $occArgs += @('--sources', (Join-Path $root $m)) }
    $occArgs += @('--excluded_sources', (Join-Path $root 'Tests'), '--excluded_sources', $buildDir,
        '--export_type', "html:$htmlDir", '--export_type', "cobertura:$xml",
        '--', $testsExe, '--gtest_brief=1', "--gtest_output=xml:$testsXml")
    if ($Filter) { $occArgs += "--gtest_filter=$Filter" }
    # server logs go to stderr; Windows PowerShell 5 would turn them into terminating errors
    $ErrorActionPreference = 'Continue'
    # OpenCppCoverage writes LastCoverageResults.log into the current directory: keep it with the report
    Push-Location $OutDir
    & $occ @occArgs 2>&1 | ForEach-Object { "$_" }
    $testExit = $LASTEXITCODE
    Pop-Location
    $ErrorActionPreference = 'Stop'
    if (-not (Test-Path $xml)) { throw "OpenCppCoverage produced no report (exit $testExit)" }

    # ---- summary: aggregate the Cobertura file entries per top-level module
    [xml]$cov = Get-Content $xml -Raw
    $sourceRoot = @($cov.coverage.sources.source)[0]
    $rootFull = [IO.Path]::GetFullPath($root).TrimEnd('\') + '\'
    $stats = [ordered]@{}
    foreach ($m in $modules) { $stats[$m] = [pscustomobject]@{ Module = $m; Files = 0; Lines = 0; Covered = 0 } }
    foreach ($cls in $cov.SelectNodes('//class')) {
        $path = [IO.Path]::GetFullPath((Join-Path $sourceRoot $cls.filename))
        if (-not $path.StartsWith($rootFull, [StringComparison]::OrdinalIgnoreCase)) { continue }
        $module = $path.Substring($rootFull.Length).Split('\')[0]
        $s = $stats[$module]
        if (-not $s) { continue }
        $lines = $cls.SelectNodes('lines/line')
        $s.Files++
        $s.Lines += $lines.Count
        $s.Covered += @($lines | Where-Object { [int]$_.hits -gt 0 }).Count
    }
    $total = [pscustomobject]@{ Module = 'TOTAL'; Files = 0; Lines = 0; Covered = 0 }
    foreach ($s in $stats.Values) { $total.Files += $s.Files; $total.Lines += $s.Lines; $total.Covered += $s.Covered }
    function Format-Row($s) {
        $pct = if ($s.Lines) { 100.0 * $s.Covered / $s.Lines } else { 0 }
        '{0,-10} {1,6} {2,8} {3,8} {4,8:n1} %' -f $s.Module, $s.Files, $s.Lines, $s.Covered, $pct
    }
    $summary = @('{0,-10} {1,6} {2,8} {3,8} {4,10}' -f 'Module', 'Files', 'Lines', 'Covered', 'Coverage')
    $summary += '-' * 48
    $summary += @($stats.Values | ForEach-Object { Format-Row $_ })
    $summary += '-' * 48
    $summary += Format-Row $total
    $summary | Set-Content (Join-Path $OutDir 'summary.txt') -Encoding utf8
    $totalPct = if ($total.Lines) { 100.0 * $total.Covered / $total.Lines } else { 0 }

    Write-Host "`n== Coverage summary (lines) ==" -ForegroundColor Cyan
    $summary | ForEach-Object { Write-Host $_ }
    Write-Host "`nHTML report : $(Join-Path $htmlDir 'index.html')"
    Write-Host "Cobertura   : $xml"
    if ($env:GITHUB_STEP_SUMMARY) {
        @('### Code coverage (lines)', '```', $summary, '```') | Add-Content $env:GITHUB_STEP_SUMMARY -Encoding utf8
    }
    if ($Open) { Start-Process (Join-Path $htmlDir 'index.html') }

    if ($testExit) { throw "tests failed ($testExit)" }
    if ($FailUnder -gt 0 -and $totalPct -lt $FailUnder) {
        throw ('line coverage {0:n1} % is below -FailUnder {1} %' -f $totalPct, $FailUnder)
    }
} catch {
    Write-Host "`nerror: $($_.Exception.Message)" -ForegroundColor Red
    exit 1
} finally {
    Pop-Location
}
Write-Host ("`nDone in {0:n1}s" -f $sw.Elapsed.TotalSeconds) -ForegroundColor Green
