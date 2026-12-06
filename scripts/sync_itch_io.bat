@echo off
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0sync_itch_io.ps1" %*
exit /b %ERRORLEVEL%
