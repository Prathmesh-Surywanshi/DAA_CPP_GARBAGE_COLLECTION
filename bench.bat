@echo off
setlocal
pushd "%~dp0"
call run.bat bench\benchmarks.cpp
set "result=%errorlevel%"
popd
exit /b %result%
