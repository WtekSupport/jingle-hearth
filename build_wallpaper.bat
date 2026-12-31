@echo off
setlocal enabledelayedexpansion

set "SCRIPT_DIR=%~dp0"
set "BUILD_DIR=%SCRIPT_DIR%build"
set "GEN_DIR=%BUILD_DIR%\generated_shaders"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
if not exist "%GEN_DIR%" mkdir "%GEN_DIR%"

:: Ensure shaders_pack.h exists (run build.bat first if missing)
if not exist "%GEN_DIR%\shaders_pack.h" (
    echo [INFO] shaders_pack.h not found, running build.bat to compile shaders...
    call "%SCRIPT_DIR%build.bat" || exit /b 1
)

:: Locate Visual Studio vcvars64.bat
set "VCVARS="
for %%P in (
    "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
) do (
    if exist %%P set "VCVARS=%%~P"
)
if not defined VCVARS (
    echo [ERROR] vcvars64.bat not found! Install Visual Studio 2022 C++ Build Tools.
    exit /b 1
)

call "%VCVARS%" >nul
if errorlevel 1 exit /b 1

echo [1/2] Compiling resources...
rc.exe /nologo /c65001 /fo"%BUILD_DIR%\resource.res" "%SCRIPT_DIR%src\resource.rc" || exit /b 1

echo [2/2] Compiling and linking FireplaceWallpaper.exe (x64, optional audio, static CRT /MT)...
cl.exe /nologo /std:c++17 /O1 /Os /GL /Gy /Gw /MT /utf-8 /EHsc /W3 /DNDEBUG ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DFIREPLACE_WALLPAPER ^
    /I"%SCRIPT_DIR%src" /I"%GEN_DIR%" ^
    /Fo"%BUILD_DIR%\wp_settings.obj" /c "%SCRIPT_DIR%src\settings.cpp" || exit /b 1

cl.exe /nologo /std:c++17 /O1 /Os /GL /Gy /Gw /MT /utf-8 /EHsc /W3 /DNDEBUG ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DFIREPLACE_WALLPAPER ^
    /I"%SCRIPT_DIR%src" /I"%GEN_DIR%" ^
    "%SCRIPT_DIR%src\wallpaper_main.cpp" ^
    "%SCRIPT_DIR%src\snow_globes.cpp" ^
    "%SCRIPT_DIR%src\audio.cpp" ^
    "%SCRIPT_DIR%src\renderer.cpp" ^
    /Fo"%BUILD_DIR%\\" ^
    /Fe"%BUILD_DIR%\FireplaceWallpaper.exe" ^
    /link /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF ^
    "%BUILD_DIR%\wp_settings.obj" ^
    "%BUILD_DIR%\resource.res" ^
    cabinet.lib d3d11.lib dxgi.lib ole32.lib avrt.lib gdiplus.lib shlwapi.lib comctl32.lib advapi32.lib user32.lib gdi32.lib shell32.lib || exit /b 1

copy /y "%BUILD_DIR%\FireplaceWallpaper.exe" "%SCRIPT_DIR%FireplaceWallpaper.exe" >nul
for %%A in ("%SCRIPT_DIR%FireplaceWallpaper.exe") do echo [OK] Built FireplaceWallpaper.exe (%%~zA bytes)
exit /b 0
