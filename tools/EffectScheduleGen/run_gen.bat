@echo off
setlocal
rem Generates List\Effect\ScheduleEffects\pc_schedules.txt and npc_schedules.txt.
rem Usage: run_gen.bat [ffxiDir] [repoRoot]
rem   ffxiDir  : default "C:\Program Files (x86)\PlayOnline\SquareEnix\FINAL FANTASY XI"
rem   repoRoot : default two levels above this script (repository root)
set "HERE=%~dp0"
for %%I in ("%~dp0..\..") do set "DEFAULT_REPO=%%~fI"
set "FFXI=%~1"
if "%FFXI%"=="" set "FFXI=C:\Program Files (x86)\PlayOnline\SquareEnix\FINAL FANTASY XI"
set "REPO=%~2"
if "%REPO%"=="" set "REPO=%DEFAULT_REPO%"
set "EXE=%HERE%bin\EffectScheduleGen.exe"
if not exist "%EXE%" (
    echo EffectScheduleGen.exe not found: "%EXE%"
    echo Run build_gen.bat first.
    exit /b 1
)
"%EXE%" --ffxi "%FFXI%" --repo "%REPO%"
exit /b %errorlevel%
