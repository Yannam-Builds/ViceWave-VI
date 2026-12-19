@echo off
setlocal
title ViceWave Setup
set "HERE=%~dp0files\"
if not exist "%HERE%installer-menu.mjs" set "HERE=%~dp0"
call :findNode
if defined NODE goto run

echo ViceWave setup needs Node.js LTS. Windows Package Manager will install it.
where.exe $PATH:winget.exe >nul 2>nul
if errorlevel 1 (
    echo WinGet is unavailable. Install Microsoft App Installer or get Node.js from https://nodejs.org/en/download.
    pause
    exit /b 1
)
choice /c YN /n /m "Install Node.js LTS now? [Y/N] "
if "%ERRORLEVEL%"=="2" exit /b 0
if not "%ERRORLEVEL%"=="1" exit /b 1
set "VW_WINGET="
for /f "delims=" %%I in ('where.exe $PATH:winget.exe 2^>nul') do if not defined VW_WINGET set "VW_WINGET=%%I"
"%VW_WINGET%" install --id OpenJS.NodeJS.LTS --exact --source winget --no-upgrade
call :findNode
if not defined NODE (
    echo Node.js was not found. Check WinGet's output, then reopen setup.
    pause
    exit /b 1
)

:run
"%NODE%" "%HERE%installer-menu.mjs"
set "RESULT=%ERRORLEVEL%"
echo(
pause
exit /b %RESULT%

:findNode
set "NODE="
for /f "delims=" %%I in ('where.exe $PATH:node.exe 2^>nul') do if not defined NODE set "NODE=%%I"
if defined NODE exit /b 0
for /f "delims=" %%I in ('powershell.exe -NoProfile -Command "$env:Path += [IO.Path]::PathSeparator + [Environment]::GetEnvironmentVariable('Path','Machine') + [IO.Path]::PathSeparator + [Environment]::GetEnvironmentVariable('Path','User'); (Get-Command node.exe -CommandType Application -ErrorAction SilentlyContinue).Source"') do if not defined NODE set "NODE=%%I"
exit /b 0
