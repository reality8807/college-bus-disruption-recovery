@echo off
setlocal
cd /d "%~dp0"
echo Campus Bus
echo Open http://127.0.0.1:8765/ after the server starts.
echo Press Ctrl+C in this window to stop the server.
where py >nul 2>nul
if not errorlevel 1 (
    py -3 -m http.server 8765 --bind 127.0.0.1 --directory dist
    goto :end
)
where python >nul 2>nul
if not errorlevel 1 (
    python -m http.server 8765 --bind 127.0.0.1 --directory dist
    goto :end
)
echo Python 3 was not found.
pause
:end
