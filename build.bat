@echo off
setlocal enabledelayedexpansion
cd /d "%~dp0"

echo ============================================================
echo  FrameWindowAnalyzer build script
echo ============================================================

set "GEN="
where ninja >nul 2>nul
if %ERRORLEVEL%==0 (
    set "GEN=Ninja"
) else (
    set "GEN=Visual Studio 17 2022"
)

rem ---------------------------------------------------------------
rem Geode SDK detection (environment variable, or a local ./geode)
rem ---------------------------------------------------------------
set "SDK=%GEODE_SDK%"

rem Strip surrounding quotes that "Copy as path" adds to the value, then a
rem trailing backslash. The order matters: an environment variable can never
rem contain a literal quote, so only a hand-edited value needs the strip, and
rem pulling the trailing separator off a still-quoted path would break it.
if defined SDK (
    if "!SDK:~0,1!"=="\"" (
        set "SDK=!SDK:~1,-1!"
    ) else (
        if "!SDK:~-1!"=="\" set "SDK=!SDK:~0,-1!"
    )
)

if defined SDK (
    if exist "!SDK!\CMakeLists.txt" (
        echo Geode SDK found: !SDK!
    ) else (
        echo.
        echo [WARN] GEODE_SDK is set to:
        echo        !SDK!
        echo        but that folder has no CMakeLists.txt.
        echo        Point GEODE_SDK at the folder "geode sdk install" created
        echo        ^(the one containing CMakeLists.txt, cmake\, loader\, bin\^),
        echo        or "set GEODE_SDK=" to build fwacli only.
        echo.
        set "SDK="
    )
)

if not exist build mkdir build

echo.
echo [1/2] Building fwacli ^(standalone, zero-Geode-dependency^)
cmake -S . -B build -G "%GEN%" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 goto :fail
cmake --build build --config Release --target fwacli
if errorlevel 1 goto :fail

if defined SDK (
    echo.
    echo [2/2] Building FrameWindowAnalyzer.geode ...
    echo       TIP: delete the "build" folder if you just updated the SDK.
    cmake -S . -B build -G "%GEN%" -DCMAKE_BUILD_TYPE=Release -DGEODE_SDK="!SDK!"
    if errorlevel 1 goto :fail_sdk
    cmake --build build --config Release --target FrameWindowAnalyzer
    if errorlevel 1 goto :fail_sdk

    where geode >nul 2>nul
    if %ERRORLEVEL%==0 (
        geode package --path .
        if errorlevel 1 goto :fail_sdk
    ) else (
        echo geode CLI not found on PATH - searching for the built .geode artifact
    )

    if not exist build\dist mkdir build\dist
    for /r build %%F in (*.geode) do copy /y "%%F" build\dist\ >nul
    echo Packaged artifacts copied to build\dist\
) else (
    echo.
    echo GEODE_SDK is not set - skipping the Geode mod target.
    echo To build the mod: set GEODE_SDK=C:\path\to\geode\sdk
)

echo.
echo ============================================================
echo  BUILD OK
echo ============================================================
exit /b 0

:fail_sdk
echo.
echo ============================================================
echo  GEODE BUILD FAILED
echo ============================================================
echo  fwacli built fine; only the mod target failed.
echo  Most common causes on a fresh SDK update:
echo    * stale CMake cache    -^> delete the build folder and retry
echo    * Geode version gap    -^> mod.json "geode" must match
echo                              the SDK, and "gd" must match its
echo                              supported GD version
echo    * missing binaries     -^> run: geode sdk install-binaries
echo    * Geode CLI missing    -^> run: geode sdk install
echo    * MSVC too old         -^> Geode 5.x needs MSVC 19.44+ or
echo                              Visual Studio 2026
echo  Add -DGEODE_DISABLE_CLI_CALLS=ON to skip the CLI checks.
echo ============================================================
exit /b 1

:fail
echo.
echo ============================================================
echo  BUILD FAILED (exit code %ERRORLEVEL%)
echo ============================================================
exit /b 1
