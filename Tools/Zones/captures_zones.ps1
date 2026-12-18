param([string]$Zone = "foret_inondee", [string]$Prefix = "", [int]$Warm = 70, [string[]]$Only = @(),
      [string]$Dest = "C:\Users\huglg\Desktop\The Forest Custom\captures_zones")
# Vues d'une zone en jeu autonome, sans fenetre (-RenderOffscreen : ni la souris ni le clavier de Hugo ne sont pris).
# Les points de vue sont dans la fiche de la zone (Tools/Zones/fiche_<zone>.json, cle "vues"). ASCII seulement.
$exe = "C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$proj = Join-Path $root "Selva.uproject"
$shots = Join-Path $root "Saved\Screenshots"
if (-not $Prefix) { $Prefix = $Zone }
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })   # -File passe "a,b" en une seule chaine
$f = Get-Content (Join-Path $PSScriptRoot "fiche_$Zone.json") -Raw -Encoding UTF8 | ConvertFrom-Json
function cm($v) { [int][Math]::Round([double]$v * 100.0) }
$c = @("r.SetRes 1920x1080"); $t = $Warm; $flying = $false; $hour = -1
foreach ($v in $f.vues) {
  if ($Only.Count -gt 0 -and $Only -notcontains $v.nom) { continue }
  if ($v.heure -ne $hour) { $c += "Selva after $t time $($v.heure)"; $hour = $v.heure; $t += 25 }   # l'exposition s'adapte lentement apres un saut d'heure
  if ($v.vol -and -not $flying) { $c += "Selva after $t fly"; $t += 0.5; $flying = $true }
  $c += "Selva after $t tp $(cm $v.pos[0]) $(cm $v.pos[1]) $(cm $v.pos[2])"
  $c += "Selva after $($t + 1.5) lookat $(cm $v.cible[0]) $(cm $v.cible[1]) $(cm $v.cible[2])"; $t += 10
  $c += "Selva after $t shot ${Prefix}_$($v.nom)"; $t += 2
}
$c += "Selva after $($t + 3) quit"
Remove-Item "$shots\${Prefix}_*" -ErrorAction SilentlyContinue
$log = Join-Path $env:TEMP "selva_captures_$Prefix.log"
$a = "`"$proj`" /Game/Maps/L_Ile -game -RenderOffscreen -ResX=1920 -ResY=1080 -abslog=`"$log`" -ExecCmds=`"$($c -join ', ')`""
$p = Start-Process $exe -ArgumentList $a -PassThru
$d = (Get-Date).AddSeconds($t + 300)
while (-not $p.HasExited -and (Get-Date) -lt $d) { Start-Sleep 3 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; "force" }
New-Item -ItemType Directory $Dest -Force | Out-Null
Get-ChildItem $shots -Filter "${Prefix}_*.png" | ForEach-Object { Copy-Item $_.FullName $Dest -Force; "$($_.Name) $([int]($_.Length/1KB)) Ko" }
Select-String -Path $log -Pattern 'GPU crash|Fatal error|\[Perf\]' | Select-Object -Last 8 | ForEach-Object { $_.Line }
