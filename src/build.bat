@echo off
rem Builds SpotifyRadio.asi (double-click, or run it from a prompt). Then copy SpotifyRadio.asi next to Kerosene.asi in
rem the mods folder. It uses the ViceHook SDK in ..\..\sdk\vicehook; to use another, set VICEHOOK_SDK to the folder
rem with inc\natives.h.
setlocal
cd /d "%~dp0"
setlocal EnableDelayedExpansion
echo(!CMDCMDLINE!| "%SystemRoot%\System32\findstr.exe" /I /C:"/c " >nul && (endlocal & set "PAUSE_AT_END=1") || endlocal
rem The compiler: from an x64 Native Tools prompt, or found with vswhere like Kerosene's own build.bat.
where cl >nul 2>&1 && goto have_cl
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vswhere
rem Delayed expansion (!VSWHERE!) keeps the "Program Files (x86)" path from breaking the command line.
setlocal EnableDelayedExpansion
for /f "usebackq delims=" %%I in (`""!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath"`) do if exist "%%I\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
endlocal & set "VCVARS=%VCVARS%"
:no_vswhere
if not defined VCVARS (echo Visual Studio's C++ compiler was not found: install "Desktop development with C++", or run this from an x64 Native Tools prompt. & goto fail)
call "%VCVARS%" >nul
where cl >nul 2>&1 || (echo cl.exe is still not available. & goto fail)
:have_cl

if "%VICEHOOK_SDK%"=="" set "VICEHOOK_SDK=%~dp0..\..\sdk\vicehook"
if "%VICEHOOK_SDK:~-1%"=="\" set "VICEHOOK_SDK=%VICEHOOK_SDK:~0,-1%"
if not exist "%VICEHOOK_SDK%\inc\natives.h" goto no_sdk
goto sdk_ok
:no_sdk
echo Can't find "%VICEHOOK_SDK%\inc\natives.h"
goto fail
:sdk_ok
rem ViceHook.lib: the SDK's own if it has one, otherwise made here from its export list. (No trailing backslash in
rem VHLIBDIR: "...\" would escape the closing quote of /LIBPATH.)
set "VHLIBDIR="
if exist "%VICEHOOK_SDK%\ViceHook.lib" set "VHLIBDIR=%VICEHOOK_SDK%"
if exist "%VICEHOOK_SDK%\lib\ViceHook.lib" set "VHLIBDIR=%VICEHOOK_SDK%\lib"
if defined VHLIBDIR goto have_lib
lib /nologo /machine:x64 /def:"%VICEHOOK_SDK%\ViceHook.def" /out:ViceHook.lib >nul || goto fail
set "VHLIBDIR=%CD%"
:have_lib
rem The add-on itself is here; the folders hold its parts. INC lets them find each other's headers by name.
set "INC=/I. /Iaudio /Ilibrary /Iradio /Iphone /Iscreen"
set "KEROSENE_INCLUDE=%~dp0..\..\include"
if not exist "%KEROSENE_INCLUDE%\" set "KEROSENE_INCLUDE=%~dp0..\..\..\Tools\Kerosene-main\Kerosene-main\include"
if not exist "%KEROSENE_INCLUDE%\" (echo Can't find Kerosene include files. & goto fail)
set "SRC=spotify_radio_addon.cpp library\media.cpp audio\spatial.cpp screen\vicefx.cpp screen\synced_lyrics.cpp library\player.cpp phone\phone_ui.cpp phone\phone_app.cpp radio\station_icon.cpp phone\phone_headphones.cpp screen\lyrics_fx.cpp audio\vorbis_impl.c voice_resources.res"
rc /nologo /fo voice_resources.res voice_resources.rc || goto fail
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS /D_CRT_SECURE_NO_WARNINGS /DWINRT_LEAN_AND_MEAN %INC% /I"%KEROSENE_INCLUDE%" /I"%VICEHOOK_SDK%\inc" %SRC% /Fe:SpotifyRadio.asi /link /NOLOGO /LIBPATH:"%VHLIBDIR%" ViceHook.lib user32.lib gdi32.lib windowsapp.lib ole32.lib windowscodecs.lib mmdevapi.lib xaudio2.lib
if errorlevel 1 goto fail
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS /DVICEWAVE_STANDALONE /D_CRT_SECURE_NO_WARNINGS /DWINRT_LEAN_AND_MEAN %INC% /I"%KEROSENE_INCLUDE%" /I"%VICEHOOK_SDK%\inc" %SRC% /Fe:ViceWaveStandalone.asi /link /NOLOGO /LIBPATH:"%VHLIBDIR%" ViceHook.lib user32.lib gdi32.lib windowsapp.lib ole32.lib windowscodecs.lib mmdevapi.lib xaudio2.lib
if errorlevel 1 goto fail
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS /DVICEWAVE_STANDALONE /DVICEWAVE_VISE /D_CRT_SECURE_NO_WARNINGS /DWINRT_LEAN_AND_MEAN %INC% /I"%KEROSENE_INCLUDE%" /I"%VICEHOOK_SDK%\inc" %SRC% /Fe:ViceWaveVISE.asi /link /NOLOGO /LIBPATH:"%VHLIBDIR%" ViceHook.lib user32.lib gdi32.lib windowsapp.lib ole32.lib windowscodecs.lib mmdevapi.lib xaudio2.lib
if errorlevel 1 goto fail
del spotify_radio_addon.obj media.obj spatial.obj vicefx.obj synced_lyrics.obj player.obj phone_ui.obj phone_app.obj station_icon.obj phone_headphones.obj lyrics_fx.obj vorbis_impl.obj voice_resources.res SpotifyRadio.exp SpotifyRadio.lib ViceWaveStandalone.exp ViceWaveStandalone.lib ViceWaveVISE.exp ViceWaveVISE.lib ViceHook.lib ViceHook.exp 2>nul
echo Built SpotifyRadio.asi, ViceWaveStandalone.asi and ViceWaveVISE.asi
goto done
:fail
echo Build stopped.
set "FAILED=1"
:done
if defined PAUSE_AT_END pause
if defined FAILED exit /b 1
exit /b 0


