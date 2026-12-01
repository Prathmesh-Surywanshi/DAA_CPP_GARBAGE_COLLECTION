@echo off
setlocal
pushd "%~dp0"
call run.bat tests\tests.cpp
set "result=%errorlevel%"
popd
exit /b %result%
