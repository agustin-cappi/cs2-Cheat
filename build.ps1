# CS2 cheat build script - MSYS2 UCRT64 g++ 15.2.0
# Uso: pwsh -ExecutionPolicy Bypass -File .\build.ps1 [-Config Debug|Release]

param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release"
)

$root    = Split-Path -Parent $MyInvocation.MyCommand.Path
$gxx     = "C:\msys64\ucrt64\bin\g++.exe"
$windres = "C:\msys64\ucrt64\bin\windres.exe"
$outDir  = Join-Path $root "build\$Config"
$exePath = Join-Path $outDir "cc_cs2.exe"
$rcPath  = Join-Path $root  "resources\cs2.rc"
$rcObj   = Join-Path $outDir "cs2_resources.o"

Write-Host "[build v3] $(Get-Date -Format 'HH:mm:ss')" -ForegroundColor Magenta

try {
    if (-not (Test-Path $gxx))     { throw "no encuentro g++ en $gxx" }
    if (-not (Test-Path $windres)) { throw "no encuentro windres en $windres" }

    New-Item -ItemType Directory -Force -Path $outDir | Out-Null

    # --- compilar recursos (manifest + version info) ---
    Write-Host "[build] windres cs2.rc" -ForegroundColor DarkGray
    & $windres --input $rcPath --output $rcObj --output-format=coff `
        --include-dir (Join-Path $root "resources")
    if ($LASTEXITCODE -ne 0) { throw "windres fallo" }

    $sources = @(
        "source\overlay\overlay.cpp",
        "source\splash\splash.cpp",
        "source\debug\debug.cpp",
        "source\cs2\snapshot.cpp",
        "source\esp\esp.cpp",
        "source\radar\radar.cpp",
        "source\offscreen\offscreen.cpp",
        "source\rcs\rcs.cpp",
        "source\raycast\raycast.cpp",
        "source\grenades\grenades.cpp",
        "source\grenade_prediction\grenade_prediction.cpp",
        "source\vischeck\vischeck.cpp",
        "source\config\config.cpp",
        "source\aimbot\sigmadrift.cpp",
        "source\aimbot\aimbot.cpp",
        "source\trigger\trigger.cpp",
        "source\menu_ui\menu_ui.cpp",
        "source\dumper\dumper.cpp",
        "source\schema_sync\schema_sync.cpp",
        "source\memory\wm_backend.cpp",
        "source\input\mouse_driver.cpp",
        "source\bootstrap\bootstrap.cpp",
        "source\app\main.cpp",
        "menu\menu.cpp"
    ) | ForEach-Object { Join-Path $root $_ }

    $includes = @(
        (Join-Path $root "libraries\driver_deps"),
        (Join-Path $root "libraries\webview2\include"),
        (Join-Path $root "source"),
        (Join-Path $root "cs2dump\output")
    ) | ForEach-Object { "-I$_" }

    $libs = @(
        "-luser32", "-lgdi32", "-lshcore", "-lshlwapi", "-ladvapi32", "-lwinmm",
        "-lole32", "-luuid", "-loleaut32", "-lwbemuuid",
        "-ld3d11", "-ldxgi", "-ldcomp", "-ld2d1", "-ldwrite"
    )

    $flags = @(
        "-std=c++20",
        "-Wall", "-Wextra",
        "-Wno-unused-parameter", "-Wno-missing-field-initializers",
        "-Wno-unknown-pragmas", "-Wno-cast-function-type", "-Wno-unused-function",
        "-Wno-format",
        "-static-libgcc", "-static-libstdc++",
        "-municode",
        "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00"
    )

    if ($Config -eq "Debug") {
        $flags += @("-g", "-O0", "-DCS2_HV_DEBUG", "-Wl,--subsystem,console")
    } else {
        # -Wl,-s: strip symbols a nivel linker — quita los nombres mangled de C++
        # visibles con `strings cs2_cheat.exe`. -fvisibility=hidden evita exportar
        # nada fuera del binario (reduce aun mas el surface).
        $flags += @("-O2", "-DNDEBUG", "-Wl,--subsystem,windows",
                    "-Wl,-s", "-fvisibility=hidden")
    }

    Write-Host "[build] config $Config  output $exePath" -ForegroundColor Cyan

    $allArgs = @()
    $allArgs += $flags
    $allArgs += $includes
    $allArgs += $sources
    $allArgs += $rcObj
    $allArgs += "-o"
    $allArgs += $exePath
    $allArgs += $libs

    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    & $gxx @allArgs
    $code = $LASTEXITCODE
    $sw.Stop()
    Write-Host "[build] g++ termino en $([int]$sw.Elapsed.TotalSeconds)s" -ForegroundColor DarkGray

    if ($code -ne 0) { throw "g++ fallo con exit $code" }

    Write-Host "[build] OK - $exePath" -ForegroundColor Green

    # Deploy al outDir/assets. Un .sys ya cargado en kernel queda locked ->
    # skip con warning. Los .bat quedan en el repo para dev fallback pero NO
    # se copian al outDir: el bootstrap del cheat replica todo lo que hacian.
    $assetsDir = Join-Path $outDir "assets"
    New-Item -ItemType Directory -Force -Path $assetsDir | Out-Null

    $toDeploy = @(
        @("driver_bin\zhang-wei.sys", "assets\in.bin"),
        @("driver_bin\driver.sys",    "assets\mr.bin"),
        @("driver_bin\kd2.exe",       "assets\kd2.exe"),
        @("driver_bin\kd2.cfg",       "assets\kd2.cfg")
    )
    foreach ($entry in $toDeploy) {
        $src = Join-Path $root $entry[0]
        $relDst = $entry[1]
        if (-not (Test-Path $src)) {
            Write-Host "[build] WARN: falta $src" -ForegroundColor Yellow
            continue
        }
        $dst = Join-Path $outDir $relDst
        $srcLen = (Get-Item $src).Length
        $dstLen = -1
        if (Test-Path $dst) { $dstLen = (Get-Item $dst).Length }
        if ($srcLen -eq $dstLen) {
            Write-Host "[build] $relDst sin cambios, skip" -ForegroundColor DarkGray
            continue
        }
        Copy-Item $src $dst -Force -ErrorAction Ignore
        if (Test-Path $dst) {
            Write-Host "[build] $relDst copiado" -ForegroundColor DarkGray
        } else {
            Write-Host "[build] $relDst en uso (driver cargado?), skip" -ForegroundColor Yellow
        }
    }

    exit 0
}
catch {
    Write-Host "[build] ERROR: $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
