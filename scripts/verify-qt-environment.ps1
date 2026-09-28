param(
    [string]$QtRoot = '',
    [switch]$CleanBuild
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$dependency = Get-Content -LiteralPath (Join-Path $root 'tools/qt-environment-dependency.json') -Raw | ConvertFrom-Json
if (-not $QtRoot) {
    $localConfig = Join-Path $root 'local-config/db.json'
    if (Test-Path -LiteralPath $localConfig) {
        $config = Get-Content -LiteralPath $localConfig -Raw | ConvertFrom-Json
        if ($config.qt_bin) { $QtRoot = Split-Path -Parent ([string]$config.qt_bin) }
    }
}
if (-not $QtRoot) { throw 'Pass -QtRoot or configure qt_bin in local-config/db.json.' }
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).Path
$qtBin = Join-Path $QtRoot 'bin'
$qmake = Join-Path $qtBin 'qmake.exe'
$windeployqt = Join-Path $qtBin 'windeployqt.exe'
foreach ($tool in @($qmake, $windeployqt)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "Missing Qt tool: $tool" }
}
$qtVersion = [string](& $qmake -query QT_VERSION)
if ($LASTEXITCODE -ne 0) { throw 'qmake version query failed.' }
$privateHeader = Join-Path $QtRoot "include/qt/QtWidgets/$qtVersion/QtWidgets/private/qwidget_p.h"
if (-not (Test-Path -LiteralPath $privateHeader)) {
    $privateHeader = Join-Path $QtRoot "include/QtWidgets/$qtVersion/QtWidgets/private/qwidget_p.h"
}
if (-not (Test-Path -LiteralPath $privateHeader)) { throw 'The selected Qt SDK lacks Widgets private headers.' }

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vsInstall = [string](& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
if (-not $vsInstall) { throw 'VS 2022 C++ tools were not found.' }
$vcvars = Join-Path $vsInstall 'VC/Auxiliary/Build/vcvars64.bat'
$msvcEnvironment = & $env:ComSpec /d /c ('call "' + $vcvars + '" >nul && set')
if ($LASTEXITCODE -ne 0) { throw 'MSVC environment initialization failed.' }
foreach ($line in $msvcEnvironment) {
    if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process') }
}
$cmake = Join-Path $vsInstall 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
$ninja = Join-Path $vsInstall 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
$dumpbin = Join-Path $env:VCToolsInstallDir 'bin/Hostx64/x64/dumpbin.exe'
$env:PATH = $qtBin + ';' + $env:PATH
$env:VSLANG = '1033'

$dependencyDir = Join-Path $root 'out/dependencies'
$sourceDir = Join-Path $dependencyDir ('ElaWidgetTools-' + $dependency.commit)
$archive = Join-Path $dependencyDir 'ela-source.zip'
$buildDir = [IO.Path]::GetFullPath((Join-Path $root 'out/build/ela-release'))
$previewDir = Join-Path $root 'out/previews/ela-components'
$qaDir = Join-Path $root 'out/build/qt-environment-qa'
if (-not $buildDir.StartsWith($root + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Build directory must remain within the workspace.'
}
foreach ($directory in @($dependencyDir, $buildDir, $previewDir, $qaDir)) {
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
}
if (-not (Test-Path -LiteralPath $archive)) {
    Invoke-WebRequest -Uri $dependency.archive_url -OutFile $archive -TimeoutSec 120
}
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $dependency.archive_sha256) {
    throw 'The downloaded Ela archive does not match the recorded checksum.'
}
if (-not (Test-Path -LiteralPath (Join-Path $sourceDir 'CMakeLists.txt'))) {
    Expand-Archive -LiteralPath $archive -DestinationPath $dependencyDir -Force
}
# Attach an opt-in probe; ordinary example startup and pages remain upstream code.
$mainPath = Join-Path $sourceDir 'ElaWidgetToolsExample/main.cpp'
$mainText = [IO.File]::ReadAllText($mainPath)
$probeInclude = '#include "../../../../tools/qt-environment-probe.h"'
if (-not $mainText.Contains($probeInclude)) {
    if (-not $mainText.Contains('#include "mainwindow.h"')) { throw 'Unexpected upstream example entry.' }
    $mainText = $mainText.Replace('#include "mainwindow.h"', ('#include "mainwindow.h"' + [Environment]::NewLine + $probeInclude))
    [IO.File]::WriteAllText($mainPath, $mainText, (New-Object Text.UTF8Encoding($false)))
}

$asciiDrive = $null
try {
    # Qt 5 moc needs ASCII include paths for the property's macro definitions.
    foreach ($letter in @('R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z')) {
        if (-not (Test-Path -LiteralPath ($letter + ':\'))) { $asciiDrive = $letter + ':'; break }
    }
    if (-not $asciiDrive) { throw 'No free temporary drive letter for the Qt 5 moc workaround.' }
    & subst.exe $asciiDrive $root
    if ($LASTEXITCODE -ne 0) { $asciiDrive = $null; throw 'Temporary workspace alias failed.' }
    $aliasSource = "$asciiDrive/out/dependencies/ElaWidgetTools-$($dependency.commit)"
    $includeDirs = @('ElaWidgetTools', 'ElaWidgetTools/private', 'ElaWidgetTools/Development',
        'ElaWidgetTools/Development/Command', 'ElaWidgetToolsExample',
        'ElaWidgetToolsExample/ExamplePage', 'ElaWidgetToolsExample/ModelView')
    $mocOptions = ($includeDirs | ForEach-Object { "-I$aliasSource/$_" }) -join ';'
    & $cmake -S $sourceDir -B $buildDir -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QtRoot" "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_AUTOMOC_MOC_OPTIONS=$mocOptions"
    if ($LASTEXITCODE -ne 0) { throw 'Ela CMake configuration failed.' }
    foreach ($relative in @('ElaWidgetTools/ElaWidgetTools_autogen/mocs_compilation.cpp',
        'ElaWidgetToolsExample/ElaWidgetToolsExample_autogen/mocs_compilation.cpp')) {
        $generatedCpp = Join-Path $buildDir $relative
        if (Test-Path -LiteralPath $generatedCpp) { [IO.File]::SetLastWriteTimeUtc($generatedCpp, [DateTime]::UtcNow) }
    }
    $buildArgs = @('--build', $buildDir, '--parallel', '4')
    if ($CleanBuild) { $buildArgs += '--clean-first' }
    $buildLog = Join-Path $buildDir 'environment-build.log'
    & $cmake @buildArgs *> $buildLog
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $buildLog -Tail 25; throw 'Ela build failed; see environment-build.log.' }
    Write-Output "Release build passed (Qt $qtVersion)."
    Copy-Item -LiteralPath (Join-Path $buildDir 'ElaWidgetToolsExample/ElaWidgetToolsExample.exe') -Destination $previewDir -Force
    Copy-Item -LiteralPath (Join-Path $buildDir 'ElaWidgetTools/ElaWidgetTools.dll') -Destination $previewDir -Force
    Copy-Item -LiteralPath (Join-Path $sourceDir 'LICENSE') -Destination (Join-Path $previewDir 'LICENSE-ElaWidgetTools.txt') -Force
    $deployLog = Join-Path $buildDir 'environment-deploy.log'
    & $windeployqt "$asciiDrive/out/previews/ela-components/ElaWidgetToolsExample.exe" --release --no-translations --no-compiler-runtime --no-opengl-sw --verbose 1 *> $deployLog
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $deployLog -Tail 25; throw 'Qt deployment failed.' }
    $corePresent = $false
    foreach ($required in @('Qt5Core_conda.dll', 'Qt5Core.dll')) {
        if (Test-Path -LiteralPath (Join-Path $previewDir $required)) { $corePresent = $true; break }
    }
    if (-not $corePresent -or -not (Test-Path -LiteralPath (Join-Path $previewDir 'platforms/qwindows.dll'))) {
        throw 'Qt deployment did not collect the core library and Windows platform plugin.'
    }
    $crtRoot = Get-ChildItem -LiteralPath (Join-Path $vsInstall 'VC/Redist/MSVC') -Directory -Filter '14.*' | Sort-Object Name -Descending | Select-Object -First 1
    Get-ChildItem -LiteralPath (Join-Path $crtRoot.FullName 'x64/Microsoft.VC143.CRT') -Filter '*.dll' | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination $previewDir -Force
    }
    # Conda Qt has additional native imports beyond windeployqt's Qt module list.
    $queue = New-Object 'System.Collections.Generic.Queue[string]'
    Get-ChildItem -LiteralPath $previewDir -Recurse -File | Where-Object { $_.Extension -in '.exe', '.dll' } | ForEach-Object { $queue.Enqueue($_.FullName) }
    $visited = @{}
    while ($queue.Count -gt 0) {
        $binary = $queue.Dequeue()
        if ($visited.ContainsKey($binary)) { continue }
        $visited[$binary] = $true
        $imports = & $dumpbin /nologo /dependents $binary
        if ($LASTEXITCODE -ne 0) { throw "Dependency scan failed: $binary" }
        foreach ($line in $imports) {
            if ($line -notmatch '^\s+([^\s]+\.dll)\s*$') { continue }
            $dll = $Matches[1]
            if ($dll -match '^(api-ms-|ext-ms-)') { continue }
            $destination = Join-Path $previewDir $dll
            if (Test-Path -LiteralPath $destination) { continue }
            if (Test-Path -LiteralPath (Join-Path "$env:SystemRoot/System32" $dll)) { continue }
            $source = Join-Path $qtBin $dll
            if (-not (Test-Path -LiteralPath $source)) { throw "Unresolved runtime dependency: $dll" }
            Copy-Item -LiteralPath $source -Destination $destination -Force
            $queue.Enqueue($destination)
        }
    }
    [IO.File]::WriteAllText((Join-Path $previewDir 'qt.conf'), "[Paths]`nPrefix=.`nPlugins=.`n", (New-Object Text.UTF8Encoding($false)))
}
finally {
    if ($asciiDrive) { & subst.exe $asciiDrive /D }
}

$startInfo = New-Object Diagnostics.ProcessStartInfo
$startInfo.FileName = Join-Path $previewDir 'ElaWidgetToolsExample.exe'
$startInfo.WorkingDirectory = $previewDir
$startInfo.UseShellExecute = $false
$startInfo.CreateNoWindow = $true
$startInfo.WindowStyle = [Diagnostics.ProcessWindowStyle]::Hidden
$startInfo.Arguments = '--environment-check "' + $qaDir + '"'
$startInfo.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
foreach ($name in @('QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QML2_IMPORT_PATH', 'QTDIR', 'QT_QPA_PLATFORM', 'QT_QPA_PLATFORMTHEME')) {
    $startInfo.EnvironmentVariables.Remove($name)
}
$startInfo.EnvironmentVariables['QT_QPA_PLATFORM'] = 'windows'
$process = [Diagnostics.Process]::Start($startInfo)
if (-not $process.WaitForExit(30000)) { $process.Kill(); throw 'Runtime probe exceeded 30 seconds.' }
if ($process.ExitCode -ne 0) { throw "Runtime probe failed with exit code $($process.ExitCode)." }
$report = Get-Content -LiteralPath (Join-Path $qaDir 'runtime.json') -Raw | ConvertFrom-Json
if (-not $report.passed -or @($report.checks).Count -ne 8) { throw 'Runtime probe did not pass all 8 checks.' }
Write-Output 'Clean-PATH Windows runtime checks: 8/8 passed; exit 0.'
Write-Output ('Example: ' + $startInfo.FileName)
Write-Output ('Evidence: ' + $qaDir)
