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
$exePath = Join-Path $outDir "cs2_cheat.exe"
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
        "driver\Driver.cpp",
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
        "source\config\config.cpp",
        "source\aimbot\sigmadrift.cpp",
        "source\aimbot\aimbot.cpp",
        "source\trigger\trigger.cpp",
        "source\menu_ui\menu_ui.cpp",
        "source\app\main.cpp",
        "menu\menu.cpp"
    ) | ForEach-Object { Join-Path $root $_ }

    $includes = @(
        (Join-Path $root "libraries\driver_deps"),
        (Join-Path $root "libraries\webview2\include"),
        (Join-Path $root "source"),
        (Join-Path $root "driver"),
        (Join-Path $root "cs2dump\output")
    ) | ForEach-Object { "-I$_" }

    $libs = @(
        "-luser32", "-lgdi32", "-lshcore", "-lshlwapi", "-ladvapi32", "-lwinmm",
        "-lole32", "-luuid",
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

    $sys = Join-Path $root "driver\WinNotify.sys"
    if (Test-Path $sys) {
        Copy-Item $sys $outDir -Force
        Write-Host "[build] WinNotify.sys copiado al outDir" -ForegroundColor DarkGray
    }

    exit 0
}
catch {
    Write-Host "[build] ERROR: $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
