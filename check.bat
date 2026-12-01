@echo off
setlocal
if "%~1"=="" (
  echo Usage: check.bat path\to\program.cpp
  exit /b 2
)
if not exist "%~dp0build" mkdir "%~dp0build"
echo [HEURISTIC] Compiler unused-declaration check for "%~1"
g++ -std=c++17 -Wall -Wextra -Wunused-variable -Wunused-function -Wunused-parameter -I"%~dp0include" -c "%~1" -o "%~dp0build\check.o" 2>"%~dp0build\check.log"
set "result=%errorlevel%"
type "%~dp0build\check.log"
echo Compiler warning lines:
find /c "warning:" <"%~dp0build\check.log"
echo Compiler exit code: %result%
exit /b %result%
