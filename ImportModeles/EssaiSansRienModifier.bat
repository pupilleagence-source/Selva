@echo off
rem Selva - dit ce que ferait l import, sans rien modifier (voir LISEZMOI.txt).
chcp 65001 >nul
cd /d "%~dp0.."
python -I Tools\ImportAuto\importer.py --essai
echo.
pause
