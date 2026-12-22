@echo off
rem Draws the README's pictures of the phone app and the lyrics: readme_shots.bat <output folder>
setlocal
cd /d "%~dp0"
where cl >nul 2>&1 && goto have_cl
set "VCVARS="
for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS (echo Visual Studio C++ tools were not found. & exit /b 1)
call "%VCVARS%" >nul
:have_cl
cl /nologo /std:c++17 /O2 /W4 /EHsc /MT /utf-8 /I..\src\screen /I..\src\phone readme_shots.cpp ..\src\phone\phone_ui.cpp ..\src\screen\lyrics_fx.cpp /Fe:readme_shots.exe || exit /b 1
del *.obj 2>nul
readme_shots.exe %1 covers
