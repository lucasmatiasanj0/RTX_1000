# Read or set Voicemeeter's WDM buffer (which sets the Insert ASIO buffer) via VoicemeeterRemote64.dll.
param([int]$Buffer = 0)

$dll = 'C:\Program Files (x86)\VB\Voicemeeter\VoicemeeterRemote64.dll'
Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices;
public static class VMB {
  const string D = @"$dll";
  [DllImport(D)] public static extern int VBVMR_Login();
  [DllImport(D)] public static extern int VBVMR_Logout();
  [DllImport(D)] public static extern int VBVMR_IsParametersDirty();
  [DllImport(D)] public static extern int VBVMR_GetParameterFloat(string name, out float value);
  [DllImport(D)] public static extern int VBVMR_SetParameterFloat(string name, float value);
}
"@

"login: " + [VMB]::VBVMR_Login()
for ($i = 0; $i -lt 10; ++$i) { [void][VMB]::VBVMR_IsParametersDirty(); Start-Sleep -Milliseconds 100 }
foreach ($n in 'Option.buffer.wdm', 'Option.sr') { $v = 0; $rc = [VMB]::VBVMR_GetParameterFloat($n, [ref]$v); "$n = $v (rc $rc)" }
if ($Buffer -gt 0) {
  "set Option.buffer.wdm = ${Buffer}: " + [VMB]::VBVMR_SetParameterFloat('Option.buffer.wdm', [float]$Buffer)
  for ($i = 0; $i -lt 30; ++$i) { [void][VMB]::VBVMR_IsParametersDirty(); Start-Sleep -Milliseconds 100 }
  $v = 0; [void][VMB]::VBVMR_GetParameterFloat('Option.buffer.wdm', [ref]$v); "Option.buffer.wdm now = $v"
}
[void][VMB]::VBVMR_Logout()
