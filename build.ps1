param([string]$ObsSource = "$PSScriptRoot\..\..\work\obs-sdk", [string]$ObsInstall = 'C:\Program Files\obs-studio', [string]$QtSdk = "$PSScriptRoot\..\..\work\qt6")
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio C++ x64 build tools are required.' }
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
$cmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$build = "$PSScriptRoot\build"
New-Item -ItemType Directory -Force -Path $build | Out-Null
if (!(Test-Path "$ObsSource\libobs\obs.h")) { throw 'OBS source checkout missing; see README.md.' }
foreach ($library in @('obs','obs-frontend-api')) {
if (!(Test-Path "$build\$library.lib")) {
    $exports = & dumpbin /nologo /exports "$ObsInstall\bin\64bit\$library.dll"
    if ($LASTEXITCODE) { throw 'dumpbin failed' }
    $symbols = @("LIBRARY $library.dll",'EXPORTS') + @($exports | ForEach-Object { if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+[0-9A-F]+\s+(\w+)(?:\s|$)') { $Matches[1] } })
    if ($symbols.Count -lt 30) { throw 'OBS exports not found' }
    # Generated linker metadata; derived from the installed DLL, not a hand-written ABI.
    [IO.File]::WriteAllLines("$build\$library.def",$symbols,[Text.Encoding]::ASCII)
    & lib /nologo "/def:$build\$library.def" /machine:x64 "/out:$build\$library.lib"
    if ($LASTEXITCODE) { throw 'Import library generation failed' }
}
}
& $cmake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64 "-DOBS_SOURCE_DIR=$ObsSource" "-DOBS_INSTALL_DIR=$ObsInstall" "-DQT_SDK=$QtSdk"
if ($LASTEXITCODE) { throw 'CMake configure failed' }
& $cmake --build $build --config Release --parallel 4
if ($LASTEXITCODE) { throw 'Build failed' }
& "$build\Release\rank-tool.exe" --self-test
if ($LASTEXITCODE) { throw 'Tests failed' }

$cmText = Get-Content -LiteralPath "$PSScriptRoot\CMakeLists.txt" -Raw
$version = if ($cmText -match 'project\(mk_rank_sender\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') { $Matches[1] } else { '1.3.1' }
$pkgName = "6v6-sokuji-dock-v$version"
$pkgRoot = "$PSScriptRoot\dist\$pkgName"
$dist = "$pkgRoot\mk-rank-sender"
if (Test-Path $pkgRoot) { Remove-Item -LiteralPath $pkgRoot -Recurse -Force }
New-Item -ItemType Directory -Force -Path "$dist\bin\64bit", "$dist\data" | Out-Null
Copy-Item -LiteralPath "$build\Release\mk-rank-sender.dll" -Destination "$dist\bin\64bit\mk-rank-sender.dll" -Force
Copy-Item -LiteralPath "$PSScriptRoot\data\templates.mkr" -Destination "$dist\data\templates.mkr" -Force
foreach ($extra in @('install.bat', 'update.bat', 'support.ps1', 'INSTALL.txt', 'README.txt')) {
    if (Test-Path "$PSScriptRoot\$extra") {
        Copy-Item -LiteralPath "$PSScriptRoot\$extra" -Destination "$pkgRoot\$extra" -Force
    }
}
$zipPath = "$PSScriptRoot\dist\$pkgName.zip"
if (Test-Path $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
Compress-Archive -Path "$pkgRoot\*" -DestinationPath $zipPath
Write-Output "Dist package created at $zipPath"

