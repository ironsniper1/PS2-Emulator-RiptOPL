@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Get-Covers.ps1" %*
pause
