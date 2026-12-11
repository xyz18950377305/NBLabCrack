@echo off
rem ============================================================
rem
rem  NB Lab Crack - build script
rem
rem ============================================================
setlocal
cd /d "%~dp0"

set "MSYS=D:\msys64\ucrt64\bin"
set "PATH=%MSYS%;%PATH%"

set "SRC=main.c"
set "OUT=NBLabCrack.exe"
set "STAGE=build_stage.exe"

if not exist "%MSYS%\gcc.exe"     goto no_gcc
if not exist "%MSYS%\windres.exe" goto no_windres
if not exist "%SRC%"               goto no_src
if not exist "res.rc"              goto no_rc
if not exist "app.manifest"        goto no_manifest

echo [1/3] resources
windres -i res.rc -o res.o
if errorlevel 1 goto fail

echo [2/3] compile
gcc -municode -mwindows -O2 -s -Wall -Wextra ^
    -finput-charset=UTF-8 ^
    -o "%STAGE%" ^
    "%SRC%" res.o ^
    -lkernel32 -luser32 -lgdi32 -ladvapi32 -lshell32 -lcomctl32
if errorlevel 1 goto fail

echo [3/3] output
if exist "%OUT%" del /f /q "%OUT%"
move /y "%STAGE%" "%OUT%" >nul
if errorlevel 1 goto fail
if exist res.o del /f /q res.o

echo.
echo [OK] %OUT%
exit /b 0

:fail
echo.
echo [FAILED]
if exist "%STAGE%" del /f /q "%STAGE%"
if exist res.o del /f /q res.o
pause
exit /b 1

:no_gcc
echo [ERROR] gcc.exe not found in %MSYS%
echo Set MSYS at the top of this file.
pause
exit /b 1

:no_windres
echo [ERROR] windres.exe not found in %MSYS%
echo Set MSYS at the top of this file.
pause
exit /b 1

:no_src
echo [ERROR] %SRC% not found
pause
exit /b 1

:no_rc
echo [ERROR] res.rc not found
pause
exit /b 1

:no_manifest
echo [ERROR] app.manifest not found
pause
exit /b 1
