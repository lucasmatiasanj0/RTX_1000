# One command to (re)build the whole RTX-1000 audio route in Voicemeeter Banana, e.g. after
# installing, after the DDJ-FLX4 was unplugged, or after Voicemeeter was reset:
#   1. A1 = DDJ-FLX4, insert on channels 7-10 (master + headphone cue through RTX-1000)
#   2. lowest stable latency: KS 64 if available, otherwise WDM 128
#   3. show the VAIO strip routing
# Usage:  powershell -ExecutionPolicy Bypass -File tools\voicemeeter\setup.ps1 [-Mode WDM -Buffer 128]
param([ValidateSet('KS', 'WDM')] [string]$Mode = 'KS', [int]$Buffer = 64)

$here = Split-Path -Parent $MyInvocation.MyCommand.Path

if (-not (Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.FriendlyName -match 'DDJ-FLX4' })) {
  'The DDJ-FLX4 is not connected (Windows does not see it). Plug it in, switch it on, and run this again.'
  return
}

'--- 1. routing (A1 + insert 7-10) ---'
& (Join-Path $here 'setup-routing.ps1') -Apply | Where-Object { $_ -notmatch '^(WDM|KS|MME) ' }
'--- 2. latency (A1 driver mode + buffer) ---'
& (Join-Path $here 'set-output.ps1') -Mode $Mode -Buffer $Buffer
'--- 3. VAIO strip -> A1 ---'
& (Join-Path $here 'check-strip.ps1')
''
'Now (re)start RTX-1000: its status line should show the new buffer and "cue in sync".'
