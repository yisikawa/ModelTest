@echo off
setlocal
rem Builds and runs the Palladium engine and EffectSupport unit tests for x64 and Win32.
rem Run from anywhere: paths are resolved relative to this script.
rem Each architecture is built in its own cmd process so the VS environment
rem (vcvars64.bat / vcvars32.bat) never leaks between architectures.

if "%~1"=="" goto :all
goto :one

:all
set "FAILED=0"
cmd /c ""%~f0" x64"
if %errorlevel% neq 0 set "FAILED=1"
cmd /c ""%~f0" Win32"
if %errorlevel% neq 0 set "FAILED=1"
if not "%FAILED%"=="0" (
    echo TESTS FAILED
    exit /b 1
)
echo ALL TESTS PASSED
exit /b 0

:one
set "ARCH=%~1"
set "HERE=%~dp0"
set "BUILD_ROOT=%~dp0build"
set "VCVARS_DIR=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build"
if /i "%ARCH%"=="x64" (
    set "VCVARS_BAT=vcvars64.bat"
) else (
    set "VCVARS_BAT=vcvars32.bat"
)
set "ARCH_OUT=%BUILD_ROOT%\%ARCH%"
if not exist "%ARCH_OUT%" mkdir "%ARCH_OUT%"

cd /d "%HERE%"
echo === Building engine tests [%ARCH%] ===
call "%VCVARS_DIR%\%VCVARS_BAT%" >nul
if %errorlevel% neq 0 (
    echo Failed to initialize Visual Studio environment [%ARCH%]
    exit /b 1
)

cl /nologo /EHsc /MD /O2 /utf-8 /I..\..\include /I..\..\src\effect ^
   /Fo"%ARCH_OUT%\\" /Fe:"%ARCH_OUT%\engine_tests.exe" ^
   engine_tests.cpp ^
   ..\..\src\effect\effect_channel.cpp ^
   ..\..\src\effect\effect_data.cpp ^
   ..\..\src\effect\effect_elements.cpp ^
   ..\..\src\effect\effect_renderer.cpp ^
   ..\..\src\effect\effect_runtime.cpp ^
   ..\..\src\effect\ffxi_file.cpp ^
   ..\..\src\effect\palladium_util.cpp ^
   ..\..\src\effect\sound.cpp ^
   ..\..\src\effect\EffectSupport.cpp ^
   /link /SUBSYSTEM:CONSOLE d3d11.lib dxgi.lib d3dcompiler.lib xaudio2.lib ole32.lib winmm.lib user32.lib gdi32.lib advapi32.lib
if %errorlevel% neq 0 (
    echo Build FAILED [%ARCH%]
    exit /b 1
)

echo === Running engine tests [%ARCH%] ===
"%ARCH_OUT%\engine_tests.exe"
if %errorlevel% neq 0 (
    echo Tests FAILED [%ARCH%]
    exit /b 1
)

echo === Building effect support tests [%ARCH%] ===
cl /nologo /EHsc /MD /O2 /utf-8 /I..\..\include /I..\..\src\effect ^
   /Fo"%ARCH_OUT%\\" /Fe:"%ARCH_OUT%\effect_support_tests.exe" ^
   effect_support_tests.cpp ^
   ..\..\src\effect\EffectSupport.cpp ^
   ..\..\src\effect\palladium_util.cpp ^
   /link /SUBSYSTEM:CONSOLE
if %errorlevel% neq 0 (
    echo Build FAILED [%ARCH%]
    exit /b 1
)

echo === Running effect support tests [%ARCH%] ===
"%ARCH_OUT%\effect_support_tests.exe"
if %errorlevel% neq 0 (
    echo Tests FAILED [%ARCH%]
    exit /b 1
)
echo Tests PASSED [%ARCH%]
exit /b 0
