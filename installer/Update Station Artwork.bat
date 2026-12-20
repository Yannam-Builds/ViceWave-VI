@echo off
setlocal
title ViceWave Station Artwork
rem Everything but these .bat files sits in the files folder beside them (in the source tree, beside them).
set "HERE=%~dp0files\"
if not exist "%HERE%installer-menu.mjs" set "HERE=%~dp0"
set "NODE="
for /f "delims=" %%I in ('"%SystemRoot%\System32\where.exe" $PATH:node.exe 2^>nul') do if not defined NODE set "NODE=%%I"
if not defined NODE (
    echo Node.js is required. Run "Install ViceWave.bat" first, then reopen this tool.
    echo Manual download: https://nodejs.org/en/download
    pause
    exit /b 1
)
"%NODE%" "%HERE%installer-menu.mjs" --station-only
set "RESULT=%ERRORLEVEL%"
echo(
pause
exit /b %RESULT%

