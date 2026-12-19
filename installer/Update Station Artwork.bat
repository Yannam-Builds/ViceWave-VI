@echo off
setlocal
title ViceWave Station Artwork
rem Everything but these .bat files sits in the files folder beside them (in the source tree, beside them).
set "HERE=%~dp0files\"
if not exist "%HERE%installer-menu.mjs" set "HERE=%~dp0"
set "NODE=%HERE%node.exe"
if exist "%NODE%" goto run
where node.exe >nul 2>nul
if errorlevel 1 (
    echo The bundled Node runtime is missing. Extract the entire installer ZIP and try again.
    pause
    exit /b 1
)
set "NODE=node.exe"
:run
"%NODE%" "%HERE%installer-menu.mjs" --station-only
set "RESULT=%ERRORLEVEL%"
echo(
pause
exit /b %RESULT%

