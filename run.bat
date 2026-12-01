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
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -I"%~dp0include" "%~1" -o "%~dp0build\%~n1.exe"
if errorlevel 1 exit /b 1
"%~dp0build\%~n1.exe"
exit /b %errorlevel%
