param(
    [ValidateRange(1, 65535)]
    [int]$Port = 45832
)

$root = Split-Path -Parent $PSScriptRoot
$configPath = Join-Path $root 'local-config/db.json'
$exePath = Join-Path $root 'build-ninja/gamenotify_server.exe'
if (-not (Test-Path -LiteralPath $configPath)) {
    throw 'Create local-config/db.json from db/local-config.example.json first.'
}
if (-not (Test-Path -LiteralPath $exePath)) {
    throw 'Build gamenotify_server first; see README.md.'
}

$config = Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json
if (-not $config.db_user -or $config.db_password -eq 'REPLACE_LOCALLY') {
    throw 'Set the dedicated database account in local-config/db.json.'
}
$env:GAMENOTIFY_DB_USER = [string]$config.db_user
$env:GAMENOTIFY_DB_PASSWORD = [string]$config.db_password
$env:GAMENOTIFY_DB_HOST = [string]$config.db_host
$env:GAMENOTIFY_DB_PORT = [string]$config.db_port
$env:GAMENOTIFY_DB_NAME = [string]$config.db_name
$env:PATH = ([string]$config.qt_bin) + ';' + ([string]$config.mysql_lib) + ';' + $env:PATH

& $exePath $Port
exit $LASTEXITCODE
