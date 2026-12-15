@echo off
setlocal

:: CS2 cheat — doble-click para build + run. UAC va a pedir admin para el driver.
cd /d "%~dp0"

:: pwsh (PS7) si existe, si no PS5.1
where pwsh >nul 2>&1
if %ERRORLEVEL% EQU 0 (
    pwsh -ExecutionPolicy Bypass -NoExit -File ".\dev.ps1" %*
) else (
    powershell -ExecutionPolicy Bypass -NoExit -File ".\dev.ps1" %*
)

pause
