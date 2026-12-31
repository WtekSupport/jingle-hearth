@echo off
setlocal enabledelayedexpansion

set "SCRIPT_DIR=%~dp0"
set "BUILD_DIR=%SCRIPT_DIR%build"
set "GEN_DIR=%BUILD_DIR%\generated_shaders"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
if not exist "%GEN_DIR%" mkdir "%GEN_DIR%"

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

:: Locate fxc.exe
set "FXC="
for %%F in (
    "C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe"
    "C:\Program Files (x86)\Windows Kits\10\bin\10.0.22621.0\x64\fxc.exe"
    "C:\Program Files (x86)\Windows Kits\10\bin\10.0.19041.0\x64\fxc.exe"
) do (
    if not defined FXC if exist %%F set "FXC=%%~F"
)
if not defined FXC (
    for /f "delims=" %%F in ('where fxc.exe 2^>nul') do if not defined FXC set "FXC=%%F"
)
if not defined FXC (
    echo [ERROR] fxc.exe not found! Install Windows 10/11 SDK.
    exit /b 1
)

echo [1/4] Compiling HLSL shaders with fxc.exe...
set "SH=%SCRIPT_DIR%shaders"
call :compile fire_sim.hlsl    CSInject         cs_5_0 cs_inject         || exit /b 1
call :compile fire_sim.hlsl    CSVorticity      cs_5_0 cs_vorticity      || exit /b 1
call :compile fire_sim.hlsl    CSAdvectVel      cs_5_0 cs_advect_vel     || exit /b 1
call :compile fire_sim.hlsl    CSAdvectScalars  cs_5_0 cs_advect_scalars || exit /b 1
call :compile fire_sim.hlsl    CSDivergence     cs_5_0 cs_divergence     || exit /b 1
call :compile fire_sim.hlsl    CSJacobi         cs_5_0 cs_jacobi         || exit /b 1
call :compile fire_sim.hlsl    CSProject        cs_5_0 cs_project        || exit /b 1
call :compile fire_sim.hlsl    CSSparks         cs_5_0 cs_sparks         || exit /b 1

call :compile scene.hlsl       VSFullscreen     vs_5_0 vs_fullscreen     || exit /b 1
call :compile scene.hlsl       PSScene          ps_5_0 ps_scene          || exit /b 1
call :compile scene.hlsl       PSBrickGlow      ps_5_0 ps_brick_glow     || exit /b 1

call :compile fire_render.hlsl PSFireRaymarch   ps_5_0 ps_fire_raymarch  || exit /b 1
call :compile fire_render.hlsl VSSparks         vs_5_0 vs_sparks         || exit /b 1
call :compile fire_render.hlsl PSSparks         ps_5_0 ps_sparks         || exit /b 1

call :compile globes.hlsl      VSGlobes         vs_5_0 vs_globes         || exit /b 1
call :compile globes.hlsl      PSGlobes         ps_5_0 ps_globes         || exit /b 1

call :compile post.hlsl        PSBloomThreshold ps_5_0 ps_bloom_threshold || exit /b 1
call :compile post.hlsl        PSBloomBlurH     ps_5_0 ps_bloom_blur_h    || exit /b 1
call :compile post.hlsl        PSBloomBlurV     ps_5_0 ps_bloom_blur_v    || exit /b 1
call :compile post.hlsl        PSComposite      ps_5_0 ps_composite       || exit /b 1

echo [2/4] Packing shaders with lossless LZMS...
if not exist "%BUILD_DIR%\pack_shaders.exe" (
    cl.exe /nologo /std:c++17 /O2 /MT /EHsc /D_CRT_SECURE_NO_WARNINGS "%SCRIPT_DIR%tools\pack_shaders.cpp" /Fo"%BUILD_DIR%\\" /Fe"%BUILD_DIR%\pack_shaders.exe" /link cabinet.lib || exit /b 1
)
"%BUILD_DIR%\pack_shaders.exe" "%GEN_DIR%\shaders_pack.h" ^
    cs_inject="%GEN_DIR%\cs_inject.cso" ^
    cs_vorticity="%GEN_DIR%\cs_vorticity.cso" ^
    cs_advect_vel="%GEN_DIR%\cs_advect_vel.cso" ^
    cs_advect_scalars="%GEN_DIR%\cs_advect_scalars.cso" ^
    cs_divergence="%GEN_DIR%\cs_divergence.cso" ^
    cs_jacobi="%GEN_DIR%\cs_jacobi.cso" ^
    cs_project="%GEN_DIR%\cs_project.cso" ^
    cs_sparks="%GEN_DIR%\cs_sparks.cso" ^
    vs_fullscreen="%GEN_DIR%\vs_fullscreen.cso" ^
    ps_scene="%GEN_DIR%\ps_scene.cso" ^
    ps_brick_glow="%GEN_DIR%\ps_brick_glow.cso" ^
    ps_fire_raymarch="%GEN_DIR%\ps_fire_raymarch.cso" ^
    vs_sparks="%GEN_DIR%\vs_sparks.cso" ^
    ps_sparks="%GEN_DIR%\ps_sparks.cso" ^
    vs_globes="%GEN_DIR%\vs_globes.cso" ^
    ps_globes="%GEN_DIR%\ps_globes.cso" ^
    ps_bloom_threshold="%GEN_DIR%\ps_bloom_threshold.cso" ^
    ps_bloom_blur_h="%GEN_DIR%\ps_bloom_blur_h.cso" ^
    ps_bloom_blur_v="%GEN_DIR%\ps_bloom_blur_v.cso" ^
    ps_composite="%GEN_DIR%\ps_composite.cso" || exit /b 1

echo [3/4] Compiling resources...
rc.exe /nologo /c65001 /fo"%BUILD_DIR%\resource.res" "%SCRIPT_DIR%src\resource.rc" || exit /b 1

echo [4/4] Compiling and linking Fireplace.scr (x64, static CRT /MT, size-optimized)...
cl.exe /nologo /std:c++17 /O1 /Os /GL /Gy /Gw /MT /utf-8 /EHsc /W3 /DNDEBUG ^
    /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN ^
    /I"%SCRIPT_DIR%src" /I"%GEN_DIR%" ^
    "%SCRIPT_DIR%src\main.cpp" ^
    "%SCRIPT_DIR%src\settings.cpp" ^
    "%SCRIPT_DIR%src\audio.cpp" ^
    "%SCRIPT_DIR%src\renderer.cpp" ^
    /Fo"%BUILD_DIR%\\" ^
    /Fe"%BUILD_DIR%\Fireplace.scr" ^
    /link /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF ^
    "%BUILD_DIR%\resource.res" ^
    cabinet.lib d3d11.lib dxgi.lib ole32.lib avrt.lib comctl32.lib advapi32.lib user32.lib gdi32.lib shell32.lib winmm.lib || exit /b 1

copy /y "%BUILD_DIR%\Fireplace.scr" "%SCRIPT_DIR%Fireplace.scr" >nul
for %%A in ("%SCRIPT_DIR%Fireplace.scr") do echo [OK] Built Fireplace.scr (%%~zA bytes)
exit /b 0

:compile
"%FXC%" /T %3 /E %2 /O2 /Qstrip_reflect /Qstrip_debug /Qstrip_priv /nologo /I"%SH%" /Fo "%GEN_DIR%\%4.cso" "%SH%\%1"
if errorlevel 1 (
    echo [ERROR] Failed to compile %1:%2
    exit /b 1
)
exit /b 0
