@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Test-OnPC.ps1" %*
if errorlevel 1 pause
