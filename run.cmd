@echo off
setlocal

:: CS2 cheat — solo run (sin rebuild). UAC va a pedir admin para el driver.
cd /d "%~dp0"

where pwsh >nul 2>&1
if %ERRORLEVEL% EQU 0 (
    pwsh -ExecutionPolicy Bypass -File ".\run.ps1" %*
) else (
    powershell -ExecutionPolicy Bypass -File ".\run.ps1" %*
)
