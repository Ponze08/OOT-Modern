param(
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [ValidateRange(1,32)][int]$Jobs = [Math]::Max(4, [Math]::Min(12, [int]$env:NUMBER_OF_PROCESSORS / 2)),
    [switch]$ReextractAssets
)
. "$PSScriptRoot/common.ps1"
$cmake = Require-Tool 'cmake'
Assert-Rom
$running = @(Get-Process -Name 'soh' -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq (Join-Path $SourceRoot "x64\$Configuration\soh.exe") })
if ($running.Count -gt 0) { throw 'The game is open: close it before building.' }
$logs = Join-Path $ProjectRoot 'logs'
New-Item -ItemType Directory -Force -Path $logs | Out-Null
$logPath = Join-Path $logs ("build-{0}-{1}.log" -f $Configuration,(Get-Date -Format 'yyyyMMdd-HHmmss'))
Start-Transcript -Path $logPath | Out-Null
try {
    # The project folder may have been moved or renamed since the last build
    $python = Get-Command 'python' -ErrorAction SilentlyContinue
    if ($python) { Invoke-Checked $python.Source @('-I',(Join-Path $PSScriptRoot 'relocate-build.py')) }
    # A compile stopped by the antivirus leaves a source that is not compiled again when its headers change
    $checkObjects = {
        if ($python) { Invoke-Checked $python.Source @('-I',(Join-Path $PSScriptRoot 'check-dependencies.py'),'--config',$Configuration) }
    }
    Invoke-Checked $cmake @('-S',$SourceRoot,'-B',$BuildRoot,'-G','Visual Studio 17 2022','-T','v143','-A','x64',"-DSOH_ROM_PATH:STRING=$RomPath")
    & $checkObjects
    Invoke-Build $cmake @('--build',$BuildRoot,'--config',$Configuration,'--target','GenerateSohOtr','--parallel',"$Jobs") $checkObjects
    # Every link copies about 20,000 asset description files next to the game, twice. With an antivirus that takes much
    # longer than the build itself, so it is skipped while the files are the ones copied last time (-ReextractAssets
    # copies them again).
    $arguments = @('--build',$BuildRoot,'--config',$Configuration,'--parallel',"$Jobs")
    $mark = Join-Path $BuildRoot "soh/assets-copied-$Configuration.txt"
    $assets = if (Get-Command 'git' -ErrorAction SilentlyContinue) { & git -C $SourceRoot rev-parse 'HEAD:soh/assets/yml' } else { $null }
    $copied = -not $ReextractAssets -and $assets -and (Test-Path -LiteralPath $mark) -and
        ((Get-Content -LiteralPath $mark -TotalCount 1) -eq $assets) -and
        (Test-Path -LiteralPath (Join-Path $BuildRoot 'soh/assets/config.yml')) -and
        (Test-Path -LiteralPath (Join-Path $SourceRoot "x64/$Configuration/assets/config.yml"))
    if ($copied) { $arguments += @('--','/p:PostBuildEventUseInBuild=false') }
    Invoke-Build $cmake $arguments $checkObjects
    if ($assets -and -not $copied) { Set-Content -LiteralPath $mark -Value $assets -Encoding ascii }
    $ootArchive = Join-Path $BuildRoot 'soh/oot.o2r'
    if ($ReextractAssets -or -not (Test-Path -LiteralPath $ootArchive)) {
        Invoke-Build $cmake @('--build',$BuildRoot,'--config',$Configuration,'--target','ExtractAssets','--parallel',"$Jobs")
    }
    foreach ($file in @('soh/oot.o2r','soh/soh.o2r')) {
        $archive = Join-Path $BuildRoot $file
        if (-not (Test-Path -LiteralPath $archive)) { throw "Missing archive: $archive" }
        if ((Get-Item -LiteralPath $archive).Length -eq 0) { throw "Empty archive: $archive" }
    }
    Write-Host 'Build and asset extraction completed. Gameplay still needs verification.'
    # CMake/DefaultCXX.cmake writes binaries into the source tree, not into build/x64.
    Write-Host ("Executable: {0}" -f (Join-Path $SourceRoot "x64/$Configuration/soh.exe"))
    Write-Host 'Next: run scripts/run.ps1 with the same Configuration.'
} finally {
    Stop-Transcript | Out-Null
}
