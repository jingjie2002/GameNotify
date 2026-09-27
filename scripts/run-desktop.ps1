param(
    [ValidateRange(1, 65535)]
    [int]$Port = 45832
)

$root = Split-Path -Parent $PSScriptRoot
$configPath = Join-Path $root 'local-config/db.json'
$exePath = Join-Path $root 'build-ninja/gamenotify_desktop.exe'
if (-not (Test-Path -LiteralPath $configPath)) {
    throw 'Create local-config/db.json from db/local-config.example.json first.'
}
if (-not (Test-Path -LiteralPath $exePath)) {
    throw 'Build gamenotify_desktop first; see README.md.'
}

$config = Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json
if (-not $config.qt_bin -or -not (Test-Path -LiteralPath $config.qt_bin)) {
    throw 'Set qt_bin to an existing Qt bin directory in local-config/db.json.'
}
$env:PATH = ([string]$config.qt_bin) + ';' + $env:PATH
& $exePath $Port
exit $LASTEXITCODE
