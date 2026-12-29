@echo off
setlocal
cd /d "%~dp0"
echo BMTC Bus Disruption Recovery
echo Serving this folder: %CD%
echo Open http://127.0.0.1:8766/ after the server starts.
echo Press Ctrl+C here to stop the server.
echo.
where py >nul 2>nul
if not errorlevel 1 (
  py -3 -m http.server 8766 --bind 127.0.0.1 --directory "%~dp0"
  goto :end
)
where python >nul 2>nul
if not errorlevel 1 (
  python -m http.server 8766 --bind 127.0.0.1 --directory "%~dp0"
  goto :end
)
echo Python 3 was not found. Install Python 3, then run this file again.
pause
:end
endlocal
