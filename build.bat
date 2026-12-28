@echo off
setlocal
set "ROOT=%~dp0"
cmake -S "%ROOT%." -B "%ROOT%build" -A x64
if errorlevel 1 exit /b %errorlevel%
cmake --build "%ROOT%build" --config Release --target p4fm_standalone
if errorlevel 1 exit /b %errorlevel%
echo.
echo Built: %ROOT%build\standalone\Release\d3d9.dll
