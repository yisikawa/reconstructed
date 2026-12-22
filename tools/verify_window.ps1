param(
  [string]$Exe = (Join-Path $PSScriptRoot "..\ffxitool5_rebuilt.exe"),
  [string]$WorkDir = (Split-Path ([IO.Path]::GetFullPath((Join-Path $PSScriptRoot "..\ffxitool5_rebuilt.exe")))),
  [int]$WaitMs = 5000,
  [string]$Out = (Join-Path $PSScriptRoot "..\screenshots\shot.png"),
  [switch]$SendM,
  [switch]$Close
)
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class Win {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
}
"@
$p = Start-Process -FilePath $Exe -WorkingDirectory $WorkDir -PassThru
Start-Sleep -Milliseconds $WaitMs
$p.Refresh()
$h = $p.MainWindowHandle
$title = $p.MainWindowTitle
$alive = -not $p.HasExited
"TITLE_INITIAL=$title"
$green = 0
if ($h -ne [IntPtr]::Zero) {
  $r = New-Object 'Win+RECT'
  [void][Win]::GetWindowRect($h, [ref]$r)
  $w = $r.Right - $r.Left; $hh = $r.Bottom - $r.Top
  if ($w -gt 0 -and $hh -gt 0) {
    $bmp = New-Object System.Drawing.Bitmap $w, $hh
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, $bmp.Size)
    $g.Dispose()
    $outDir = Split-Path -Parent $Out
    if ($outDir -and -not (Test-Path $outDir)) { [void](New-Item -ItemType Directory -Force $outDir) }
    $bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
    for ($y = 0; $y -lt $hh; $y += 2) {
      for ($x = 0; $x -lt $w; $x += 2) {
        $c = $bmp.GetPixel($x, $y)
        if ($c.G -gt ($c.R + 20) -and $c.G -gt ($c.B + 20) -and $c.G -gt 40) { $green++ }
      }
    }
    $bmp.Dispose()
  }
}
if ($SendM -and $h -ne [IntPtr]::Zero) {
  [void][Win]::PostMessage($h, 0x0100, [IntPtr][int][char]'m', [IntPtr]::Zero)
  Start-Sleep -Milliseconds 1500
  $p.Refresh(); $title = $p.MainWindowTitle
}
if ($Close -and -not $p.HasExited) {
  [void]$p.CloseMainWindow()
  [void]$p.WaitForExit(5000)
}
$code = if ($p.HasExited) { $p.ExitCode } else { $null }
if (-not $p.HasExited) { $p.Kill() }
"TITLE=$title"
"ALIVE=$alive"
"GREEN=$green"
if ($null -ne $code) { "EXIT=$code" }
