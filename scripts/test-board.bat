@echo off
setlocal
set SCRIPT_DIR=%~dp0
where py >nul 2>nul
if %errorlevel%==0 (
    py -3 "%SCRIPT_DIR%test-board.py" %*
) else (
    python "%SCRIPT_DIR%test-board.py" %*
)
exit /b %errorlevel%
