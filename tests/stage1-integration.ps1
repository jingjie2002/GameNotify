$root = Split-Path -Parent $PSScriptRoot
$configPath = Join-Path $root 'local-config/db.json'
$exePath = Join-Path $root 'build-ninja/gamenotify_cli.exe'
if (-not (Test-Path -LiteralPath $configPath)) {
    throw 'Stage 1 integration requires local-config/db.json; see docs/STAGE-1-SETUP.md.'
}
if (-not (Test-Path -LiteralPath $exePath)) {
    throw 'Build gamenotify_cli before running the integration test.'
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

function Invoke-Cli([string[]]$CliArgs) {
    $output = (& $exePath @CliArgs | Out-String)
    if (-not $output.Trim()) { throw "CLI returned no JSON for $($CliArgs[0])." }
    return $output | ConvertFrom-Json
}
function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}
function Save-Request([string]$Path, [string]$RequestId, [string]$When, [string]$Body, [long[]]$Players) {
    [ordered]@{
        request_id = $RequestId
        title = '阶段一集成验证'
        body = $Body
        execute_at = $When
        player_ids = $Players
    } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $Path -Encoding utf8
}

$check = Invoke-Cli @('db-check')
Assert-True ($check.mysql_select_1 -eq $true) 'Authenticated SELECT 1 failed.'

$tempFiles = @()
try {
    $whenDue = (Get-Date).ToUniversalTime().AddSeconds(-5).ToString('yyyy-MM-ddTHH:mm:ss.fffZ')
    $requestId = [guid]::NewGuid().ToString()
    $requestPath = Join-Path $env:TEMP ("gamenotify-$requestId.json")
    $tempFiles += $requestPath
    Save-Request $requestPath $requestId $whenDue '投递去重验证' @(1001, 1002)

    $created = Invoke-Cli @('create', $requestPath)
    Assert-True ($created.duplicate_request -eq $false) 'New request was not created.'
    $repeated = Invoke-Cli @('create', $requestPath)
    Assert-True ($repeated.duplicate_request -eq $true -and $repeated.id -eq $created.id) 'Create idempotency failed.'

    Save-Request $requestPath $requestId $whenDue '同 ID 不同正文' @(1001, 1002)
    $conflict = Invoke-Cli @('create', $requestPath)
    Assert-True ($conflict.code -eq 'REQUEST_CONFLICT') "Conflicting request ID response: $($conflict | ConvertTo-Json -Compress)"

    $firstRun = Invoke-Cli @('run-due')
    $finished = Invoke-Cli @('get', [string]$created.id)
    Assert-True ($finished.status -eq 'succeeded') 'Due notice was not delivered.'
    $cancelFinished = Invoke-Cli @('cancel', [string]$created.id)
    Assert-True ($cancelFinished.code -eq 'NOT_CANCELABLE') 'Succeeded notice remained cancelable.'
    $inboxBefore = Invoke-Cli @('inbox', '1001')
    $firstCount = @($inboxBefore.messages | Where-Object notice_id -eq $created.id).Count
    Assert-True ($firstCount -eq 1) 'Expected exactly one inbox row after first delivery.'
    $secondRun = Invoke-Cli @('run-due')
    $inboxAfter = Invoke-Cli @('inbox', '1001')
    $secondCount = @($inboxAfter.messages | Where-Object notice_id -eq $created.id).Count
    Assert-True ($secondCount -eq 1) 'Repeated scheduler run duplicated inbox delivery.'

    $unknownId = [guid]::NewGuid().ToString()
    $unknownPath = Join-Path $env:TEMP ("gamenotify-$unknownId.json")
    $tempFiles += $unknownPath
    Save-Request $unknownPath $unknownId $whenDue '未知玩家回滚' @(1001, 999999999)
    $unknown = Invoke-Cli @('create', $unknownPath)
    Assert-True ($unknown.code -eq 'UNKNOWN_PLAYER') "Unknown player response: $($unknown | ConvertTo-Json -Compress)"
    Save-Request $unknownPath $unknownId $whenDue '未知玩家回滚' @(1001)
    $afterRollback = Invoke-Cli @('create', $unknownPath)
    Assert-True ($afterRollback.duplicate_request -eq $false) 'Failed create left a request ID behind.'

    $futureId = [guid]::NewGuid().ToString()
    $futurePath = Join-Path $env:TEMP ("gamenotify-$futureId.json")
    $tempFiles += $futurePath
    $futureTime = (Get-Date).ToUniversalTime().AddDays(1).ToString('yyyy-MM-ddTHH:mm:ss.fffZ')
    Save-Request $futurePath $futureId $futureTime '取消验证' @(1001)
    $future = Invoke-Cli @('create', $futurePath)
    $canceled = Invoke-Cli @('cancel', [string]$future.id)
    Assert-True ($canceled.status -eq 'canceled') 'Scheduled notice was not canceled.'
    $cancelAgain = Invoke-Cli @('cancel', [string]$future.id)
    Assert-True ($cancelAgain.code -eq 'NOT_CANCELABLE') 'Canceled notice was canceled twice.'

    $raceId = [guid]::NewGuid().ToString()
    $racePath = Join-Path $env:TEMP ("gamenotify-$raceId.json")
    $tempFiles += $racePath
    Save-Request $racePath $raceId $whenDue '取消与领取竞争' @(1001)
    $raceNotice = Invoke-Cli @('create', $racePath)
    $cancelOut = Join-Path $env:TEMP ("gamenotify-$raceId-cancel.out")
    $cancelErr = Join-Path $env:TEMP ("gamenotify-$raceId-cancel.err")
    $runOut = Join-Path $env:TEMP ("gamenotify-$raceId-run.out")
    $runErr = Join-Path $env:TEMP ("gamenotify-$raceId-run.err")
    $tempFiles += @($cancelOut, $cancelErr, $runOut, $runErr)
    $cancelProcess = Start-Process -FilePath $exePath -ArgumentList @('cancel', [string]$raceNotice.id) `
        -RedirectStandardOutput $cancelOut -RedirectStandardError $cancelErr -WindowStyle Hidden -PassThru
    $runProcess = Start-Process -FilePath $exePath -ArgumentList @('run-due') `
        -RedirectStandardOutput $runOut -RedirectStandardError $runErr -WindowStyle Hidden -PassThru
    Assert-True ($cancelProcess.WaitForExit(15000) -and $runProcess.WaitForExit(15000)) `
        'Concurrent cancel/run-due did not finish within 15 seconds.'
    $raceFinal = Invoke-Cli @('get', [string]$raceNotice.id)
    $raceInbox = Invoke-Cli @('inbox', '1001')
    $raceMailCount = @($raceInbox.messages | Where-Object notice_id -eq $raceNotice.id).Count
    Assert-True (($raceFinal.status -eq 'canceled' -and $raceMailCount -eq 0) -or `
                 ($raceFinal.status -eq 'succeeded' -and $raceMailCount -eq 1)) `
        "Cancel/claim race broke atomic outcome: status=$($raceFinal.status), inbox=$raceMailCount"

    Write-Output "PASS stage 1 MySQL integration: idempotency, conflict, rollback, delivery, deduplication, cancel, cancel/claim race"
    Write-Output "Evidence notice IDs: delivered=$($created.id), recovered_create=$($afterRollback.id), canceled=$($future.id), raced=$($raceNotice.id)"
} finally {
    foreach ($path in $tempFiles) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Force }
    }
}
