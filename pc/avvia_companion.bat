@echo off
rem Manda i dati di GPU e CPU al companion. Lascia aperta questa finestra.
rem Prima avvia LibreHardwareMonitor con Opzioni > Remote Web Server > Run.
cd /d "%~dp0"
python companion_pc.py %*
pause
