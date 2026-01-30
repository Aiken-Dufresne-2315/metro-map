@echo off
setlocal

echo ========================================
echo  Metro Map Layout Optimizer
echo ========================================
echo.

:: 设置输入输出路径
set INPUT=input\bvg.input.json
set OUTPUT_JSON=output\optimized.json
set OUTPUT_PNG=output\optimized.png

:: 步骤1: 编译
echo [1/3] Compiling...
cmake --build build --config Release --target metro_optimize
if errorlevel 1 (
    echo ERROR: Compilation failed!
    pause
    exit /b 1
)
echo Compilation successful.
echo.

:: 步骤2: 运行优化
echo [2/3] Running optimizer...
build\bin\Release\metro_optimize.exe %INPUT% %OUTPUT_JSON%
if errorlevel 1 (
    echo ERROR: Optimization failed!
    pause
    exit /b 1
)
echo Optimization complete.
echo.

:: 步骤3: 可视化
echo [3/3] Generating visualization...
python visualize_json.py %OUTPUT_JSON%
if errorlevel 1 (
    echo ERROR: Visualization failed!
    pause
    exit /b 1
)
echo Visualization complete.
echo.

echo Done!
pause
