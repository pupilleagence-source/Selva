@echo off
rem Selva - lance le bac a sable de test (jeu en fenetre, en hote : un ami peut rejoindre avec JoinGame <ip>).
rem Le projet lance est celui de ce dossier (le .uproject deux niveaux au-dessus). Le code doit etre compile.
set "UE=C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
set "PROJ=%~dp0..\..\Selva.uproject"
if not exist "%UE%" (
  echo Unreal Engine 5.8 introuvable : %UE%
  pause
  exit /b 1
)
start "" "%UE%" "%PROJ%" "/Engine/Maps/Entry?game=/Script/Selva.SelvaBacGameMode?listen" -game -windowed -ResX=1600 -ResY=900
