param(
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    # Folder used as the game's working directory: on Windows SoH is portable and keeps
    # shipofharkinian.json, Save/ and logs/ there. Default keeps user data out of the build tree.
    [string]$DataDir = '',
    [switch]$NoBackup
)
. "$PSScriptRoot/common.ps1"

# CMake/DefaultCXX.cmake places binaries in <source>/x64/<Config>; keep the build-tree path as a fallback.
$exe = $null
foreach ($candidate in @((Join-Path $SourceRoot "x64/$Configuration/soh.exe"), (Join-Path $BuildRoot "soh/$Configuration/soh.exe"))) {
    if (Test-Path -LiteralPath $candidate) { $exe = Get-Item -LiteralPath $candidate; break }
}
if (-not $exe) { throw "soh.exe for $Configuration not found. Run scripts/build.ps1 -Configuration $Configuration first." }

if (-not $DataDir) { $DataDir = Join-Path $ProjectRoot 'runtime' }
New-Item -ItemType Directory -Force -Path $DataDir | Out-Null
$DataDir = (Resolve-Path -LiteralPath $DataDir).Path

foreach ($name in @('oot.o2r','soh.o2r')) {
    $source = Join-Path $BuildRoot "soh/$name"
    if (-not (Test-Path -LiteralPath $source)) { throw "Missing $source; run build.ps1." }
    Copy-Item -LiteralPath $source -Destination (Join-Path $DataDir $name) -Force
}
$controllerDb = Join-Path $BuildRoot 'gamecontrollerdb.txt'
if (Test-Path -LiteralPath $controllerDb) { Copy-Item -LiteralPath $controllerDb -Destination $DataDir -Force }

# Never touch saves silently: copy them aside before every launch.
$saveDir = Join-Path $DataDir 'Save'
if (-not $NoBackup -and (Test-Path -LiteralPath $saveDir) -and @(Get-ChildItem -LiteralPath $saveDir -File -Recurse).Count -gt 0) {
    $backup = Join-Path $ProjectRoot ("backups/save-{0}" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
    New-Item -ItemType Directory -Force -Path $backup | Out-Null
    Copy-Item -LiteralPath $saveDir -Destination $backup -Recurse -Force
    $config = Join-Path $DataDir 'shipofharkinian.json'
    if (Test-Path -LiteralPath $config) { Copy-Item -LiteralPath $config -Destination $backup -Force }
    Write-Host "Saves backed up to: $backup"
}

Write-Host "Launching: $($exe.FullName)"
Write-Host "Data folder (config, saves, logs): $DataDir"
Write-Host 'Use a disposable test save for verification.'
Start-Process -FilePath $exe.FullName -WorkingDirectory $DataDir
