# Check (and with -Apply, fix) that Voicemeeter Banana's VAIO strip (Strip[3]) goes to A1, unmuted.
param([switch]$Apply)

$dll = 'C:\Program Files (x86)\VB\Voicemeeter\VoicemeeterRemote64.dll'
Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices; using System.Text;
public static class VMS {
  const string D = @"$dll";
  [DllImport(D)] public static extern int VBVMR_Login();
  [DllImport(D)] public static extern int VBVMR_Logout();
  [DllImport(D)] public static extern int VBVMR_IsParametersDirty();
  [DllImport(D)] public static extern int VBVMR_GetParameterFloat(string name, out float value);
  [DllImport(D)] public static extern int VBVMR_GetParameterStringA(string name, StringBuilder value);
  [DllImport(D)] public static extern int VBVMR_SetParameterFloat(string name, float value);
}
"@

function Show-Strip {
  foreach ($n in 'Strip[3].A1', 'Strip[3].B1', 'Strip[3].Mute', 'Strip[3].Gain', 'Bus[0].Mute', 'Bus[0].Gain') { $v = 0; [void][VMS]::VBVMR_GetParameterFloat($n, [ref]$v); "$n = $v" }
  $s = New-Object Text.StringBuilder 512; [void][VMS]::VBVMR_GetParameterStringA('Strip[3].Label', $s); "Strip[3].Label = '$($s.ToString())'"
}

[void][VMS]::VBVMR_Login()
for ($i = 0; $i -lt 10; ++$i) { [void][VMS]::VBVMR_IsParametersDirty(); Start-Sleep -Milliseconds 100 }
Show-Strip
if ($Apply) {
  '--- applying: VAIO strip -> A1 only, unmuted; A1 unmuted ---'
  [void][VMS]::VBVMR_SetParameterFloat('Strip[3].A1', 1); [void][VMS]::VBVMR_SetParameterFloat('Strip[3].B1', 0)
  [void][VMS]::VBVMR_SetParameterFloat('Strip[3].Mute', 0); [void][VMS]::VBVMR_SetParameterFloat('Bus[0].Mute', 0)
  for ($i = 0; $i -lt 20; ++$i) { [void][VMS]::VBVMR_IsParametersDirty(); Start-Sleep -Milliseconds 100 }
  Show-Strip
}
[void][VMS]::VBVMR_Logout()
