@echo off
setlocal
rem Builds tools\EffectScheduleGen\bin\EffectScheduleGen.exe (x64 Release).
rem Run from anywhere: paths are resolved relative to this script.
rem Requires bin\x64\Release\EwhM_Core.lib and EwhM_Core.dll (build EwhM_Core
rem Release x64 first). Copies EwhM_Core.dll next to the generated exe.

set "HERE=%~dp0"
for %%I in ("%~dp0..\..") do set "REPO=%%~fI"
set "VCVARS_DIR=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build"
set "CORE_DIR=%REPO%\bin\x64\Release"

if not exist "%CORE_DIR%\EwhM_Core.lib" (
    echo EwhM_Core.lib not found: "%CORE_DIR%\EwhM_Core.lib"
    echo Build EwhM_Core Release x64 first.
    exit /b 1
)
if not exist "%CORE_DIR%\EwhM_Core.dll" (
    echo EwhM_Core.dll not found: "%CORE_DIR%\EwhM_Core.dll"
    echo Build EwhM_Core Release x64 first.
    exit /b 1
)
if not exist "%HERE%bin" mkdir "%HERE%bin"
if not exist "%HERE%bin\obj" mkdir "%HERE%bin\obj"

cd /d "%HERE%"
echo === Building EffectScheduleGen [x64 Release] ===
call "%VCVARS_DIR%\vcvars64.bat" >nul
if errorlevel 1 (
    echo Failed to initialize Visual Studio environment
    exit /b 1
)

cl /nologo /EHsc /MD /O2 /utf-8 /std:c++17 /I..\..\include /I..\..\src\effect ^
   /Fo"bin\obj\\" /Fe:"bin\EffectScheduleGen.exe" ^
   EffectScheduleGen.cpp ^
   ..\..\src\effect\effect_channel.cpp ^
   ..\..\src\effect\effect_data.cpp ^
   ..\..\src\effect\effect_elements.cpp ^
   ..\..\src\effect\effect_renderer.cpp ^
   ..\..\src\effect\effect_runtime.cpp ^
   ..\..\src\effect\ffxi_file.cpp ^
   ..\..\src\effect\palladium_util.cpp ^
   ..\..\src\effect\sound.cpp ^
   ..\..\src\effect\EffectSupport.cpp ^
   /link /SUBSYSTEM:CONSOLE ^
   "..\..\bin\x64\Release\EwhM_Core.lib" ^
   d3d11.lib dxgi.lib d3dcompiler.lib xaudio2.lib ole32.lib winmm.lib user32.lib gdi32.lib advapi32.lib
if errorlevel 1 (
    echo Build FAILED
    exit /b 1
)
copy /Y "..\..\bin\x64\Release\EwhM_Core.dll" "bin\EwhM_Core.dll" >nul
if errorlevel 1 (
    echo Failed to copy EwhM_Core.dll
    exit /b 1
)
echo Built "%HERE%bin\EffectScheduleGen.exe"
exit /b 0
