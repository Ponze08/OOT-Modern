# Redraws the pictures of the game (interface, letters, characters, places) at four times their size, the walls and
# grounds that cover large surfaces at 8 or 16 times, on this computer and from this computer's own copy of the game.
# The result, runtime/oot-modern-hd.bin, is read by the game at start and must not be shared: it comes from the pictures
# of the game.
#
#   scripts/build-hd.ps1 -Download     the first time: also fetches the two drawing networks (about 23 MB)
#   scripts/build-hd.ps1               later: draws only what is missing
#   scripts/build-hd.ps1 -Collected F  also the pictures the game wrote down in F (hd-missing.bin)
param(
    [switch]$Download,
    [switch]$All,
    [ValidateRange(0,64)][int]$Jobs = 0,
    [string[]]$Collected = @()
)
. "$PSScriptRoot/common.ps1"
$python = Require-Tool 'python'

# Real-ESRGAN by Xintao Wang and others, BSD-3-Clause
$release = 'https://github.com/xinntao/Real-ESRGAN/releases/download'
$models = @(
    @{ Name = 'RealESRGAN_x4plus_anime_6B.pth'; Url = "$release/v0.2.2.4/RealESRGAN_x4plus_anime_6B.pth"
       Sha256 = 'f872d837d3c90ed2e05227bed711af5671a6fd1c9f7d7e91c911a61f155e99da' },
    @{ Name = 'realesr-general-x4v3.pth'; Url = "$release/v0.2.5.0/realesr-general-x4v3.pth"
       Sha256 = '8dc7edb9ac80ccdc30c3a5dca6616509367f05fbc184ad95b731f05bece96292' }
)
$folder = Join-Path $ProjectRoot 'build/hd/models'
New-Item -ItemType Directory -Force -Path $folder | Out-Null
foreach ($model in $models) {
    $path = Join-Path $folder $model.Name
    if (-not (Test-Path -LiteralPath $path)) {
        if (-not $Download) {
            throw "Missing $($model.Name). Run scripts/build-hd.ps1 -Download to fetch it from $($model.Url)"
        }
        Write-Host "Downloading $($model.Url)"
        $part = "$path.part"
        $progress = $ProgressPreference
        $ProgressPreference = 'SilentlyContinue'
        try { Invoke-WebRequest -Uri $model.Url -OutFile $part -UseBasicParsing } finally { $ProgressPreference = $progress }
        if ((Get-FileHash -LiteralPath $part -Algorithm SHA256).Hash -ne $model.Sha256) {
            Remove-Item -LiteralPath $part
            throw "$($model.Name) is not the expected file: discarded."
        }
        Move-Item -LiteralPath $part -Destination $path
    }
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $model.Sha256) {
        throw "$path is not the expected file. Delete it and run scripts/build-hd.ps1 -Download."
    }
}

& $python -I -c 'import numpy'
if ($LASTEXITCODE -ne 0) { throw 'Python needs numpy: python -m pip install numpy' }
if (-not (Test-Path -LiteralPath (Join-Path $BuildRoot 'soh/oot.o2r'))) { throw 'Run scripts/build.ps1 first.' }

$arguments = @('-I', (Join-Path $PSScriptRoot 'hd/build_hd.py'))
if ($All) { $arguments += '--all' }
if ($Jobs -gt 0) { $arguments += @('--jobs', "$Jobs") }
if ($Collected.Count -gt 0) { $arguments += '--collected'; $arguments += $Collected }
Invoke-Checked $python $arguments
Write-Host 'Restart the game to see the new pictures.'
