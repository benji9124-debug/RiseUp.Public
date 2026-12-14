@echo off
setlocal
cd /d "%~dp0"
title RiseUp - building plugin

echo.
echo === RiseUp build ===
echo.

rem ---- find CMake (the copy that comes with Visual Studio, or one on PATH)
set "CMAKE_EXE="
set "VSPATH="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto try_path
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH goto try_path
if exist "%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "CMAKE_EXE=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

:try_path
if defined CMAKE_EXE goto have_cmake
where cmake >nul 2>nul
if errorlevel 1 goto no_tools
set "CMAKE_EXE=cmake"

:have_cmake
if not defined VSPATH goto no_tools
echo Using Visual Studio at: %VSPATH%
echo.
echo [1/3] Configuring. The first time, this downloads JUCE and can take a few minutes...
"%CMAKE_EXE%" -S . -B build
if errorlevel 1 goto fail

echo.
echo [2/3] Compiling (first build takes a few minutes)...
"%CMAKE_EXE%" --build build --config Release --target RiseUp_VST3
if errorlevel 1 goto fail

set "BUILT=%~dp0build\RiseUp_artefacts\Release\VST3\RiseUp.vst3"
if not exist "%BUILT%" goto fail

echo.
echo [3/3] Installing to "%CommonProgramFiles%\VST3" ...
xcopy "%BUILT%" "%CommonProgramFiles%\VST3\RiseUp.vst3\" /E /I /Y /Q >nul 2>nul
if errorlevel 1 goto no_admin

echo.
echo ============================================================
echo  Done! RiseUp is installed.
echo  In FL Studio: Options ^> Manage plugins ^> Find installed plugins,
echo  then tick RiseUp so it shows in your effects list.
echo ============================================================
goto end

:no_admin
echo.
echo ============================================================
echo  The plugin BUILT fine, but Windows blocked copying it into
echo  the VST3 folder. Either:
echo   - right-click build.bat and choose "Run as administrator", or
echo   - copy this folder by hand:
echo     %BUILT%
echo     into:  %CommonProgramFiles%\VST3
echo ============================================================
goto end

:no_tools
echo.
echo ============================================================
echo  Visual Studio with C++ was not found.
echo  Install the free "Visual Studio Community" from
echo  https://visualstudio.microsoft.com/ and tick the
echo  "Desktop development with C++" workload, then run this again.
echo ============================================================
goto end

:fail
echo.
echo ============================================================
echo  The build failed. Scroll up to the first "error" line and
echo  send it to Claude to get it fixed.
echo ============================================================

:end
echo.
pause
