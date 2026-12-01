@echo off
setlocal
if "%~1"=="" (
  echo Usage: run.bat path\to\program.cpp
  exit /b 2
)
if not exist "%~1" (
  echo File missing: "%~1"
  exit /b 2
)
if not exist "%~dp0build" mkdir "%~dp0build"
set "mode_flags=-O2"
findstr /l /c:"gclab/transparent.hpp" "%~1" >nul
if not errorlevel 1 set "mode_flags=-O0 -g -fno-omit-frame-pointer -DGCLAB_WRAP_MAIN -Wl,--wrap,main -static-libstdc++ -static-libgcc"
g++ -std=c++17 %mode_flags% -Wall -Wextra -Wpedantic -I"%~dp0include" "%~1" -o "%~dp0build\%~n1.exe"
if errorlevel 1 exit /b 1
"%~dp0build\%~n1.exe"
exit /b %errorlevel%
