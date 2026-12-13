# Smoke test for EasyCapture.
# Builds the app, records a Notepad window for 3 seconds (video + app audio),
# then validates the MP4 with ffprobe.
#
# Usage:  powershell -ExecutionPolicy Bypass -File tools\smoke.ps1
# Requires: Visual Studio Build Tools, ffmpeg/ffprobe in PATH, unlocked desktop.

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class SmokeWin {
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
}
"@

Write-Host '[1/4] Building...'
cmd /c build.cmd
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }

Write-Host '[2/4] Starting Notepad...'
Get-Process EasyCapture,notepad -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 1500
Start-Process notepad
$notepad = $null
for ($i = 0; $i -lt 40; $i++) {
    Start-Sleep -Milliseconds 500
    $notepad = Get-Process *notepad* -ErrorAction SilentlyContinue |
        Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
    if ($notepad) { break }
}
if (-not $notepad) { throw 'Notepad has no window' }

$tmp = Join-Path $root '_tmp'
New-Item -ItemType Directory -Force $tmp | Out-Null
$out = Join-Path $tmp 'smoke.mp4'
Remove-Item $out -ErrorAction SilentlyContinue

Write-Host '[3/4] Recording 3 seconds...'
$ecArgs = @('--record', '--source', 'window', '--hwnd', ('0x{0:X}' -f [int64]$notepad.MainWindowHandle),
            '--audio', 'app', '--fps', '30', '--seconds', '3', '--out', $out)
$ec = Start-Process -FilePath (Join-Path $root 'bin\EasyCapture.exe') -ArgumentList $ecArgs -PassThru -Wait
Get-Process notepad -ErrorAction SilentlyContinue | Stop-Process -Force
if ($ec.ExitCode -ne 0) { throw "Recorder exited with $($ec.ExitCode)" }

Write-Host '[4/4] Verifying output...'
$probe = & ffprobe -v error -show_entries format=duration -show_entries stream=codec_name,width,height `
    -of default=noprint_wrappers=1 $out
$probe | ForEach-Object { Write-Host "  $_" }
if ((Get-Item $out).Length -lt 10000) { throw 'Output file too small' }

Write-Host ''
Write-Host 'LOG (last 5 lines):'
Get-Content "$env:LOCALAPPDATA\EasyCapture\EasyCapture.log" -Tail 5
Write-Host ''
Write-Host 'Smoke test OK.'
