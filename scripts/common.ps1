Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$SourceRoot = Join-Path $ProjectRoot 'Shipwright'
$BuildRoot = Join-Path $SourceRoot 'build/x64'
$RomPath = Join-Path $ProjectRoot 'roms/oot-usa-1.2.z64'
function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    # CMake writes notes to the error stream: with redirected output PowerShell 5.1 would take them for failures
    $ErrorActionPreference = 'Continue'
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Command failed ($LASTEXITCODE): $Program $($Arguments -join ' ')" }
}
# The antivirus can lock a file the compiler has just written: the build then stops with "cannot open file" or
# internal errors on files that are fine. Only those errors are tried again; real mistakes in the code stop at once.
function Invoke-Build {
    param([string]$Program, [string[]]$Arguments, [scriptblock]$BeforeRetry, [int]$Attempts = 6)
    $ErrorActionPreference = 'Continue'
    $output = Join-Path $env:TEMP ("oot-modern-build-{0}.log" -f $PID)
    try {
        for ($attempt = 1; $attempt -le $Attempts; $attempt++) {
            & $Program @Arguments | Tee-Object -FilePath $output | Out-Host
            if ($LASTEXITCODE -eq 0) { return }
            $code = $LASTEXITCODE
            $errors = @(Select-String -LiteralPath $output -Pattern '(fatal )?error [A-Z]+\d+' | ForEach-Object { $_.Line } | Sort-Object -Unique)
            $real = @($errors | Where-Object { $_ -notmatch 'C1083|C1001|C1041|LNK1104|MSB\d+' })
            if ($errors.Count -eq 0 -or $real.Count -gt 0) { break }
            Write-Host "Files locked by another program (attempt $attempt of $Attempts): building again."
            if ($BeforeRetry) { & $BeforeRetry }
        }
        throw "Command failed ($code): $Program $($Arguments -join ' ')"
    } finally {
        Remove-Item -LiteralPath $output -ErrorAction SilentlyContinue
    }
}
function Require-Tool {
    param([string]$Name)
    $tool = Get-Command $Name -ErrorAction SilentlyContinue
    if (-not $tool) { throw "$Name is missing from PATH. See README.md." }
    return $tool.Source
}
function Assert-Rom {
    if (-not (Test-Path -LiteralPath $RomPath)) { throw "Missing ROM: $RomPath" }
    $hash = (Get-FileHash -LiteralPath $RomPath -Algorithm SHA1).Hash.ToLowerInvariant()
    if ($hash -ne '41b3bdc48d98c48529219919015a1af22f5057c2') { throw "Unexpected ROM hash: $hash. Keep the original ROM unchanged." }
    if ((Get-Item -LiteralPath $RomPath).Length -ne 33554432) { throw 'Unexpected ROM size.' }
    $supported = Join-Path $SourceRoot 'docs/supportedHashes.json'
    if (-not (Select-String -LiteralPath $supported -SimpleMatch $hash -Quiet)) { throw 'ROM hash not supported by this checkout.' }
    Write-Host "ROM verified: $hash"
}
