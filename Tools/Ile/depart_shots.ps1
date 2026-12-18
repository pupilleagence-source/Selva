param([string]$Prefix = "depart", [int]$Warm = 60, [string[]]$Only = @())
# -Only plage_barque,porche_g1 : ne refaire que ces vues (une touche tapee dans la fenetre de jeu ouvre le menu de partie)
# Vues de la zone de depart de L_Ile en jeu autonome (fenetre 1920x1080) : tp / lookat / shot, puis quit. ASCII seulement (PowerShell 5.1).
# Les positions viennent de ile_meta.json (reperes en metres, +X est, +Y sud). Images dans Saved/Screenshots/<Prefix>_*.png
$exe = "C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
$proj = (Resolve-Path (Join-Path $PSScriptRoot "..\..\Selva.uproject")).Path
$shots = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path + "\Saved\Screenshots"
# vues de la zone de depart : depart_vues.txt (nom|tp x y ou FLY x y z|cible x y z en cm), ecrit par le script Python des vues
$views = Get-Content (Join-Path $PSScriptRoot "depart_vues.txt")
# -RenderOffscreen : aucune fenetre, donc ni la souris ni le clavier de Hugo ne sont pris ; r.SetRes fixe la taille des images
$c = @("r.SetRes 1920x1080", "Selva time 13"); $t = $Warm; $flying = $false
foreach ($v in $views) {
  $nm, $place, $look = $v -split '\|'
  if ($Only.Count -gt 0 -and $Only -notcontains $nm) { continue }
  if ($place.StartsWith("FLY")) {
    if (-not $flying) { $c += "Selva after $t fly"; $t += 0.5; $flying = $true }
    $place = "tp " + $place.Substring(4)
  }
  $c += "Selva after $t $place"; $c += "Selva after $($t + 1.5) lookat $look"; $t += 9
  $c += "Selva after $t shot ${Prefix}_$nm"; $t += 1.5
}
$c += "Selva after $($t + 3) quit"
if ($Only.Count -gt 0) { foreach ($o in $Only) { Remove-Item "$shots\${Prefix}_$o.png" -ErrorAction SilentlyContinue } }
else { Remove-Item "$shots\${Prefix}_*" -ErrorAction SilentlyContinue }
$log = Join-Path $env:TEMP "selva_shots_$Prefix.log"
$p = Start-Process $exe -ArgumentList @("`"$proj`"", "/Game/Maps/L_Ile", "-game", "-RenderOffscreen", "-ResX=1920", "-ResY=1080", "-abslog=`"$log`"", "-ExecCmds=`"$($c -join ', ')`"") -PassThru
$d = (Get-Date).AddSeconds($t + 240)
while (-not $p.HasExited -and (Get-Date) -lt $d) { Start-Sleep 3 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; "force" }
Get-ChildItem $shots -Filter "${Prefix}_*" | Select-Object Name, Length
Select-String -Path $log -Pattern 'GPU crash|Fatal error' | Select-Object -Last 5 | ForEach-Object { $_.Line }
