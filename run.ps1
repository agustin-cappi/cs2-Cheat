# CS2 cheat runner - auto-eleva, carga el driver, lanza el cheat, limpia al salir.
# Uso: pwsh -ExecutionPolicy Bypass -File .\run.ps1 [-Config Debug|Release] [-NoStopDriver]

param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",

    [switch]$NoStopDriver
)

Write-Host "[run v2] $(Get-Date -Format 'HH:mm:ss')" -ForegroundColor Magenta

$root    = Split-Path -Parent $MyInvocation.MyCommand.Path
$outDir  = Join-Path $root "build\$Config"
$exePath = Join-Path $outDir "cs2_cheat.exe"
$sysSrc  = Join-Path $root "driver\WinNotify.sys"
$sysDst  = Join-Path $outDir "WinNotify.sys"
$svcName = "WinNotify"

try {
    # --- auto-elevacion ---
    $current = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($current)
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        Write-Host "[run] elevando a administrador..." -ForegroundColor Yellow
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName  = (Get-Command powershell).Source
        $extra = ""
        if ($NoStopDriver) { $extra = " -NoStopDriver" }
        $psi.Arguments = "-ExecutionPolicy Bypass -NoExit -File `"$($MyInvocation.MyCommand.Path)`" -Config $Config$extra"
        $psi.Verb      = "runas"
        try {
            [System.Diagnostics.Process]::Start($psi) | Out-Null
        } catch {
            Write-Host "[run] UAC cancelado o denegado: $_" -ForegroundColor Red
            Read-Host "ENTER para cerrar"
        }
        exit 0
    }

    # --- precheck ---
    if (-not (Test-Path $exePath)) {
        throw "no hay exe en $exePath - corre build.ps1 primero"
    }
    if (-not (Test-Path $sysSrc)) {
        throw "no hay WinNotify.sys en $sysSrc"
    }

    # --- asegurar el .sys al lado del exe ---
    if (-not (Test-Path $sysDst) -or
        (Get-Item $sysDst).LastWriteTime -lt (Get-Item $sysSrc).LastWriteTime) {
        Copy-Item $sysSrc $sysDst -Force
        Write-Host "[run] copiado WinNotify.sys -> build\$Config\" -ForegroundColor DarkGray
    }

    # --- registrar + arrancar servicio ---
    $svc = Get-Service -Name $svcName -ErrorAction SilentlyContinue

    if (-not $svc) {
        Write-Host "[run] registrando servicio $svcName -> $sysDst" -ForegroundColor Cyan
        $scOut = sc.exe create $svcName type= kernel binPath= "$sysDst" start= demand 2>&1
        if ($LASTEXITCODE -ne 0) {
            throw "sc create fallo ($LASTEXITCODE): $scOut"
        }
        Start-Sleep -Milliseconds 300
        $svc = Get-Service -Name $svcName -ErrorAction SilentlyContinue
    }

    if ($svc.Status -eq 'Stopped') {
        Write-Host "[run] arrancando driver $svcName..." -ForegroundColor Cyan
        $scOut = sc.exe start $svcName 2>&1
        if ($LASTEXITCODE -ne 0) {
            Write-Host "[run] sc start output:" -ForegroundColor Red
            Write-Host $scOut -ForegroundColor Red
            throw "sc start fallo ($LASTEXITCODE) - probablemente VBS/HVCI o signing. Chequea msinfo32."
        }
        try {
            $svc.WaitForStatus('Running', '00:00:05')
            Write-Host "[run] driver RUNNING" -ForegroundColor Green
        } catch {
            throw "driver no alcanzo RUNNING en 5s. Status: $($svc.Status)"
        }
    } else {
        Write-Host "[run] driver ya $($svc.Status)" -ForegroundColor DarkGray
    }

    # --- lanzar el cheat ---
    Write-Host ""
    Write-Host "[run] ejecutando $exePath" -ForegroundColor Green
    Write-Host "[run] ESP hotkeys: F1 toggle | F2 boxes | F3 hp | F4 names | F5 snaplines | F6 team | END quit" -ForegroundColor DarkGray
    Write-Host ""

    $proc = Start-Process -FilePath $exePath -WorkingDirectory $outDir -NoNewWindow -PassThru

    try {
        $proc.WaitForExit()
        Write-Host ""
        Write-Host "[run] cheat salio con exit $($proc.ExitCode)" -ForegroundColor Yellow
    } finally {
        if (-not $NoStopDriver) {
            $svcNow = Get-Service -Name $svcName -ErrorAction SilentlyContinue
            if ($svcNow -and $svcNow.Status -eq 'Running') {
                Write-Host "[run] parando driver..." -ForegroundColor DarkGray
                sc.exe stop $svcName | Out-Null
            }
        } else {
            Write-Host "[run] driver sigue cargado (-NoStopDriver)" -ForegroundColor DarkGray
        }
    }

} catch {
    Write-Host ""
    Write-Host "============================================" -ForegroundColor Red
    Write-Host "[run] ERROR: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host "============================================" -ForegroundColor Red
    Write-Host ""
    Write-Host "Stack trace:" -ForegroundColor DarkRed
    Write-Host $_.ScriptStackTrace -ForegroundColor DarkRed
    Write-Host ""
} finally {
    Write-Host ""
    Read-Host "ENTER para cerrar"
}
