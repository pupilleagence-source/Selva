@echo off
rem Selva - importe les modeles 3D, personnages, animations et textures deposes dans ce dossier (voir LISEZMOI.txt).
chcp 65001 >nul
cd /d "%~dp0.."
python -I Tools\ImportAuto\importer.py %*
echo.
pause
