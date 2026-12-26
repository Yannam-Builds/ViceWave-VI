@echo off
rem Opens a small window to change the radio station's name and logo. Needs nothing but Windows.
if not exist "%~dp0files\editor.ps1" (
    echo The "files" folder is missing. Unzip the whole ViceWaveStation folder first.
    pause
    exit /b 1
)
start "" "%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -STA -ExecutionPolicy Bypass -WindowStyle Hidden -File "%~dp0files\editor.ps1"
