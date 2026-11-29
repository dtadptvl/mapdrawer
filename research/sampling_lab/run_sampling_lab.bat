@echo off
setlocal
set "EXE=%~dp0MapDrawerSamplingLab.exe"
if not exist "%EXE%" (
    set "EXE=%~dp0..\..\build\research\sampling_lab\Release\MapDrawerSamplingLab.exe"
)
if not exist "%EXE%" (
    echo MapDrawerSamplingLab.exe not found. Run build_sampling_lab.bat first.
    exit /b 1
)
start "" "%EXE%"
