param(
    [ValidateSet('Install','Diagnose')][string]$Mode = 'Diagnose',
    [string]$ObsRoot = '',
    [switch]$Portable
)
$ErrorActionPreference = 'Stop'
$reportDir = Join-Path ([Environment]::GetFolderPath('Desktop')) ('mk-rank-diagnostics-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $reportDir -Force | Out-Null
Start-Transcript -Path (Join-Path $reportDir 'report.txt') | Out-Null
try {
    Write-Output 'mk-rank-sender v1.2.0 support report'
    Write-Output ('Mode: ' + $Mode)
    Write-Output ('Windows: ' + [Environment]::OSVersion.VersionString)
    Write-Output ('64-bit OS: ' + [Environment]::Is64BitOperatingSystem)
    $running = @(Get-Process obs64 -ErrorAction SilentlyContinue)
    $candidates = @()
    foreach ($proc in $running) {
        if ($proc.Path) { $candidates += Split-Path (Split-Path (Split-Path $proc.Path)) }
    }
    $candidates += "$env:ProgramFiles\obs-studio"
    $candidates = @($candidates | Select-Object -Unique | Where-Object { Test-Path (Join-Path $_ 'bin\64bit\obs64.exe') })
    if (!$ObsRoot) {
        if ($candidates.Count -eq 1) { $ObsRoot = $candidates[0] }
        else { $ObsRoot = Read-Host 'OBS install folder (contains bin and data folders)' }
    }
    $ObsRoot = (Resolve-Path -LiteralPath $ObsRoot).Path
    $exe = Join-Path $ObsRoot 'bin\64bit\obs64.exe'
    if (!(Test-Path -LiteralPath $exe)) { throw 'OBS bin\64bit\obs64.exe not found. Select the correct OBS folder.' }
    Write-Output ('OBS root: ' + $ObsRoot)
    Write-Output ('OBS version: ' + (Get-Item -LiteralPath $exe).VersionInfo.FileVersion)
    $pe = [IO.File]::ReadAllBytes($exe)
    $peOffset = [BitConverter]::ToInt32($pe, 60)
    $machine = [BitConverter]::ToUInt16($pe, $peOffset + 4)
    Write-Output ('OBS machine: 0x{0:X4}' -f $machine)
    if ($machine -ne 0x8664) { throw 'This package requires x64 OBS (not ARM64 or x86).' }
    if ((Test-Path (Join-Path $ObsRoot 'portable_mode.txt')) -or (Test-Path (Join-Path $ObsRoot 'config\obs-studio'))) { $Portable = $true }
    Write-Output ('Portable layout: ' + $Portable)
    $target = Join-Path $env:ProgramData 'obs-studio\plugins\mk-rank-sender'
    if ($Portable) { $target = Join-Path $ObsRoot 'data\obs-plugins\mk-rank-sender' }
    $dllTarget = Join-Path $target 'bin\64bit\mk-rank-sender.dll'
    $dataTarget = Join-Path $target 'data\templates.mkr'
    if ($Portable) {
        $dllTarget = Join-Path $ObsRoot 'obs-plugins\64bit\mk-rank-sender.dll'
        $dataTarget = Join-Path $target 'templates.mkr'
    }
    Write-Output ('DLL destination: ' + $dllTarget)
    Write-Output ('Template destination: ' + $dataTarget)
    $manifest = Get-Content (Join-Path $PSScriptRoot 'manifest.json') -Raw | ConvertFrom-Json
    $expectedDll = @($manifest.files | Where-Object { $_.path -eq 'bin\64bit\mk-rank-sender.dll' })[0].sha256
    if (Test-Path -LiteralPath $dllTarget) {
        if ((Get-FileHash -LiteralPath $dllTarget).Hash -ne $expectedDll) {
            Write-Warning 'Installed DLL differs from this v1.2 package. Install/update before checking the new logs.'
        }
    }
    if ($Mode -eq 'Install') {
        if ($running.Count) { throw 'Close OBS completely (including system tray) before installing. No files were changed.' }
        $manifest = Get-Content (Join-Path $PSScriptRoot 'manifest.json') -Raw | ConvertFrom-Json
        foreach ($entry in $manifest.files) {
            $source = Join-Path $PSScriptRoot $entry.path
            if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $entry.sha256) { throw ('Package hash mismatch: ' + $entry.path) }
        }
        $pairs = @(
            @{ Source = (Join-Path $PSScriptRoot 'bin\64bit\mk-rank-sender.dll'); Target = $dllTarget },
            @{ Source = (Join-Path $PSScriptRoot 'data\templates.mkr'); Target = $dataTarget }
        )
        foreach ($pair in $pairs) {
            New-Item -ItemType Directory -Force -Path (Split-Path $pair.Target) | Out-Null
            if (Test-Path -LiteralPath $pair.Target) {
                Copy-Item -LiteralPath $pair.Target -Destination ($pair.Target + '.backup-' + (Get-Date -Format yyyyMMddHHmmss))
            }
            Copy-Item -LiteralPath $pair.Source -Destination $pair.Target -Force
            Unblock-File -LiteralPath $pair.Target
            if ((Get-FileHash $pair.Source).Hash -ne (Get-FileHash $pair.Target).Hash) { throw 'Installed file verification failed.' }
        }
        Write-Output 'COPY VERIFIED. Start OBS normally, then run diagnose.bat to verify loading.'
    }
    $locations = @($dllTarget, (Join-Path $env:ProgramData 'obs-studio\plugins\mk-rank-sender\bin\64bit\mk-rank-sender.dll'), (Join-Path $ObsRoot 'obs-plugins\64bit\mk-rank-sender.dll')) | Select-Object -Unique
    foreach ($file in $locations) {
        if (Test-Path -LiteralPath $file) { Write-Output ('Plugin file: ' + $file); Get-FileHash -LiteralPath $file -Algorithm SHA256 | Format-List }
    }
    if (@($locations | Where-Object { Test-Path -LiteralPath $_ }).Count -gt 1) { Write-Warning 'Multiple plugin copies exist. Duplicate modules/dock IDs may prevent registration. Do not delete without checking the paths.' }
    if (!(Test-Path -LiteralPath $dataTarget)) { Write-Warning 'templates.mkr missing: recognition cannot start.' }
    foreach ($name in @('obs.dll','obs-frontend-api.dll','Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','MSVCP140.dll','VCRUNTIME140.dll','VCRUNTIME140_1.dll')) {
        $paths = @((Join-Path $ObsRoot ('bin\64bit\' + $name)), (Join-Path $env:windir ('System32\' + $name)))
        $found = @($paths | Where-Object { Test-Path -LiteralPath $_ })
        if (!$found.Count) { Write-Warning ('Dependency not found in OBS/System32: ' + $name) }
        foreach ($path in $found) { Write-Output ($name + ': ' + (Get-Item $path).VersionInfo.FileVersion + ' @ ' + $path) }
    }
    $logs = Join-Path $env:APPDATA 'obs-studio\logs'
    if ($Portable) { $logs = Join-Path $ObsRoot 'config\obs-studio\logs' }
    $latest = Get-ChildItem -LiteralPath $logs -Filter '*.txt' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($latest) {
        Write-Output ('OBS log: ' + $latest.Name + ' modified ' + $latest.LastWriteTime)
        $lines = @(Get-Content -LiteralPath $latest.FullName | Where-Object { $_ -match '\[mk-rank-sender\] (loaded|v1.2.0 post_load|dock )|Qt Version|OBS \d|safe.mode|Failed to load|LoadLibrary|not loaded|not compatible|Module.*not found' })
        # Only selected loader lines, never full OBS logs, tokens or screenshots.
        $lines = @($lines | ForEach-Object { ($_ -replace 'https?://\S+', '[URL REDACTED]') -replace '(?i)(token|authorization|webhook)\s*[:=]\s*\S+', '$1=[REDACTED]' })
        $lines | Set-Content (Join-Path $reportDir 'obs-loader-excerpt.txt') -Encoding UTF8
        if ((Get-Item -LiteralPath $dllTarget -ErrorAction SilentlyContinue).LastWriteTime -gt $latest.LastWriteTime) { Write-Warning 'OBS log is older than the installed DLL. Restart OBS and diagnose again.' }
        if ($lines -match 'dock registered successfully') { Write-Output 'DOCK REGISTERED: open OBS > Docks > 即時集計. If off-screen, use Docks > Reset UI.' }
        elseif ($lines -match 'loaded v1.2.0') { Write-Warning 'v1.2 loaded but dock registration success was not found. See excerpt.' }
        else { Write-Warning 'v1.2 load was NOT confirmed. Restart OBS outside Safe Mode; inspect loader excerpt, install path, architecture and dependencies.' }
    } else { Write-Warning 'No OBS log found for the selected installation. Start OBS and run diagnostics again.' }
    Write-Output 'If runtime DLLs are missing, use the Microsoft official x64 VC++ redistributable. Do not download random individual DLLs.'
    Write-Output ('Report folder: ' + $reportDir)
} catch {
    Write-Output ('FAILED: ' + $_.Exception.Message)
    Write-Output ('Report folder: ' + $reportDir)
    Stop-Transcript | Out-Null
    exit 1
}
Stop-Transcript | Out-Null
