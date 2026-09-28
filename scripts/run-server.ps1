param(
    [ValidateRange(1, 65535)]
    [int]$Port = 45832,
    [ValidateSet('redis', 'mysql')]
    [string]$SchedulerMode = 'redis'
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
$env:GAMENOTIFY_SCHEDULER = $SchedulerMode
$env:GAMENOTIFY_REDIS_HOST = if ($config.redis_host) { [string]$config.redis_host } else { '127.0.0.1' }
$env:GAMENOTIFY_REDIS_PORT = if ($config.redis_port) { [string]$config.redis_port } else { '6379' }
$env:GAMENOTIFY_REDIS_DB = if ($null -ne $config.redis_db) { [string]$config.redis_db } else { '0' }
$env:GAMENOTIFY_REDIS_PASSWORD = [string]$config.redis_password
$env:PATH = ([string]$config.qt_bin) + ';' + ([string]$config.mysql_lib) + ';' + $env:PATH

& $exePath $Port
exit $LASTEXITCODE
