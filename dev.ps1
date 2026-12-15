# CS2 cheat dev loop - build + run en un solo comando.
# Uso: pwsh -ExecutionPolicy Bypass -File .\dev.ps1 [-Config Debug|Release] [-NoStopDriver] [-SkipBuild]

param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",

    [switch]$NoStopDriver,
    [switch]$SkipBuild
)

Write-Host "[dev v2] $(Get-Date -Format 'HH:mm:ss')" -ForegroundColor Magenta

$root = Split-Path -Parent $MyInvocation.MyCommand.Path

try {
    if (-not $SkipBuild) {
        Write-Host "=== BUILD ===" -ForegroundColor Cyan
        & (Join-Path $root "build.ps1") -Config $Config
        if ($LASTEXITCODE -ne 0) {
            throw "build.ps1 fallo con exit $LASTEXITCODE"
        }
    }

    Write-Host ""
    Write-Host "=== RUN ===" -ForegroundColor Cyan
    $runArgs = @{ Config = $Config }
    if ($NoStopDriver) { $runArgs.NoStopDriver = $true }
    & (Join-Path $root "run.ps1") @runArgs
}
catch {
    Write-Host ""
    Write-Host "============================================" -ForegroundColor Red
    Write-Host "[dev] ERROR: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host "============================================" -ForegroundColor Red
    Write-Host $_.ScriptStackTrace -ForegroundColor DarkRed
    Write-Host ""
    Read-Host "ENTER para cerrar"
    exit 1
}
