@echo off
rem Selva - defait le dernier import (voir LISEZMOI.txt).
chcp 65001 >nul
cd /d "%~dp0.."
python -I Tools\ImportAuto\importer.py --annuler
echo.
pause
