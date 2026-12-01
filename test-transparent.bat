@echo off
setlocal
pushd "%~dp0"
set "failed=0"
for %%F in (lost_cycle leaked_chain global_root vector_roots allocation_forms) do (
  echo ==== %%F ====
  call run.bat "tests\transparent\%%F.cpp"
  if errorlevel 1 set "failed=1"
)
popd
exit /b %failed%
