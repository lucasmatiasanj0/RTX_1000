# Configure Voicemeeter Banana for RTX-1000 through VoicemeeterRemote64.dll:
#   A1 = DDJ-FLX4 (WDM), insert enabled on the Voicemeeter Input (VAIO) channels 1-4
#   = insert channels 7-10: master (7/8) AND headphone cue (9/10), so both take the
#   same route through RTX-1000 and stay in time with each other.
param([switch]$Apply)

$dll = 'C:\Program Files (x86)\VB\Voicemeeter\VoicemeeterRemote64.dll'
Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices; using System.Text;
public static class VM {
  const string D = @"$dll";
  [DllImport(D)] public static extern int VBVMR_Login();
  [DllImport(D)] public static extern int VBVMR_Logout();
  [DllImport(D)] public static extern int VBVMR_RunVoicemeeter(int type);
  [DllImport(D)] public static extern int VBVMR_GetVoicemeeterType(out int type);
  [DllImport(D)] public static extern int VBVMR_IsParametersDirty();
  [DllImport(D)] public static extern int VBVMR_GetParameterFloat(string name, out float value);
  [DllImport(D)] public static extern int VBVMR_GetParameterStringA(string name, StringBuilder value);
  [DllImport(D)] public static extern int VBVMR_SetParameterFloat(string name, float value);
  [DllImport(D)] public static extern int VBVMR_SetParameterStringA(string name, string value);
  [DllImport(D)] public static extern int VBVMR_Output_GetDeviceNumber();
  [DllImport(D)] public static extern int VBVMR_Output_GetDeviceDescA(int i, out int type, StringBuilder name, StringBuilder hwid);
}
"@

$types = @{ 1 = 'MME'; 3 = 'WDM'; 4 = 'KS'; 5 = 'ASIO' }
$login = [VM]::VBVMR_Login(); "login: $login (0 = connected, 1 = Voicemeeter not running)"
if ($login -eq 1) { "starting Voicemeeter Banana: " + [VM]::VBVMR_RunVoicemeeter(2); Start-Sleep -Seconds 4 }
$t = 0; [void][VM]::VBVMR_GetVoicemeeterType([ref]$t); "running type: $t (1 Voicemeeter, 2 Banana, 3 Potato)"
for ($i = 0; $i -lt 20; ++$i) { [void][VM]::VBVMR_IsParametersDirty(); Start-Sleep -Milliseconds 100 }

"--- output devices Voicemeeter can use ---"
$flx = $null
for ($i = 0; $i -lt [VM]::VBVMR_Output_GetDeviceNumber(); ++$i) {
  $ty = 0; $n = New-Object Text.StringBuilder 512; $h = New-Object Text.StringBuilder 512
  [void][VM]::VBVMR_Output_GetDeviceDescA($i, [ref]$ty, $n, $h)
  "{0,-4} {1}" -f $types[$ty], $n.ToString()
  if ($ty -eq 3 -and $n.ToString() -match 'FLX4') { $flx = $n.ToString() }
}

function Show-State {
  $s = New-Object Text.StringBuilder 512; [void][VM]::VBVMR_GetParameterStringA('Bus[0].device.name', $s); "A1 device now: '$($s.ToString())'"
  foreach ($ch in 6, 7, 8, 9) { $v = 0; [void][VM]::VBVMR_GetParameterFloat("Patch.Insert[$ch]", [ref]$v); "insert channel $($ch + 1): $v" }
}

if ($Apply) {
  if ($flx) { "set A1 = WDM '$flx': " + [VM]::VBVMR_SetParameterStringA('Bus[0].device.wdm', $flx) } else { 'no WDM device with FLX4 in its name - A1 left unchanged' }
  foreach ($ch in 6, 7, 8, 9) { "enable insert channel $($ch + 1): " + [VM]::VBVMR_SetParameterFloat("Patch.Insert[$ch]", 1.0) }
  for ($i = 0; $i -lt 30; ++$i) { [void][VM]::VBVMR_IsParametersDirty(); Start-Sleep -Milliseconds 100 }
}
Show-State
[void][VM]::VBVMR_Logout()
