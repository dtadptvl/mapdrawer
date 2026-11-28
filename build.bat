@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo Failed to initialize Visual Studio Build Tools x64 environment.
    exit /b 1
)

cmake -S "%~dp0." -B "%~dp0build" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1

cmake --build "%~dp0build" --config Release --target MapDrawer mapdrawer_tests
if errorlevel 1 exit /b 1

copy /Y "%~dp0build\Release\MapDrawer.exe" "%~dp0MapDrawer.exe" >nul
echo Build succeeded: %~dp0MapDrawer.exe
