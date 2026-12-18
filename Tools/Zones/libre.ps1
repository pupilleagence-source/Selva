# Attend qu'aucun autre jeu Unreal qui rend (hors -nullrhi) ne tourne, puis 20 s de calme.
$t0 = Get-Date
while ($true) {
  $busy = Get-CimInstance Win32_Process -Filter "Name like 'UnrealEditor%'" | Where-Object { $_.CommandLine -match '-game' -and $_.CommandLine -notmatch 'nullrhi' }
  if (-not $busy) { Start-Sleep 20; $busy = Get-CimInstance Win32_Process -Filter "Name like 'UnrealEditor%'" | Where-Object { $_.CommandLine -match '-game' -and $_.CommandLine -notmatch 'nullrhi' }; if (-not $busy) { break } }
  Start-Sleep 10
  if (((Get-Date) - $t0).TotalMinutes -gt 25) { "attente trop longue, on mesure quand meme"; break }
}
"libre apres $([int]((Get-Date) - $t0).TotalSeconds) s"
