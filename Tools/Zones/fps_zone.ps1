param([string]$Zone = "foret_inondee", [string[]]$Vues = @("entree_varzea", "station_exterieur", "chenal_noir"),
      [string]$Out = "", [string[]]$Extra = @(), [string[]]$Quals = @(3, 1, 0))
# Images par seconde d'une zone en jeu autonome, sans fenetre : Epique (3), Moyen (1), Bas (0) a chaque point de vue.
# Points de vue : fiche de la zone (Tools/Zones/fiche_<zone>.json, cle "vues"). ASCII seulement (PowerShell 5.1).
$exe = "C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$proj = Join-Path $root "Selva.uproject"
$Vues = @($Vues | ForEach-Object { $_ -split ',' })   # -File passe "a,b,c" en une seule chaine
$Quals = @($Quals | ForEach-Object { "$_" -split ',' } | ForEach-Object { [int]$_ })
$f = Get-Content (Join-Path $PSScriptRoot "fiche_$Zone.json") -Raw -Encoding UTF8 | ConvertFrom-Json
function cm($v) { [int][Math]::Round([double]$v * 100.0) }
$c = @("r.SetRes 1920x1080", "t.MaxFPS 0", "r.VSync 0", "Selva time 13") + $Extra; $t = 70
foreach ($v in $f.vues) {
  if ($Vues -notcontains $v.nom) { continue }
  $c += "Selva after $t tp $(cm $v.pos[0]) $(cm $v.pos[1]) $(cm $v.pos[2])"
  $c += "Selva after $($t + 1.5) lookat $(cm $v.cible[0]) $(cm $v.cible[1]) $(cm $v.cible[2])"; $t += 6
  foreach ($q in $Quals) {
    $c += "Selva after $t scal $q"; $t += 6
    $c += "Selva after $t perf 10"; $t += 12
  }
}
$c += "Selva after $($t + 2) quit"
$log = Join-Path $env:TEMP "selva_fps_$Zone.log"
Remove-Item $log -ErrorAction SilentlyContinue
$a = "`"$proj`" /Game/Maps/L_Ile -game -RenderOffscreen -ResX=1920 -ResY=1080 -abslog=`"$log`" -ExecCmds=`"$($c -join ', ')`""
$p = Start-Process $exe -ArgumentList $a -PassThru
$d = (Get-Date).AddSeconds($t + 300)
while (-not $p.HasExited -and (Get-Date) -lt $d) { Start-Sleep 3 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; "force" }
$r = Select-String -Path $log -Pattern '\[Perf\]|GPU crash|Fatal error' | ForEach-Object { $_.Line }
$r
if ($Out) { $r | Set-Content -Encoding utf8 $Out }
