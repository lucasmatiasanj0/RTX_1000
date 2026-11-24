# Peak levels of the rekordbox path through Voicemeeter Banana, to see where a signal stops.
#   Voicemeeter Input (VAIO) strip = input level channels 6..13 (rekordbox ch 1..8)
#   Bus A1 (to the DDJ-FLX4)       = output level channels 0..7
param([int]$Seconds = 6)

$dll = 'C:\Program Files (x86)\VB\Voicemeeter\VoicemeeterRemote64.dll'
Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices;
public static class VML {
  const string D = @"$dll";
  [DllImport(D)] public static extern int VBVMR_Login();
  [DllImport(D)] public static extern int VBVMR_Logout();
  [DllImport(D)] public static extern int VBVMR_IsParametersDirty();
  [DllImport(D)] public static extern int VBVMR_GetLevel(int type, int channel, out float value);
}
"@

[void][VML]::VBVMR_Login()
$vaio = New-Object double[] 8; $a1 = New-Object double[] 8
$end = (Get-Date).AddSeconds($Seconds)
while ((Get-Date) -lt $end) {
  [void][VML]::VBVMR_IsParametersDirty()
  for ($c = 0; $c -lt 8; ++$c) {
    $v = 0; [void][VML]::VBVMR_GetLevel(0, 6 + $c, [ref]$v); $vaio[$c] = [math]::Max($vaio[$c], $v)   # 0 = input, pre-fader
    $v = 0; [void][VML]::VBVMR_GetLevel(3, $c, [ref]$v);     $a1[$c]   = [math]::Max($a1[$c], $v)     # 3 = bus output
  }
  Start-Sleep -Milliseconds 50
}
[void][VML]::VBVMR_Logout()

function Format-Db ($x) { if ($x -le 1e-5) { '  silent' } else { '{0,6:N1} dB' -f (20 * [math]::Log10($x)) } }
'channel   rekordbox -> Voicemeeter Input   Voicemeeter A1 -> FLX4'
for ($c = 0; $c -lt 8; ++$c) {
  $label = switch ($c) { 0 { '1 (master L)' } 1 { '2 (master R)' } 2 { '3 (cue L)' } 3 { '4 (cue R)' } default { "$($c + 1)" } }
  '{0,-13} {1,-30} {2}' -f $label, (Format-Db $vaio[$c]), (Format-Db $a1[$c])
}
