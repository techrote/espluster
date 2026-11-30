@echo off
setlocal
py -3 "%~dp0benchctl.py" %*
exit /b %errorlevel%
