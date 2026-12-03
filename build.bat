@echo off
setlocal
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" %*
set "code=%ERRORLEVEL%"
echo.
echo Script exit code: %code%
pause
exit /b %code%
