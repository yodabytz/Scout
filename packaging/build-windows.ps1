param(
    [string]$QtRoot = 'C:\Qt\6.8.3\mingw_64',
    [string]$CompilerRoot = 'C:\Qt\Tools\mingw1310_64',
    [string]$ArchiveRoot = 'C:\msys64\mingw64',
    [string]$InnoCompiler = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$source = Split-Path $PSScriptRoot -Parent
$build = Join-Path $source 'build-windows'
$package = Join-Path $build 'package\Scout'
$output = Join-Path $build 'installer-output'
$env:Path = "$QtRoot\bin;$CompilerRoot\bin;$ArchiveRoot\bin;C:\Program Files\CMake\bin;$env:LOCALAPPDATA\Microsoft\WinGet\Links;" + $env:Path
function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed with exit code $LASTEXITCODE" }
}
$runnerOption = @()
if ($env:SCOUT_PREBUILT_RUNNER_DIR) { $runnerOption = @("-DSCOUT_PREBUILT_RUNNER_DIR=$env:SCOUT_PREBUILT_RUNNER_DIR") }
Invoke-Checked 'cmake' (@('-S', $source, '-B', $build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_PREFIX_PATH=$QtRoot;$ArchiveRoot") + $runnerOption)
Invoke-Checked 'cmake' @('--build', $build, '--parallel', '2')
Invoke-Checked 'ctest' @('--test-dir', $build, '--output-on-failure')
$header = Get-Content (Join-Path $build 'generated\scout_version.h') -Raw
if ($header -notmatch '#define SCOUT_VERSION_STRING "([0-9]+\.[0-9]+\.[0-9]+)"') { throw 'Missing build version' }
$version = $Matches[1]
# Only clear the generated package folder inside this build, never an installed app.
if (Test-Path $package) { Remove-Item -Recurse -Force $package }
New-Item -ItemType Directory -Force -Path $package,$output | Out-Null
foreach ($file in 'scout.exe','scout-plugin-runner.exe','scout-plugin-engine.wasm') { Copy-Item (Join-Path $build $file) $package }
Copy-Item (Join-Path $build 'dictionaries') $package -Recurse
Copy-Item (Join-Path $source 'assets\licenses') $package -Recurse
Invoke-Checked "$QtRoot\bin\windeployqt.exe" @('--release','--compiler-runtime','--no-translations', (Join-Path $package 'scout.exe'))
# Scout stores its library with SQLite. Deploy only its Qt SQL driver.
Get-ChildItem (Join-Path $package 'sqldrivers') -Filter '*.dll' |
    Where-Object { $_.Name -ne 'qsqlite.dll' } |
    Remove-Item
# Include libarchive and its non-system dependencies from the matching MinGW kit.
$objdump = Join-Path $CompilerRoot 'bin\objdump.exe'
$pending = [System.Collections.Generic.Queue[string]]::new()
$pending.Enqueue((Join-Path $package 'scout.exe'))
$seen = @{}
while ($pending.Count -gt 0) {
    $binary = $pending.Dequeue()
    foreach ($line in (& $objdump -p $binary)) {
        if ($line -notmatch '^\s*DLL Name:\s*(.+?)\s*$') { continue }
        $dll = $Matches[1]
        $sourceDll = Join-Path "$ArchiveRoot\bin" $dll
        if ($seen.ContainsKey($dll) -or !(Test-Path $sourceDll)) { continue }
        $seen[$dll] = $true
        $destination = Join-Path $package $dll
        if (!(Test-Path $destination)) { Copy-Item $sourceDll $destination }
        $pending.Enqueue($destination)
    }
}
$licenses = Join-Path $package 'licenses\qt-translations'
New-Item -ItemType Directory -Force -Path $licenses | Out-Null
Copy-Item (Join-Path $source 'translations\qt\COPYRIGHT'),(Join-Path $source 'translations\qt\LICENSE.GPL3') $licenses
Copy-Item (Join-Path $source 'README.md') $package
foreach ($required in @('platforms\qwindows.dll','sqldrivers\qsqlite.dll','Qt6Core.dll','Qt6Network.dll','Qt6Widgets.dll','Qt6Sql.dll')) {
    if (-not (Test-Path (Join-Path $package $required))) { throw "Missing runtime: $required" }
}
Invoke-Checked $InnoCompiler @("/DAppVersion=$version", "/DPackageDir=$package", "/DInstallerOutputDir=$output", (Join-Path $source 'installer\Scout.iss'))
$installer = Join-Path $output "Scout-$version-Setup.exe"
if (-not (Test-Path $installer)) { throw 'Installer was not created' }
$actual = (Get-Item (Join-Path $package 'scout.exe')).VersionInfo.ProductVersion
if ($actual -ne $version) { throw "Incorrect executable version: $actual" }
Get-FileHash -Algorithm SHA256 $installer | Format-List
Write-Output "INSTALLER=$installer"
