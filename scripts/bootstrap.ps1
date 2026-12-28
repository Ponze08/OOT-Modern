. "$PSScriptRoot/common.ps1"
$git = Require-Tool 'git'
# Ship of Harkinian 9.3.0, the version this project is built on
$expected = 'ecd889c2019b87e78b0a3d942a6a3fe98b7efaed'
if (-not (Test-Path -LiteralPath (Join-Path $SourceRoot 'CMakeLists.txt'))) {
    # Fresh clone made without --recurse-submodules
    Invoke-Checked $git @('-C',$ProjectRoot,'submodule','update','--init','--recursive')
}
if (-not (Test-Path -LiteralPath (Join-Path $SourceRoot '.git'))) { throw 'Shipwright exists without Git metadata. Clone the repository again; do not overwrite edited sources.' }
if ((& $git -C $SourceRoot rev-parse --is-shallow-repository) -eq 'false') {
    & $git -C $SourceRoot merge-base --is-ancestor $expected HEAD
    if ($LASTEXITCODE -ne 0) { throw 'Shipwright is not based on version 9.3.0.' }
}
Invoke-Checked $git @('-C',$SourceRoot,'config','core.filemode','false')
$submodules = @(& $git -C $SourceRoot submodule status --recursive)
if ($LASTEXITCODE -ne 0) { throw 'Could not read submodule status.' }
if (@($submodules | Where-Object { $_ -match '^[+U]' }).Count -gt 0) {
    throw 'Submodule revision differs from its parent. Inspect local work before changing it.'
}
if (@($submodules | Where-Object { $_ -match '^-' }).Count -gt 0) {
    Invoke-Checked $git @('-C',$SourceRoot,'submodule','update','--init','--recursive')
}
# Files copied from Linux can retain executable-bit metadata unavailable on Windows.
foreach ($sub in @('libultraship','torch')) {
    Invoke-Checked $git @('-C',(Join-Path $SourceRoot $sub),'config','core.filemode','false')
}
Assert-Rom
Write-Host 'Bootstrap complete. Dependencies may still be downloaded by CMake.'
