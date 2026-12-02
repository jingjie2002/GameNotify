param(
    [ValidateSet('Release','RelWithDebInfo')]
    [string]$Configuration = 'Release',
    [ValidateRange(1,16)] [int]$Jobs = 4,
    [switch]$CleanBuild,
    [string]$QtRoot,
    [string]$MySqlRoot,
    [string]$ElaRoot,
    [string]$ElaLibraryDir,
    [string]$BuildDir = 'build-ninja'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $QtRoot -or -not $MySqlRoot) {
    $configFile = Join-Path $root 'local-config/db.json'
    if (Test-Path -LiteralPath $configFile) {
        $config = Get-Content -LiteralPath $configFile -Raw | ConvertFrom-Json
        if (-not $QtRoot -and $config.qt_bin) { $QtRoot = Split-Path -Parent $config.qt_bin }
        if (-not $MySqlRoot -and $config.mysql_lib) { $MySqlRoot = Split-Path -Parent $config.mysql_lib }
    }
}
if (-not $QtRoot -or -not $MySqlRoot) { throw 'Pass -QtRoot and -MySqlRoot for a source build.' }
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).Path
$MySqlRoot = (Resolve-Path -LiteralPath $MySqlRoot).Path
if ([bool]$ElaRoot -xor [bool]$ElaLibraryDir) { throw 'Pass both -ElaRoot and -ElaLibraryDir to use a prebuilt Ela.' }
if ($ElaRoot) {
    $ElaRoot = (Resolve-Path -LiteralPath $ElaRoot).Path
    $ElaLibraryDir = (Resolve-Path -LiteralPath $ElaLibraryDir).Path
} elseif (-not (Test-Path -LiteralPath (Join-Path $root 'out/build/ela-release/ElaWidgetTools/ElaWidgetTools.lib'))) {
    & (Join-Path $PSScriptRoot 'verify-qt-environment.ps1') -QtRoot $QtRoot
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vsInstall = [string](& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
if (-not $vsInstall) { throw 'VS 2022 C++ tools were not found.' }
$vcvars = Join-Path $vsInstall 'VC/Auxiliary/Build/vcvars64.bat'
$compilerEnvironment = & $env:ComSpec /d /c ('call "' + $vcvars + '" >nul && set')
if ($LASTEXITCODE -ne 0) { throw 'MSVC initialization failed.' }
$previousEnvironment = @{ PATH=$env:PATH; VSLANG=$env:VSLANG }
try {
    foreach ($line in $compilerEnvironment) {
        if ($line -notmatch '^([^=]+)=(.*)$') { continue }
        $name = $Matches[1]
        $value = $Matches[2]
        $previous = [Environment]::GetEnvironmentVariable($name,'Process')
        if ($previous -ceq $value) { continue }
        if (!$previousEnvironment.ContainsKey($name)) { $previousEnvironment[$name] = $previous }
        [Environment]::SetEnvironmentVariable($name,$value,'Process')
    }
    $cmake = Join-Path $vsInstall 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
    $ninja = Join-Path $vsInstall 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
    $build = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $root $BuildDir }
    $build = [IO.Path]::GetFullPath($build)
    $output = Join-Path $build 'logs'
    New-Item -ItemType Directory -Force -Path $output | Out-Null
    $env:PATH = (Join-Path $QtRoot 'bin') + ';' + $env:PATH
    $env:VSLANG = '1033'

    # Ninja needs the localized compiler prefix to track the headers read by cl.exe.
    $probeHeader = Join-Path $output 'prefix_probe.h'
    $probeSource = Join-Path $output 'prefix_probe.cpp'
    [IO.File]::WriteAllText($probeHeader, '#pragma once', (New-Object Text.UTF8Encoding($false)))
    [IO.File]::WriteAllText($probeSource, '#include "prefix_probe.h"', (New-Object Text.UTF8Encoding($false)))
    $probeOutput = & cl.exe /nologo /showIncludes /c $probeSource ('/Fo' + (Join-Path $output 'prefix_probe.obj')) 2>&1
    if ($LASTEXITCODE -ne 0) { throw 'Compiler dependency probe failed.' }
    $includePrefix = $null
    foreach ($line in $probeOutput) {
        if ([string]$line -match '^(.*?)[A-Za-z]:[\\/].*prefix_probe\.h$') { $includePrefix = $Matches[1] }
    }
    if (-not $includePrefix) { throw 'Could not identify the compiler dependency prefix.' }
    $log = Join-Path $output ('build-' + (Get-Date -Format yyyyMMdd-HHmmssfff) + '.log')
    $configure = @('--preset', 'windows-desktop', '-S', $root, '-B', $build,
        "-DCMAKE_MAKE_PROGRAM=$ninja", "-DCMAKE_BUILD_TYPE=$Configuration",
        "-DCMAKE_PREFIX_PATH=$QtRoot", "-DMYSQL_ROOT=$MySqlRoot", "-DGAMENOTIFY_MSVC_INCLUDE_PREFIX=$includePrefix")
    if ($ElaRoot) { $configure += @("-DELA_ROOT=$ElaRoot", "-DELA_LIBRARY_DIR=$ElaLibraryDir") }
    & $cmake @configure *> $log
    if ($LASTEXITCODE -ne 0) {
        Get-Content -LiteralPath $log -Tail 35
        throw "Desktop configuration failed. Log: $log"
    }
    $buildArguments = @('--build', $build, '--parallel', [string]$Jobs)
    if ($CleanBuild) { $buildArguments += '--clean-first' }
    & $cmake @buildArguments *>> $log
    if ($LASTEXITCODE -ne 0) {
        Select-String -LiteralPath $log -Pattern 'error [CL][0-9]|fatal error|FAILED:|error:' | ForEach-Object { $_.Line }
        throw "Desktop build failed. Log: $log"
    }
    Write-Output "Build passed ($Configuration); log: $log"
} finally {
    foreach ($name in $previousEnvironment.Keys) {
        $value = $previousEnvironment[$name]
        if ($null -eq $value) { Remove-Item -LiteralPath "Env:$name" -ErrorAction SilentlyContinue }
        else { [Environment]::SetEnvironmentVariable($name,$value,'Process') }
    }
}
