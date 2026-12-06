@echo off
setlocal enabledelayedexpansion
cd /d "%~dp0\.."

where cmake >nul 2>nul
if not errorlevel 1 (
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    if not errorlevel 1 (
        cmake --build build --config Release --target ngc_template_smoke --parallel
        if not errorlevel 1 goto :run_smoke
    )
)

set "VCVARS="
for %%E in (BuildTools Community Professional Enterprise) do (
    if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" (
        set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
        goto :found_vs
    )
    if exist "C:\Program Files\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" (
        set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
        goto :found_vs
    )
)

:found_vs
if "%VCVARS%"=="" (
    echo [ERROR] Neither CMake+VS2022 nor vcvars64.bat found.
    exit /b 1
)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1

if not exist build\Release mkdir build\Release
cl.exe /nologo /std:c++20 /O2 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I include tests\test_template_smoke.cpp src\runtime\ngc_logger.cpp /Fe:build\Release\ngc_template_smoke.exe user32.lib
if errorlevel 1 exit /b 1

:run_smoke
if exist build\Release\ngc_template_smoke.exe (
    build\Release\ngc_template_smoke.exe
    exit /b !errorlevel!
)
exit /b 1
