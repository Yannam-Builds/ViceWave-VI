@echo off
rem Builds and runs the phone app preview: phone_preview.bat <output folder> [cover.png] [program.exe]
setlocal
cd /d "%~dp0"
where cl >nul 2>&1 && goto have_cl
set "VCVARS="
for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS (echo Visual Studio C++ tools were not found. & exit /b 1)
call "%VCVARS%" >nul
:have_cl
cl /nologo /std:c++17 /O2 /W4 /EHsc /MT /utf-8 /I..\src\screen phone_preview.cpp ..\src\phone\phone_ui.cpp /Fe:phone_preview.exe || exit /b 1
del *.obj 2>nul
phone_preview.exe %*
