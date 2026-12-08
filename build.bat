@echo off
rem Usage: build.bat [all^|client^|server^|editor^|tests ...] [-Test] [-Clean] [-Config Debug]
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" %*
exit /b %ERRORLEVEL%
