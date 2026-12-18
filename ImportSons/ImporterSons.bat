@echo off
rem Selva - importe les sons deposes dans ce dossier (voir LISEZMOI.txt).
chcp 65001 >nul
cd /d "%~dp0.."
python -I Tools\Sons\importer_sons.py %*
echo.
pause
