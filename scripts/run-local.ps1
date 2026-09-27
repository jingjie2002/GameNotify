param(
    [Parameter(Mandatory = $true, Position = 0)]
    [ValidateSet('db-check', 'create', 'get', 'cancel', 'inbox', 'run-due')]
    [string]$Command,

    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$CommandArguments
)

$root = Split-Path -Parent $PSScriptRoot
$configPath = Join-Path $root 'local-config/db.json'
$exePath = Join-Path $root 'build-ninja/gamenotify_cli.exe'
if (-not (Test-Path -LiteralPath $configPath)) {
    throw "Create local-config/db.json from db/local-config.example.json, then set the local database credentials."
}
if (-not (Test-Path -LiteralPath $exePath)) {
    throw "Build gamenotify_cli first; see README.md."
}

$config = Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json
if (-not $config.db_user -or $config.db_password -eq 'REPLACE_LOCALLY') {
    throw "Set db_user and db_password in local-config/db.json."
}
$env:GAMENOTIFY_DB_USER = [string]$config.db_user
$env:GAMENOTIFY_DB_PASSWORD = [string]$config.db_password
$env:GAMENOTIFY_DB_HOST = [string]$config.db_host
$env:GAMENOTIFY_DB_PORT = [string]$config.db_port
$env:GAMENOTIFY_DB_NAME = [string]$config.db_name
$env:PATH = ([string]$config.qt_bin) + ';' + ([string]$config.mysql_lib) + ';' + $env:PATH

& $exePath $Command @CommandArguments
exit $LASTEXITCODE
