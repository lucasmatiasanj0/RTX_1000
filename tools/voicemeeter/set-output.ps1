# Choose how Voicemeeter Banana drives the DDJ-FLX4 (hardware output A1), which also sets
# the Insert ASIO buffer RTX-1000 runs at (lower = less latency, but more risk of crackles).
#   -Mode KS  -Buffer 64   lowest latency (kernel streaming)
#   -Mode WDM -Buffer 128  safe fallback (WDM does not go below 128)
param([ValidateSet('KS', 'WDM')] [string]$Mode = 'KS', [int]$Buffer = 64)

$dll = 'C:\Program Files (x86)\VB\Voicemeeter\VoicemeeterRemote64.dll'
Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices; using System.Text;
public static class VMO {
  const string D = @"$dll";
  [DllImport(D)] public static extern int VBVMR_Login();
  [DllImport(D)] public static extern int VBVMR_Logout();
  [DllImport(D)] public static extern int VBVMR_IsParametersDirty();
  [DllImport(D)] public static extern int VBVMR_GetParameterFloat(string name, out float value);
  [DllImport(D)] public static extern int VBVMR_GetParameterStringA(string name, StringBuilder value);
  [DllImport(D)] public static extern int VBVMR_SetParameterFloat(string name, float value);
  [DllImport(D)] public static extern int VBVMR_SetParameterStringA(string name, string value);
  [DllImport(D)] public static extern int VBVMR_Output_GetDeviceNumber();
  [DllImport(D)] public static extern int VBVMR_Output_GetDeviceDescA(int i, out int type, StringBuilder name, StringBuilder hwid);
}
"@

function Wait-Settle { for ($i = 0; $i -lt 30; ++$i) { [void][VMO]::VBVMR_IsParametersDirty(); Start-Sleep -Milliseconds 100 } }

[void][VMO]::VBVMR_Login(); Wait-Settle

# Find the FLX4 for a driver type. Its WDM name contains "DDJ-FLX4"; its KS name is just
# "Linha" (Portuguese Windows' name for its line output), the only such device here.
function Find-Flx4 ([string]$m) {
  $wantType = if ($m -eq 'KS') { 4 } else { 3 }
  $pattern = if ($m -eq 'KS') { '^Linha$|FLX4' } else { 'FLX4' }
  $found = $null
  for ($i = 0; $i -lt [VMO]::VBVMR_Output_GetDeviceNumber(); ++$i) {
    $t = 0; $n = New-Object Text.StringBuilder 512; $h = New-Object Text.StringBuilder 512
    [void][VMO]::VBVMR_Output_GetDeviceDescA($i, [ref]$t, $n, $h)
    if ($t -eq $wantType -and $n.ToString() -match $pattern) { $found = $n.ToString() }
  }
  return $found
}

# Voicemeeter's device list can lag a few seconds behind a change: retry before giving up.
function Find-Flx4Patiently ([string]$m) {
  for ($try = 0; $try -lt 10; ++$try) {
    $d = Find-Flx4 $m
    if ($d) { return $d }
    Start-Sleep -Milliseconds 500; Wait-Settle
  }
  return $null
}

$flx4Connected = [bool](Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.FriendlyName -match 'DDJ-FLX4' })
if (-not $flx4Connected) { 'The DDJ-FLX4 is not connected (Windows does not see it): plug it in and run this again. Nothing changed.'; [void][VMO]::VBVMR_Logout(); return }

$device = Find-Flx4 $Mode
if (-not $device) {
  # A device Voicemeeter already holds in another mode isn't listed: release A1, look again.
  'releasing A1 to look for the FLX4 again...'
  [void][VMO]::VBVMR_SetParameterStringA('Bus[0].device.wdm', ''); [void][VMO]::VBVMR_SetParameterStringA('Bus[0].device.ks', '')
  Wait-Settle
  $device = Find-Flx4Patiently $Mode
}
if (-not $device) {
  # Never leave the FLX4 without audio: fall back to the known-good WDM 128 setup.
  "no $Mode device for the FLX4 found - restoring WDM 128"
  $Mode = 'WDM'; $Buffer = 128
  $device = Find-Flx4Patiently 'WDM'
  if (-not $device) { 'FLX4 not listed by Voicemeeter - restart Voicemeeter and run this again'; [void][VMO]::VBVMR_Logout(); return }
}

$key = $Mode.ToLower()
"set Option.buffer.$key = ${Buffer}: " + [VMO]::VBVMR_SetParameterFloat("Option.buffer.$key", [float]$Buffer)
Wait-Settle
"set A1 = $Mode '$device': " + [VMO]::VBVMR_SetParameterStringA("Bus[0].device.$key", $device)
Wait-Settle

$s = New-Object Text.StringBuilder 512; [void][VMO]::VBVMR_GetParameterStringA('Bus[0].device.name', $s)
$v = 0; [void][VMO]::VBVMR_GetParameterFloat("Option.buffer.$key", [ref]$v)
"A1 now: '$($s.ToString())'  ($Mode buffer $v)"
[void][VMO]::VBVMR_Logout()
