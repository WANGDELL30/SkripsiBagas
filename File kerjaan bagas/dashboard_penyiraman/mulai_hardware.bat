@echo off
cd /d "%~dp0"
if exist ".venv\Scripts\python.exe" (
  ".venv\Scripts\python.exe" app.py --mode hardware
) else (
  py app.py --mode hardware
)
pause

