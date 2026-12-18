param([string]$Pre = "", [int]$Runs = 3, [int]$Sw = 12, [string]$Tag = "repro", [switch]$NoWait)
# Plusieurs lancements, chacun : cvars $Pre des le depart, puis $Sw bascules Eleve/Epique a l'entree de la zone 1. Compte les plantages GPU.
$exe = "C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
$wt = "C:\Users\huglg\Documents\Unreal Projects\Selva-zones"
$lib = Join-Path $PSScriptRoot "libre.ps1"
$crash = 0
for ($r = 1; $r -le $Runs; $r++) {
  if (-not $NoWait) { & $lib | Out-Null }
  $c = @("r.SetRes 1920x1080", "t.MaxFPS 0", "r.VSync 0")
  if ($Pre) { $c += $Pre.Split(';') }
  $c += "Selva time 13"; $t = 70
  $c += "Selva after $t tp 163305 99907 1683"; $c += "Selva after $($t+1.5) lookat 145876 104127 428"; $t += 6
  for ($i = 0; $i -lt $Sw; $i++) { $c += "Selva after $t scal 3"; $t += 4; $c += "Selva after $t scal 2"; $t += 4 }
  $c += "Selva after $t perf 6"; $t += 9; $c += "Selva after $t quit"
  $log = Join-Path $env:TEMP "selva_${Tag}_$r.log"
  Remove-Item $log -ErrorAction SilentlyContinue
  $a = "`"$wt\Selva.uproject`" /Game/Maps/L_Ile -game -RenderOffscreen -ResX=1920 -ResY=1080 -abslog=`"$log`" -ExecCmds=`"$($c -join ', ')`""
  $pr = Start-Process $exe -ArgumentList $a -PassThru
  $d = (Get-Date).AddSeconds($t + 240)
  while (-not $pr.HasExited -and (Get-Date) -lt $d) { Start-Sleep 3 }
  if (-not $pr.HasExited) { Stop-Process -Id $pr.Id -Force }
  $txt = (Get-Content $log -Raw) -replace "`0", ""
  $n = ([regex]::Matches($txt, 'qualit\S* r\S+gl\S+e sur 3')).Count
  $p = [regex]::Match($txt, '\[Perf\][^\r\n]*').Value
  if ($txt -match 'GPU crash detected|DEVICE_HUNG') { $crash++; "run $r : PLANTAGE apres $n passages en Epique" } elseif ($txt -match 'RequestExit\(0') { "run $r : OK ($n passages) $($p.Substring(0, [Math]::Min(120, $p.Length)))" } else { "run $r : interrompu ($n passages)" }
}
"bilan [$Pre] : $crash plantage(s) sur $Runs lancements"
"FIN"
