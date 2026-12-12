@echo off
@rem SPDX-License-Identifier: GPL-3.0-only
setlocal
set "backend=usb"
if /i "%~1"=="navnet" set "backend=navnet"
set "result=%LOCALAPPDATA%\nRemoteII\test-results\remote-%RANDOM%-%RANDOM%"
echo This sends Down and Up. Use a list with another item below the selection.
echo Screenshots: %result%
"%~dp0bin\nRemoteII-cli.exe" --backend %backend% --remote-test "%result%"
set "status=%errorlevel%"
if not "%status%"=="0" goto done
"%~dp0bin\nRemoteII-cli.exe" --backend %backend% --probe
set "status=%errorlevel%"
:done
echo Exit code: %status%. Check before.png, down.png and up.png for the selection movement.
pause
exit /b %status%
