param([Parameter(Mandatory = $true)][string]$Script, [string]$Args1 = "", [int]$TimeoutMin = 30)
# Lance un script Python de Tools/Zones dans l'editeur en commandlet (sans fenetre). ASCII seulement (PowerShell 5.1).
# Exemple : powershell -File Tools/Zones/ue_script.ps1 build_zone.py foret_inondee
$exe = "C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$proj = Join-Path $root "Selva.uproject"
# barres obliques dans -script= : sinon "\r..." devient un retour chariot
$py = ((Join-Path $PSScriptRoot $Script) -replace '\\', '/')
$log = Join-Path $env:TEMP ("selva_zones_" + [IO.Path]::GetFileNameWithoutExtension($Script) + ".log")
$scr = $py
if ($Args1) { $scr = "$py $Args1" }
$a = "`"$proj`" -run=pythonscript -script=`"$scr`" -unattended -nop4 -nosplash -AllowCommandletRendering -abslog=`"$log`""
$p = Start-Process $exe -ArgumentList $a -PassThru -WindowStyle Hidden
$d = (Get-Date).AddMinutes($TimeoutMin)
while (-not $p.HasExited -and (Get-Date) -lt $d) { Start-Sleep 3 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; "force (delai depasse)" }
Select-String -Path $log -Pattern '\[Zones\]|Error:|Traceback|Exception' | Select-Object -Last 40 | ForEach-Object { $_.Line }
