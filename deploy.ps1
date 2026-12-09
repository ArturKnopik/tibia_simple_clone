<#
.SYNOPSIS
  Builds Server and Client and copies everything they need to run into deployment\.

.DESCRIPTION
  deployment\
    Server\   Server.exe + DLLs, config\config.lua, Data\ (accounts, items.json + items\,
              assets.json), Maps\, Lua\ (monsters, spawns, scripts)
    Client\   Client.exe + DLLs, Assets\, Data\items.json + Data\items\, Datassets.json

  DLLs are found by walking each executable's imports (dumpbin), so only what is really needed is
  copied, including the MSVC runtime (no VC++ Redistributable install needed on the target PC).

  Runtime data survives a redeploy: Server\Data\players\, Server\Data\accounts.txt,
  Server\config\config.lua and Client\Data\client_settings.json are kept if they already exist
  (use -Overwrite to replace accounts and config with the versions from the repository).

.EXAMPLE
  .\deploy.ps1                   # build Release, deploy
  .\deploy.ps1 -SkipBuild        # deploy what is already built
  .\deploy.ps1 -Overwrite        # also replace accounts.txt and config.lua
  .\deploy.ps1 -Zip              # additionally create deployment.zip
#>
param(
    [ValidateSet('Release', 'Debug')] [string]$Config = 'Release',
    [string]$OutDir = (Join-Path $PSScriptRoot 'deployment'),
    [switch]$SkipBuild,
    [switch]$Overwrite,
    [switch]$Zip
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$bin = Join-Path $root "vstudio\bin\$Config"

function Find-VsPath {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found: install Visual Studio 2022 with C++ tools.' }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'Visual Studio with C++ tools not found.' }
    return $vs
}

$vsPath = Find-VsPath
$dumpbin = Get-ChildItem (Join-Path $vsPath 'VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe') |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $dumpbin) { throw 'dumpbin.exe not found.' }
# app-local MSVC runtime (msvcp140.dll, vcruntime140*.dll, ...)
$crtDir = Get-ChildItem (Join-Path $vsPath 'VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT') -Directory -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1
if ($Config -eq 'Debug') {
    $crtDir = Get-ChildItem (Join-Path $vsPath 'VC\Redist\MSVC\*\debug_nonredist\x64\Microsoft.VC14*.DebugCRT') -Directory -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1
}
$searchDirs = @($bin) + @($crtDir | Where-Object { $_ } | ForEach-Object { $_.FullName })

# Copies $exe and every DLL it (transitively) imports that is found in $searchDirs to $dest.
function Copy-WithDependencies([string]$exe, [string]$dest) {
    $seen = @{}
    $queue = [System.Collections.Generic.Queue[string]]::new()
    $queue.Enqueue($exe)
    while ($queue.Count) {
        $file = $queue.Dequeue()
        Copy-Item $file $dest -Force
        $imports = & $dumpbin.FullName /nologo /dependents $file |
            ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^[\w.\-]+\.dll$' }
        foreach ($dll in $imports) {
            $key = $dll.ToLowerInvariant()
            if ($seen.ContainsKey($key)) { continue }
            $seen[$key] = $true
            foreach ($dir in $searchDirs) {
                $candidate = Join-Path $dir $dll
                if (Test-Path $candidate) { $queue.Enqueue($candidate); break }
            }
            # anything not found is a Windows system DLL (kernel32, ws2_32, ucrtbase via api-ms-win-*, ...)
        }
    }
}

# Copies $src to $dst unless $dst exists and should be kept.
function Copy-Keep([string]$src, [string]$dst, [bool]$keep) {
    if ($keep -and (Test-Path $dst)) { Write-Host "  kept     $dst"; return }
    New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null
    Copy-Item $src $dst -Force
}

# Removes everything in $dir except the given relative paths.
function Clear-Except([string]$dir, [string[]]$keep) {
    if (-not (Test-Path $dir)) { return }
    $keepFull = $keep | ForEach-Object { (Join-Path $dir $_).TrimEnd('\') }
    Get-ChildItem $dir -Recurse -File | Where-Object {
        $f = $_.FullName
        -not ($keepFull | Where-Object { $f -eq $_ -or $f.StartsWith("$_\") })
    } | Remove-Item -Force
    # drop now-empty folders, deepest first
    Get-ChildItem $dir -Recurse -Directory | Sort-Object { $_.FullName.Length } -Descending |
        Where-Object { -not (Get-ChildItem $_.FullName -Force) } | Remove-Item -Force
}

$sw = [Diagnostics.Stopwatch]::StartNew()

if (-not $SkipBuild) {
    Write-Host '== Build ==' -ForegroundColor Cyan
    & (Join-Path $root 'build.ps1') server client -Config $Config
}
foreach ($exe in 'Server.exe', 'Client.exe') {
    if (-not (Test-Path (Join-Path $bin $exe))) { throw "$bin\$exe not found (build first or drop -SkipBuild)." }
}

$serverOut = Join-Path $OutDir 'Server'
$clientOut = Join-Path $OutDir 'Client'
$keepServer = @('Data\players', 'Data\accounts.txt', 'config\config.lua')
if ($Overwrite) { $keepServer = @('Data\players') }
Clear-Except $serverOut $keepServer
Clear-Except $clientOut @('Data\client_settings.json')
New-Item -ItemType Directory -Force $serverOut, $clientOut | Out-Null

Write-Host "`n== Server -> $serverOut ==" -ForegroundColor Cyan
Copy-WithDependencies (Join-Path $bin 'Server.exe') $serverOut
Copy-Keep (Join-Path $root 'Server\config\config.lua') (Join-Path $serverOut 'config\config.lua') (-not $Overwrite)
Copy-Keep (Join-Path $root 'Data\accounts.txt') (Join-Path $serverOut 'Data\accounts.txt') (-not $Overwrite)
foreach ($f in 'items.json', 'assets.json') {
    Copy-Keep (Join-Path $root "Data\$f") (Join-Path $serverOut "Data\$f") $false
}
# sub-files listed by items.json
Copy-Item (Join-Path $root 'Data\items') (Join-Path $serverOut 'Data') -Recurse -Force
Copy-Item (Join-Path $root 'Maps') $serverOut -Recurse -Force
Copy-Item (Join-Path $root 'Lua') $serverOut -Recurse -Force

Write-Host "`n== Client -> $clientOut ==" -ForegroundColor Cyan
Copy-WithDependencies (Join-Path $bin 'Client.exe') $clientOut
Copy-Keep (Join-Path $root 'Data\items.json') (Join-Path $clientOut 'Data\items.json') $false
Copy-Item (Join-Path $root 'Data\items') (Join-Path $clientOut 'Data') -Recurse -Force
Copy-Keep (Join-Path $root 'Datassets.json') (Join-Path $clientOut 'Datassets.json') $false
Copy-Item (Join-Path $root 'Assets') $clientOut -Recurse -Force

foreach ($d in $serverOut, $clientOut) {
    Write-Host "`n$d" -ForegroundColor Green
    Get-ChildItem $d -File | ForEach-Object { '  {0,-24} {1,10:n0} B' -f $_.Name, $_.Length }
    Get-ChildItem $d -Directory | ForEach-Object { '  {0}\' -f $_.Name }
}

if ($Zip) {
    $zipFile = "$OutDir.zip"
    Compress-Archive -Path (Join-Path $OutDir '*') -DestinationPath $zipFile -Force
    Write-Host "`nZip: $zipFile" -ForegroundColor Green
}
Write-Host ("`nDeployed in {0:n1}s" -f $sw.Elapsed.TotalSeconds) -ForegroundColor Green
