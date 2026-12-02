param(
    [ValidateSet('Quick', 'Integration', 'All')]
    [string]$Suite = 'Quick',
    [string]$BuildDir = 'build-ninja',
    [string]$QtBin,
    [string]$MySqlLib,
    [string]$RedisBin,
    [string]$Python = 'python',
    [string]$CTest = 'ctest',
    [string]$ResultDir = 'out/verify'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path -Parent $PSScriptRoot
if (-not [IO.Path]::IsPathRooted($BuildDir)) { $BuildDir = Join-Path $root $BuildDir }
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path
if (-not [IO.Path]::IsPathRooted($ResultDir)) { $ResultDir = Join-Path $root $ResultDir }

$configFile = Join-Path $root 'local-config/db.json'
if ($Suite -ne 'Quick' -and -not (Test-Path -LiteralPath $configFile)) {
    throw 'Integration needs local-config/db.json for a disposable MySQL database with the project schema.'
}
if ((-not $QtBin -or -not $MySqlLib) -and (Test-Path -LiteralPath $configFile)) {
    $config = Get-Content -LiteralPath $configFile -Raw | ConvertFrom-Json
    if (-not $QtBin) { $QtBin = $config.qt_bin }
    if (-not $MySqlLib) { $MySqlLib = $config.mysql_lib }
}
$runtimePaths = foreach ($entry in @($QtBin, $MySqlLib, $RedisBin)) {
    if ($entry) { (Resolve-Path -LiteralPath $entry).Path }
}

$logs = Join-Path $ResultDir (Get-Date -Format 'yyyyMMdd-HHmmssfff')
New-Item -ItemType Directory -Path $logs | Out-Null
$logs = (Resolve-Path -LiteralPath $logs).Path
$results = [System.Collections.Generic.List[object]]::new()
$envBefore = @{}
foreach ($name in @('PATH', 'GAMENOTIFY_BUILD_DIR', 'QT_QPA_PLATFORM', 'QT_PLUGIN_PATH', 'PYTHONIOENCODING')) {
    $envBefore[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}

function Invoke-Check([string]$Name, [string]$Executable, [string[]]$Arguments) {
    $log = Join-Path $logs "$Name.log"
    $timer = [Diagnostics.Stopwatch]::StartNew()
    & $Executable @Arguments *> $log
    $code = $LASTEXITCODE
    $results.Add([ordered]@{name = $Name; exit_code = $code; elapsed_seconds = [Math]::Round($timer.Elapsed.TotalSeconds, 2); log = "$Name.log"})
    if ($code -eq 0) {
        Write-Output "PASS $Name"
    } else {
        Write-Output "FAIL $Name (exit $code, $log)"
    }
}

Push-Location -LiteralPath $root
try {
    $env:PATH = (@($runtimePaths) + @($envBefore['PATH'])) -join [IO.Path]::PathSeparator
    $env:GAMENOTIFY_BUILD_DIR = $BuildDir
    $env:PYTHONIOENCODING = 'utf-8'
    if ($QtBin) {
        $qtPlugins = Join-Path (Split-Path -Parent (Resolve-Path -LiteralPath $QtBin).Path) 'plugins'
        if (Test-Path -LiteralPath $qtPlugins) { $env:QT_PLUGIN_PATH = $qtPlugins }
    }
    if ($Suite -ne 'Integration') {
        $env:QT_QPA_PLATFORM = 'offscreen'
        Invoke-Check 'ctest' $CTest @('--test-dir', $BuildDir, '--output-on-failure', '--no-tests=error',
            '--output-junit', (Join-Path $logs 'ctest.xml'))
    }
    if ($Suite -ne 'Quick') {
        $env:QT_QPA_PLATFORM = 'windows'
        $suites = [ordered]@{
            protocol = 'stage2-server-integration.py'
            business = 'stage3-server-integration.py'
            redis = 'stage4-redis-integration.py'
            auth = 'stage5b-auth-integration.py'
            desktop = 'stage5c-desktop-integration.py'
            recovery = 'creation-recovery-integration.py'
            release = 'stage5d-release-integration.py'
            accounts = 'stage5e-account-flows-integration.py'
        }
        foreach ($name in $suites.Keys) {
            Invoke-Check $name $Python @('-u', (Join-Path $root ('tests/' + $suites[$name])))
        }
    }
} finally {
    Pop-Location
    foreach ($name in $envBefore.Keys) {
        $value = $envBefore[$name]
        if ($null -eq $value) {
            Remove-Item -LiteralPath "Env:$name" -ErrorAction SilentlyContinue
        } else {
            [Environment]::SetEnvironmentVariable($name, $value, 'Process')
        }
    }
    $summary = [ordered]@{suite = $Suite; build_directory = $BuildDir; results = $results.ToArray()}
    $summary | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $logs 'summary.json') -Encoding UTF8
}
Write-Output "Results: $logs"
if ($results | Where-Object { $_.exit_code -ne 0 }) { exit 1 }
