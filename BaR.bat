@echo off
REM ============================================================
REM  MetroMap Build and Run
REM  Usage: BaR.bat <dataset> [stage] [config]
REM
REM  dataset : corresponds to input file and output folder name
REM            e.g.  bvg         -> input\bvg.input.json
REM                  bvg_uniform -> input\bvg.input_uniform.json
REM                  stockholm   -> input\stockholm.input.json
REM  stage   : preprocess | octilinear | uniform | all  (default: all)
REM  config  : Debug | Release  (default: Release)
REM
REM  Outputs go to  output\<dataset>\
REM ============================================================

setlocal enabledelayedexpansion

set DATASET=%1
set STAGE=%2
set CONFIG=%3

if "%DATASET%"=="" (
    echo [ERROR] No dataset specified.
    echo Usage: BaR.bat ^<dataset^> [stage] [config]
    echo.
    echo Available datasets:
    for %%F in ("%~dp0input\*.input.json") do echo   %%~nF
    pause
    exit /b 1
)

if "%STAGE%"==""  set STAGE=all
if "%CONFIG%"=="" set CONFIG=Release

REM Determine input file:
REM   If dataset ends with _uniform -> input\<base>.input_uniform.json
REM   Otherwise                     -> input\<dataset>.input.json
set INPUT_FILE=%~dp0input\%DATASET%.input.json
set _DS_CHECK=%DATASET%
if "!_DS_CHECK:~-8!"=="_uniform" (
    set _BASE=!_DS_CHECK:~0,-8!
    set INPUT_FILE=%~dp0input\!_BASE!.input_uniform.json
)

if not exist "%INPUT_FILE%" (
    echo [ERROR] Input file not found: %INPUT_FILE%
    pause
    exit /b 1
)

REM Output directory for this dataset
set OUTDIR=%~dp0output\%DATASET%
if not exist "%OUTDIR%" mkdir "%OUTDIR%"

REM Intermediate file paths
set PRE_JSON=%OUTDIR%\preprocessed.json
set OCTI_JSON=%OUTDIR%\octilinear_optimized.json
set UNIF_JSON=%OUTDIR%\uniform_optimized.json

echo ============================================================
echo  MetroMap Pipeline
echo ============================================================
echo  Dataset : %DATASET%
echo  Input   : %INPUT_FILE%
echo  Stage   : %STAGE%
echo  Config  : %CONFIG%
echo  Out dir : %OUTDIR%
echo ============================================================
echo.

REM --- Determine which stages to run ---------------------------
set RUN_PRE=0
set RUN_OCTI=0
set RUN_UNIF=0

if "%STAGE%"=="all"         set RUN_PRE=1  & set RUN_OCTI=1  & set RUN_UNIF=1
if "%STAGE%"=="preprocess"  set RUN_PRE=1
if "%STAGE%"=="octilinear"  set RUN_OCTI=1
if "%STAGE%"=="uniform"     set RUN_UNIF=1

if %RUN_PRE%==0 if %RUN_OCTI%==0 if %RUN_UNIF%==0 (
    echo [ERROR] Unknown stage: %STAGE%
    echo Valid stages: preprocess, octilinear, uniform, all
    pause
    exit /b 1
)

REM --- Build needed targets ------------------------------------
cd /d "%~dp0build"

if %RUN_PRE%==1 (
    echo [BUILD] metro_preprocess ...
    cmake --build . --config %CONFIG% --target metro_preprocess
    if !ERRORLEVEL! neq 0 ( echo [ERROR] Build failed. & pause & exit /b 1 )
)
if %RUN_OCTI%==1 (
    echo [BUILD] metro_octilinear ...
    cmake --build . --config %CONFIG% --target metro_octilinear
    if !ERRORLEVEL! neq 0 ( echo [ERROR] Build failed. & pause & exit /b 1 )
)
if %RUN_UNIF%==1 (
    echo [BUILD] metro_uniform ...
    cmake --build . --config %CONFIG% --target metro_uniform
    if !ERRORLEVEL! neq 0 ( echo [ERROR] Build failed. & pause & exit /b 1 )
)

cd /d "%~dp0"

REM --- Stage 1: Preprocess -------------------------------------
if %RUN_PRE%==1 (
    echo.
    echo [Stage 1/3] Preprocess
    echo -----------------------------------------------------------
    build\bin\%CONFIG%\metro_preprocess.exe "%INPUT_FILE%" "%PRE_JSON%"
    if !ERRORLEVEL! neq 0 ( echo [ERROR] Preprocess failed. & pause & exit /b 1 )

    echo.
    echo [VIZ] Preprocessed ...
    python "%~dp0visualize.py" "%PRE_JSON%" "%OUTDIR%\preprocessed.svg"
    python "%~dp0visualize.py" "%OUTDIR%\preprocessed_endpoints.json" "%OUTDIR%\preprocessed_endpoints.svg"
)

REM --- Stage 2: Octilinear -------------------------------------
if %RUN_OCTI%==1 (
    echo.
    echo [Stage 2/3] Octilinear Optimization
    echo -----------------------------------------------------------
    if not exist "%PRE_JSON%" (
        echo [ERROR] Preprocessed input not found: %PRE_JSON%
        echo         Run stage 'preprocess' first, or use stage 'all'.
        pause
        exit /b 1
    )
    build\bin\%CONFIG%\metro_octilinear.exe "%PRE_JSON%" "%OCTI_JSON%"
    if !ERRORLEVEL! neq 0 ( echo [ERROR] Octilinear failed. & pause & exit /b 1 )

    echo.
    echo [VIZ] Octilinear ...
    python "%~dp0visualize.py" "%OCTI_JSON%" "%OUTDIR%\octilinear_optimized.svg"
)

REM --- Stage 3: Uniform ----------------------------------------
if %RUN_UNIF%==1 (
    echo.
    echo [Stage 3/3] Uniform Spacing Optimization
    echo -----------------------------------------------------------
    if not exist "%OCTI_JSON%" (
        echo [ERROR] Octilinear input not found: %OCTI_JSON%
        echo         Run stage 'octilinear' first, or use stage 'all'.
        pause
        exit /b 1
    )
    build\bin\%CONFIG%\metro_uniform.exe "%OCTI_JSON%" "%UNIF_JSON%"
    if !ERRORLEVEL! neq 0 ( echo [ERROR] Uniform failed. & pause & exit /b 1 )

    echo.
    echo [VIZ] Uniform ...
    python "%~dp0visualize.py" "%UNIF_JSON%" "%OUTDIR%\uniform_optimized.svg"
)

echo.
echo ============================================================
echo  Done!  Outputs in: %OUTDIR%
echo ============================================================
pause
