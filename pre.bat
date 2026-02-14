@echo off
REM Preprocessing Script for MetroMap Project
REM Usage: pre.bat [tolerance%%]
REM   tolerance%% - Tolerance percentage (default: 3)
REM
REM Examples:
REM   pre.bat        - Use default 3%% tolerance
REM   pre.bat 10     - Use 10%% tolerance
REM   pre.bat 15     - Use 15%% tolerance

setlocal

set TOLERANCE=%~1
set CONFIG=Release

if "%TOLERANCE%"=="" set TOLERANCE=3

set INPUT=..\input\bvg.input.json
set OUTPUT=..\output\preprocessed.json
set MINEDGES=1

echo ========================================
echo MetroMap Preprocessing Script
echo ========================================
echo Tolerance:  %TOLERANCE%%%
echo Config:     %CONFIG%
echo.

REM Navigate to build directory
cd /d "%~dp0build"

REM Build the preprocess target
echo [1/2] Building preprocess target...
cmake --build . --config %CONFIG% --target metro_preprocess
if %ERRORLEVEL% neq 0 (
    echo.
    echo [ERROR] Build failed!
    pause
    exit /b 1
)

echo.
echo [2/2] Running metro_preprocess...
echo ========================================
echo.

bin\%CONFIG%\metro_preprocess.exe %INPUT% %OUTPUT% %TOLERANCE% %MINEDGES%
if %ERRORLEVEL% neq 0 (
    echo.
    echo [ERROR] Preprocessing failed!
    pause
    exit /b 1
)

echo.
echo ========================================
echo Preprocessing completed successfully!
echo Output: output\preprocessed.json
echo ========================================
pause
