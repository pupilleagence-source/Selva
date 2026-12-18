param([string]$Prefix = "ile", [int]$Warm = 60, [string[]]$Only = @())
# -Only plage_barque,porche_g1 : ne refaire que ces vues (une touche tapee dans la fenetre de jeu ouvre le menu de partie)
# Vues de L_Ile en jeu autonome (fenetre 1920x1080) : tp / lookat / shot, puis quit. ASCII seulement (PowerShell 5.1).
# Les positions viennent de ile_meta.json (reperes en metres, +X est, +Y sud). Images dans Saved/Screenshots/<Prefix>_*.png
$exe = "C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
$proj = (Resolve-Path (Join-Path $PSScriptRoot "..\..\Selva.uproject")).Path
$shots = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path + "\Saved\Screenshots"
$m = Get-Content (Join-Path $PSScriptRoot "ile_meta.json") -Raw | ConvertFrom-Json
function cm($v) { [int][Math]::Round($v * 100.0) }
$r = $m.reperes; $dj = $m.depart_joueur; $e = [double]$m.echelle_ile
$sd = 1.0; if ($m.echelle_depart) { $sd = [double]$m.echelle_depart }
$cl = $r.clairiere; $ch = $r.cascade_haut; $pg = $r.porche_g1; $bq = $r.barque
# point de vue de la barque : 40 m vers l'interieur ; porche : 40 m devant, cote clairiere
$dx = $dj[0] - $bq[0]; $dy = $dj[1] - $bq[1]; $n = [Math]::Sqrt($dx * $dx + $dy * $dy)
$bvx = $bq[0] + $dx / $n * 40; $bvy = $bq[1] + $dy / $n * 40
$px = $cl[0] - $pg[0]; $py = $cl[1] - $pg[1]; $pn = [Math]::Sqrt($px * $px + $py * $py)
$pvx = $pg[0] + $px / $pn * 40; $pvy = $pg[1] + $py / $pn * 40
$views = @(
  "plage|tp $(cm $dj[0]) $(cm $dj[1])|$(cm $cl[0]) $(cm $cl[1]) 900",
  "plage_barque|tp $(cm $bvx) $(cm $bvy)|$(cm $bq[0]) $(cm $bq[1]) 0",
  "clairiere_cascade|tp $(cm $cl[0]) $(cm $cl[1])|$(cm $ch[0]) $(cm $ch[1]) 3000",
  "porche_g1|tp $(cm $pvx) $(cm $pvy)|$(cm $pg[0]) $(cm $pg[1]) 1500",
  "aerien_depart|FLY $(cm ($cl[0] + 400 * $sd)) $(cm ($cl[1] + 520 * $sd)) $(cm (220 * $sd))|$(cm $cl[0]) $(cm ($cl[1] - 30 * $sd)) 1000",
  "aerien_ile|FLY $(cm (700 * $e)) $(cm (2500 * $e)) $(cm (1500 * $e))|$(cm (-100 * $e)) 0 0"
)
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
