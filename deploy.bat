@echo off
rem Usage: deploy.bat [-SkipBuild] [-Overwrite] [-Zip] [-Config Debug]
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0deploy.ps1" %*
exit /b %ERRORLEVEL%
