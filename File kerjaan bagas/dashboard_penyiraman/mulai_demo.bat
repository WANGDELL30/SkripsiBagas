@echo off
cd /d "%~dp0"
if exist ".venv\Scripts\python.exe" (
  ".venv\Scripts\python.exe" app.py --mode demo
) else (
  py app.py --mode demo
)
pause

