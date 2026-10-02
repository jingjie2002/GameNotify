param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('create', 'reset-password', 'enable', 'disable')]
    [string]$Command,
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^[a-z][a-z0-9_]{2,31}$')]
    [string]$Username,
    [ValidateSet('admin', 'player')]
    [string]$Role,
    [string]$DisplayName,
    [UInt64]$PlayerId
)

$taskRoot = Split-Path -Parent $PSScriptRoot
$taskExe = Join-Path $taskRoot 'service/gamenotify_accounts.exe'
$taskPackaged = Test-Path -LiteralPath $taskExe
if (-not $taskPackaged) { $taskExe = Join-Path $taskRoot 'build-ninja/gamenotify_accounts.exe' }
$taskConfigFile = if ($taskPackaged) { 'service/config/db.json' } else { 'local-config/db.json' }
$taskConfig = Get-Content -LiteralPath (Join-Path $taskRoot $taskConfigFile) -Raw -Encoding UTF8 | ConvertFrom-Json
if (-not (Test-Path -LiteralPath $taskExe)) { throw 'Build gamenotify_accounts first.' }
if ($Command -eq 'create' -and (-not $Role -or -not $DisplayName -or ($Role -eq 'player' -and -not $PlayerId) -or ($Role -eq 'admin' -and $PlayerId))) {
    throw 'Create needs Role and DisplayName; only a player account needs PlayerId.'
}
$taskEnvNames = @('GAMENOTIFY_DB_USER','GAMENOTIFY_DB_PASSWORD','GAMENOTIFY_DB_HOST','GAMENOTIFY_DB_PORT','GAMENOTIFY_DB_NAME','GAMENOTIFY_ACCOUNT_PASSWORD','PATH')
$taskPrevious = @{}
foreach ($taskName in $taskEnvNames) { $taskPrevious[$taskName] = [Environment]::GetEnvironmentVariable($taskName, 'Process') }
$taskSecret = $null
$taskBstr = [IntPtr]::Zero
try {
    $env:GAMENOTIFY_DB_USER = [string]$taskConfig.db_user
    $env:GAMENOTIFY_DB_PASSWORD = [string]$taskConfig.db_password
    $env:GAMENOTIFY_DB_HOST = [string]$taskConfig.db_host
    $env:GAMENOTIFY_DB_PORT = [string]$taskConfig.db_port
    $env:GAMENOTIFY_DB_NAME = [string]$taskConfig.db_name
    $env:PATH = if ($taskPackaged) { $taskRoot + ';' + (Join-Path $taskRoot 'service') + ';' + $env:PATH } else { ([string]$taskConfig.qt_bin) + ';' + ([string]$taskConfig.mysql_lib) + ';' + $env:PATH }
    $taskArguments = @($Command, '--username', $Username)
    if ($Command -eq 'create') {
        $taskArguments += @('--role', $Role, '--display-name', $DisplayName)
        if ($Role -eq 'player') { $taskArguments += @('--player-id', [string]$PlayerId) }
    }
    if ($Command -eq 'create' -or $Command -eq 'reset-password') {
        $taskSecret = Read-Host '应用账号密码（6—256 个字符）' -AsSecureString
        $taskBstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($taskSecret)
        $env:GAMENOTIFY_ACCOUNT_PASSWORD = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($taskBstr)
    }
    & $taskExe @taskArguments
    if ($LASTEXITCODE -ne 0) { throw 'Account command failed; see the error above.' }
} finally {
    if ($taskBstr -ne [IntPtr]::Zero) { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($taskBstr) }
    if ($taskSecret) { $taskSecret.Dispose() }
    foreach ($taskName in $taskEnvNames) { [Environment]::SetEnvironmentVariable($taskName, $taskPrevious[$taskName], 'Process') }
}
