@echo off
setlocal

:: CS2 cheat — solo compilar (sin correr).
cd /d "%~dp0"

where pwsh >nul 2>&1
if %ERRORLEVEL% EQU 0 (
    pwsh -ExecutionPolicy Bypass -File ".\build.ps1" %*
) else (
    powershell -ExecutionPolicy Bypass -File ".\build.ps1" %*
)

pause
