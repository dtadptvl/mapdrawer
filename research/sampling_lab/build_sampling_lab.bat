@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo Failed to initialize Visual Studio Build Tools x64 environment.
    exit /b 1
)

set "ROOT_DIR=%~dp0..\.."
cmake -S "%ROOT_DIR%" -B "%ROOT_DIR%\build" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1

cmake --build "%ROOT_DIR%\build" --config Release --target MapDrawerSamplingLab sampling_lab_tests
if errorlevel 1 exit /b 1

set "EXE=%ROOT_DIR%\build\research\sampling_lab\Release\MapDrawerSamplingLab.exe"
if not exist "%EXE%" set "EXE=%ROOT_DIR%\build\research\sampling_lab\MapDrawerSamplingLab.exe"
copy /Y "%EXE%" "%~dp0MapDrawerSamplingLab.exe" >nul
if errorlevel 1 exit /b 1
echo Build succeeded: %~dp0MapDrawerSamplingLab.exe
