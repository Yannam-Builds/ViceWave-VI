@echo off
setlocal
title ViceWave Radio Setup
set "NODE=%~dp0node.exe"
if exist "%NODE%" goto run
where node.exe >nul 2>nul
if errorlevel 1 (
    echo The bundled Node runtime is missing. Extract the entire installer ZIP and try again.
    pause
    exit /b 1
)
set "NODE=node.exe"
:run
"%NODE%" "%~dp0installer-menu.mjs"
set "RESULT=%ERRORLEVEL%"
echo(
pause
exit /b %RESULT%
