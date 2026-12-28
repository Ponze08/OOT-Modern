. "$PSScriptRoot/common.ps1"
$issues = New-Object 'System.Collections.Generic.List[string]'
if ($env:OS -ne 'Windows_NT') { $issues.Add('These scripts target Windows x64.') }
foreach ($name in @('git','cmake','python')) {
    $tool = Get-Command $name -ErrorAction SilentlyContinue
    if ($tool) {
        Write-Host "$name : $($tool.Source)"
        try { Invoke-Checked $tool.Source @('--version') } catch { $issues.Add($_.Exception.Message) }
    } else { $issues.Add("$name missing from PATH") }
}
$cmake = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmake) {
    $versionText = (& $cmake.Source --version | Select-Object -First 1)
    if ($versionText -match '(\d+\.\d+\.\d+)') {
        if ([version]$Matches[1] -lt [version]'3.26.0') { $issues.Add('CMake must be >= 3.26.0.') }
    } else { $issues.Add('Could not identify CMake version.') }
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (Test-Path -LiteralPath $vswhere) {
    $installation = @(& $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
    if ($installation.Count -eq 0) { $issues.Add('VS 2022 C++ tools not detected. Install v143 and Windows SDK.') }
    else { Write-Host "VS 2022: $($installation[0]); CMake will verify v143/SDK at configure time." }
} else { $issues.Add('VS Installer/vswhere not detected. Install VS 2022 or Build Tools 2022 with C++.') }
try { Assert-Rom } catch { $issues.Add($_.Exception.Message) }
if ($issues.Count -gt 0) {
    Write-Host "`nRequired intervention:"
    foreach ($item in $issues) { Write-Host "- $item" }
    exit 1
}
Write-Host "`nPrerequisite checks passed. This is not a build or gameplay test."
