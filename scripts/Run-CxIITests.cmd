@echo off
@rem SPDX-License-Identifier: GPL-3.0-only
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0Run-CxIITests.ps1" -CliPath "%~dp0bin\nRemoteII-cli.exe" %*
set "result=%errorlevel%"
echo.
echo Test process finished. Report paths are printed above.
pause
exit /b %result%
