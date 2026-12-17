@echo off
REM Starts HostExp and opens it in your browser. Run from the HostExp folder:   .\run.bat
start "" cmd /c "timeout /t 2 >nul & start http://localhost:8080"
hostexp.exe
