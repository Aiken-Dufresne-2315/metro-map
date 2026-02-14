@echo off
REM Build and Run Script for MetroMap Project
REM Usage: build_and_run.bat [target] [config]
REM   target: octilinear, preprocess, json_reader (default: octilinear)
REM   config: Debug, Release (default: Release)

setlocal

set TARGET=%1
set CONFIG=%2

if "%TARGET%"=="" set TARGET=octilinear
if "%CONFIG%"=="" set CONFIG=Release

echo ========================================
echo MetroMap Build and Run Script
echo ========================================
echo Target: %TARGET%
echo Config: %CONFIG%
echo.

REM Navigate to build directory
cd /d "%~dp0build"

REM Build the project
echo [1/3] Building project...
cmake --build . --config %CONFIG% --target metro_%TARGET%
if %ERRORLEVEL% neq 0 (
    echo.
    echo [ERROR] Build failed!
    pause
    exit /b 1
)

echo.
echo [2/3] Build successful!
echo.

REM Run the executable based on target
echo [3/3] Running metro_%TARGET%...
echo ========================================
echo.

REM Change back to project root for consistent paths
cd /d "%~dp0"

if "%TARGET%"=="octilinear" (
    build\bin\%CONFIG%\metro_octilinear.exe
) else if "%TARGET%"=="preprocess" (
    build\bin\%CONFIG%\metro_preprocess.exe input\bvg.input.json
) else if "%TARGET%"=="json_reader" (
    build\bin\%CONFIG%\json_reader_example.exe input\bvg.input.json
) else (
    echo [ERROR] Unknown target: %TARGET%
    echo Valid targets: octilinear, preprocess, json_reader
    pause
    exit /b 1
)

if %ERRORLEVEL% neq 0 (
    echo.
    echo [ERROR] Execution failed!
    pause
    exit /b 1
)

REM Run visualization if octilinear target completed
if "%TARGET%"=="octilinear" (
    echo.
    echo [4/4] Running visualization...
    cd /d "%~dp0"
    python visualize.py output\octilinear_optimized.json
    if %ERRORLEVEL% neq 0 (
        echo [WARNING] Visualization failed, but optimization completed.
    )
)

if "%TARGET%"=="preprocess" (
    echo.
    echo [4/4] Running visualization of preprocessed output...
    cd /d "%~dp0"
    python visualize.py output\preprocessed.json
    if %ERRORLEVEL% neq 0 (
        echo [WARNING] Visualization failed, but preprocessing completed.
    )
)

echo.
echo ========================================
echo Completed successfully!
echo ========================================
pause
