param(
    [ValidateSet('Release','RelWithDebInfo')]
    [string]$Configuration = 'Release',
    [ValidateRange(1,16)] [int]$Jobs = 4,
    [switch]$CleanBuild
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$configFile = Join-Path $root 'local-config/db.json'
if (-not (Test-Path -LiteralPath $configFile)) { throw 'Configure local-config/db.json first; see docs/STAGE-5C-SETUP.md.' }
$config = Get-Content -LiteralPath $configFile -Raw | ConvertFrom-Json
$qtRoot = Split-Path -Parent ([string]$config.qt_bin)
$mysqlRoot = Split-Path -Parent ([string]$config.mysql_lib)
if (-not (Test-Path -LiteralPath (Join-Path $root 'out/build/ela-release/ElaWidgetTools/ElaWidgetTools.lib'))) {
    & (Join-Path $PSScriptRoot 'verify-qt-environment.ps1') -QtRoot $qtRoot
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vsInstall = [string](& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
if (-not $vsInstall) { throw 'VS 2022 C++ tools were not found.' }
$vcvars = Join-Path $vsInstall 'VC/Auxiliary/Build/vcvars64.bat'
$compilerEnvironment = & $env:ComSpec /d /c ('call "' + $vcvars + '" >nul && set')
if ($LASTEXITCODE -ne 0) { throw 'MSVC initialization failed.' }
foreach ($line in $compilerEnvironment) {
    if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1],$Matches[2],'Process') }
}
$cmake = Join-Path $vsInstall 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
$ninja = Join-Path $vsInstall 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
$build = Join-Path $root 'build-ninja'
$output = Join-Path $root 'out/stage5c'
New-Item -ItemType Directory -Force -Path $output | Out-Null
$env:PATH = ([string]$config.qt_bin) + ';' + $env:PATH
$env:VSLANG = '1033'
# CMake may cache a garbled Chinese /showIncludes prefix. Detect the actual
# output so Ninja tracks headers and cannot link objects with stale class layouts.
$probeHeader = Join-Path $output 'prefix_probe.h'
$probeSource = Join-Path $output 'prefix_probe.cpp'
[IO.File]::WriteAllText($probeHeader, '#pragma once', (New-Object Text.UTF8Encoding($false)))
[IO.File]::WriteAllText($probeSource, '#include "prefix_probe.h"', (New-Object Text.UTF8Encoding($false)))
$probeOutput = & cl.exe /nologo /showIncludes /c $probeSource ('/Fo' + (Join-Path $output 'prefix_probe.obj')) 2>&1
if ($LASTEXITCODE -ne 0) { throw 'Compiler dependency probe failed.' }
$includePrefix = $null
foreach ($line in $probeOutput) { if ([string]$line -match '^(.*?)[A-Za-z]:[\\/].*prefix_probe\.h$') { $includePrefix = $Matches[1] } }
if (-not $includePrefix) { throw 'Could not identify the compiler dependency prefix.' }
$log = Join-Path $output 'build.log'
& $cmake -S $root -B $build -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_BUILD_TYPE=$Configuration" "-DCMAKE_PREFIX_PATH=$qtRoot" "-DMYSQL_ROOT=$mysqlRoot" "-DGAMENOTIFY_MSVC_INCLUDE_PREFIX=$includePrefix" -DGAMENOTIFY_BUILD_DESKTOP=ON *> $log
if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $log -Tail 35; throw 'Desktop configuration failed.' }
$buildArguments = @('--build',$build,'--parallel',[string]$Jobs)
if ($CleanBuild) { $buildArguments += '--clean-first' }
& $cmake @buildArguments *>> $log
if ($LASTEXITCODE -ne 0) { Select-String -LiteralPath $log -Pattern 'error [CL][0-9]|fatal error|FAILED:|error:' | ForEach-Object { $_.Line }; throw 'Desktop build failed.' }
Write-Output "Build passed ($Configuration); log: $log"
