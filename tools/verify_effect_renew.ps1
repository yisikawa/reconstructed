param(
  [string]$Exe = (Join-Path $PSScriptRoot "..\ffxitool5_rebuilt.exe"),
  [string]$EffectList = (Join-Path $PSScriptRoot "..\effect_renew.txt"),
  [int]$TimeoutMs = 8000,
  [int]$KeyWaitMs = 500
)

Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class EffectRenewWin {
  [DllImport("user32.dll", CharSet = CharSet.Ansi)] public static extern IntPtr FindWindowA(string lpClassName, string lpWindowName);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr hDlg, int nIDDlgItem);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageA(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
  [DllImport("user32.dll", EntryPoint = "SendMessageA", CharSet = CharSet.Ansi)] public static extern IntPtr SendMessageString(IntPtr hWnd, uint Msg, IntPtr wParam, StringBuilder lParam);
  [DllImport("user32.dll", CharSet = CharSet.Ansi)] public static extern int GetWindowTextA(IntPtr hWnd, StringBuilder lpString, int nMaxCount);
  [DllImport("user32.dll")] public static extern bool PostMessageA(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
}
"@

$WM_KEYDOWN      = 0x100
$LB_GETCOUNT     = 0x18B
$LB_GETCURSEL    = 0x188
$LB_GETTEXT      = 0x189
$LB_GETTEXTLEN   = 0x18A
$IDC_PANEL_LIST  = 2002

$script:fail = 0
function Check([bool]$cond, [string]$name) {
  if ($cond) { Write-Output "PASS: $name" }
  else { Write-Output "FAIL: $name"; $script:fail++ }
}

function Wait-Window([string]$class, [int]$timeoutMs) {
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
    $h = [EffectRenewWin]::FindWindowA($class, [NullString]::Value)
    if ($h -ne [IntPtr]::Zero) { return $h }
    Start-Sleep -Milliseconds 50
  }
  return [IntPtr]::Zero
}

function Get-WindowText([IntPtr]$h) {
  $sb = New-Object System.Text.StringBuilder 512
  [void][EffectRenewWin]::GetWindowTextA($h, $sb, $sb.Capacity)
  return $sb.ToString()
}

function Get-ListText([IntPtr]$list, [int]$index) {
  $len = [int][EffectRenewWin]::SendMessageA($list, $LB_GETTEXTLEN, [IntPtr]$index, [IntPtr]::Zero)
  if ($len -lt 0) { return $null }
  $sb = New-Object System.Text.StringBuilder ($len + 2)
  [void][EffectRenewWin]::SendMessageString($list, $LB_GETTEXT, [IntPtr]$index, $sb)
  return $sb.ToString()
}

function Wait-Title([IntPtr]$main, [string]$expected, [int]$timeoutMs) {
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  $t = ""
  while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
    $t = Get-WindowText $main
    if ($t -eq $expected) { return $t }
    Start-Sleep -Milliseconds 50
  }
  return (Get-WindowText $main)
}

function Stop-TestApp($proc) {
  if ($null -eq $proc) { return }
  try {
    $proc.Refresh()
    if (-not $proc.HasExited) {
      [void]$proc.Kill()
      [void]$proc.WaitForExit(3000)
    }
  } catch { }
  Start-Sleep -Milliseconds 100
}

function New-CaseWorkDir {
  $root = Join-Path $env:TEMP ("verify_effect_renew_" + [Guid]::NewGuid().ToString("N"))
  [void](New-Item -ItemType Directory -Path $root -Force)
  Copy-Item -LiteralPath $Exe -Destination (Join-Path $root "ffxitool5_rebuilt.exe")
  Copy-Item -LiteralPath $EffectList -Destination (Join-Path $root "effect_renew.txt")
  return $root
}

function Remove-CaseWorkDir([string]$dir) {
  if (-not $dir -or -not (Test-Path -LiteralPath $dir)) { return }
  for ($i = 0; $i -lt 10; $i++) {
    try {
      Remove-Item -LiteralPath $dir -Recurse -Force -ErrorAction Stop
      return
    } catch {
      Start-Sleep -Milliseconds 200
    }
  }
  Write-Output "WARN: 一時ディレクトリを削除できなかった: $dir"
}

function Start-CaseApp([string]$workDir, [string]$iniContent, [int]$timeoutMs) {
  $iniPath = Join-Path $workDir "ffxitool.ini"
  [IO.File]::WriteAllText($iniPath, $iniContent, [System.Text.Encoding]::ASCII)
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  $proc = Start-Process -FilePath (Join-Path $workDir "ffxitool5_rebuilt.exe") -WorkingDirectory $workDir -PassThru
  $main = [IntPtr]::Zero
  while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
    $proc.Refresh()
    if ($proc.HasExited) { break }
    if ($proc.MainWindowHandle -ne [IntPtr]::Zero) { $main = $proc.MainWindowHandle; break }
    Start-Sleep -Milliseconds 50
  }
  $remain = [Math]::Max(0, $timeoutMs - [int]$sw.ElapsedMilliseconds)
  $panel = Wait-Window "PalladiumPanel" $remain
  $list = [IntPtr]::Zero
  if ($panel -ne [IntPtr]::Zero) {
    # Wait for the panel to initialize: list control created and populated,
    # main window title set.
    $readySw = [System.Diagnostics.Stopwatch]::StartNew()
    while ($readySw.ElapsedMilliseconds -lt $timeoutMs) {
      $candidate = [EffectRenewWin]::GetDlgItem($panel, $IDC_PANEL_LIST)
      if ($candidate -ne [IntPtr]::Zero) {
        $n = [int][EffectRenewWin]::SendMessageA($candidate, $LB_GETCOUNT, [IntPtr]::Zero, [IntPtr]::Zero)
        $t = ""
        if ($main -ne [IntPtr]::Zero) { $t = Get-WindowText $main }
        if ($n -gt 0 -and $t.Length -gt 0) { $list = $candidate; break }
      }
      Start-Sleep -Milliseconds 50
    }
    if ($list -eq [IntPtr]::Zero) { $list = [EffectRenewWin]::GetDlgItem($panel, $IDC_PANEL_LIST) }
  }
  return @{ Proc = $proc; Main = $main; Panel = $panel; List = $list; Sw = $sw }
}

function Invoke-Case([string]$name, [string]$ini, [scriptblock]$body) {
  Write-Output "=== $name ==="
  $dir = $null
  $app = $null
  try {
    $dir = New-CaseWorkDir
    $app = Start-CaseApp $dir $ini $TimeoutMs
    Check ($app.Main -ne [IntPtr]::Zero) "$name メインウィンドウが見つかる"
    if ($app.Main -ne [IntPtr]::Zero) {
      & $body $app
    }
  }
  finally {
    if ($app -ne $null) { Stop-TestApp $app.Proc }
    if ($dir -ne $null) { Remove-CaseWorkDir $dir }
  }
}

function Get-SelectedListText($app) {
  if ($app.List -eq [IntPtr]::Zero) { return @{ Row = -2; Text = $null } }
  $sel = [int][EffectRenewWin]::SendMessageA($app.List, $LB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
  if ($sel -lt 0) { return @{ Row = $sel; Text = $null } }
  return @{ Row = $sel; Text = (Get-ListText $app.List $sel) }
}

function Send-KeyAndReadTitle($app, [int]$vk) {
  $before = Get-WindowText $app.Main
  [void][EffectRenewWin]::PostMessageA($app.Main, $WM_KEYDOWN, [IntPtr]$vk, [IntPtr]::Zero)
  Start-Sleep -Milliseconds $KeyWaitMs
  $after = Get-WindowText $app.Main
  $app.Proc.Refresh()
  return @{ Before = $before; After = $after; Alive = (-not $app.Proc.HasExited) }
}

$expectedKearu = 'FFXITool5 ケアル ROM\10\9.DAT Ver.8.02.05.0'

if (-not (Test-Path -LiteralPath $Exe)) { Write-Output "FAIL: exe が見つからない: $Exe"; exit 1 }
if (-not (Test-Path -LiteralPath $EffectList)) { Write-Output "FAIL: effect_renew.txt が見つからない: $EffectList"; exit 1 }

# ケース 1: 既定 (PANEL_INDEX なし) は行 0 = ケアル
Invoke-Case "1" "[GENERIC]`r`nLEVEL=1`r`n" {
  param($app)
  $title = Wait-Title $app.Main $expectedKearu $TimeoutMs
  Check ($title -eq $expectedKearu) "1. タイトルが '$expectedKearu' (actual='$title')"
  $app.Proc.Refresh()
  Check (-not $app.Proc.HasExited) "1. プロセスが生存している"
  $row0 = $null
  if ($app.List -ne [IntPtr]::Zero) { $row0 = Get-ListText $app.List 0 }
  Check ($row0 -eq 'ケアル') "1. リスト先頭行が 'ケアル' (番号なし) (actual='$row0')"
}

# ケース 2: PANEL_INDEX=47 は シェル (行 index 47)
$expectedShell = 'FFXITool5 シェル ROM\10\56.DAT Ver.8.02.05.0'
Invoke-Case "2" "[GENERIC]`r`nLEVEL=1`r`nPANEL=1`r`nPANEL_CATEGORY=0`r`nPANEL_INDEX=47`r`n" {
  param($app)
  $title = Wait-Title $app.Main $expectedShell $TimeoutMs
  Check ($title -eq $expectedShell) "2. タイトルが '$expectedShell' (actual='$title')"
  $sel = Get-SelectedListText $app
  Check ($sel.Text -eq 'シェル') "2. リストの選択行が 'シェル' (row=$($sel.Row), actual='$($sel.Text)')"
}

# ケース 3: 範囲外 PANEL_INDEX は無視され行 0 = ケアル
Invoke-Case "3" "[GENERIC]`r`nLEVEL=1`r`nPANEL=1`r`nPANEL_CATEGORY=0`r`nPANEL_INDEX=999999`r`n" {
  param($app)
  $title = Wait-Title $app.Main $expectedKearu $TimeoutMs
  Check ($title -eq $expectedKearu) "3. 不正 index は無視されタイトルが '$expectedKearu' (actual='$title')"
}

# ケース 4a: 同じ DAT を指す行 index 664 (プロマシア ミッション)
$expectedProma = 'FFXITool5 プロマシア ミッション ROM3\9\70.DAT Ver.8.02.05.0'
Invoke-Case "4a" "[GENERIC]`r`nLEVEL=1`r`nPANEL=1`r`nPANEL_INDEX=664`r`n" {
  param($app)
  $title = Wait-Title $app.Main $expectedProma $TimeoutMs
  Check ($title -eq $expectedProma) "4a. タイトルが '$expectedProma' (actual='$title')"
}

# ケース 4b: 同じ DAT を指す行 index 674 (プロマシア ミッション (英語))
$expectedPromaEn = 'FFXITool5 プロマシア ミッション (英語) ROM3\9\70.DAT Ver.8.02.05.0'
Invoke-Case "4b" "[GENERIC]`r`nLEVEL=1`r`nPANEL=1`r`nPANEL_INDEX=674`r`n" {
  param($app)
  $title = Wait-Title $app.Main $expectedPromaEn $TimeoutMs
  Check ($title -eq $expectedPromaEn) "4b. タイトルが '$expectedPromaEn' (actual='$title')"
}

# ケース 5a: 末尾行 index 682 で k を送っても生存・タイトル不変
$expectedLast = 'FFXITool5 ブレンナー: 敗北 ROM\161\1.DAT Ver.8.02.05.0'
Invoke-Case "5a" "[GENERIC]`r`nLEVEL=1`r`nPANEL=1`r`nPANEL_INDEX=682`r`n" {
  param($app)
  $title = Wait-Title $app.Main $expectedLast $TimeoutMs
  Check ($title -eq $expectedLast) "5a. 起動時タイトルが行 682 の '$expectedLast' (actual='$title')"
  $r = Send-KeyAndReadTitle $app 0x6B
  Check $r.Alive "5a. k キー送信後もプロセスが生存している"
  Check ($r.After -eq $r.Before) "5a. 末尾で k キー送信後もタイトル不変 (before='$($r.Before)', after='$($r.After)')"
}

# ケース 5b: 先頭行 index 0 で m を送っても生存・タイトル不変
Invoke-Case "5b" "[GENERIC]`r`nLEVEL=1`r`nPANEL=1`r`nPANEL_INDEX=0`r`n" {
  param($app)
  $title = Wait-Title $app.Main $expectedKearu $TimeoutMs
  Check ($title -eq $expectedKearu) "5b. 起動時タイトルが行 0 の '$expectedKearu' (actual='$title')"
  $r = Send-KeyAndReadTitle $app 0x6D
  Check $r.Alive "5b. m キー送信後もプロセスが生存している"
  Check ($r.After -eq $r.Before) "5b. 先頭で m キー送信後もタイトル不変 (before='$($r.Before)', after='$($r.After)')"
}

if ($script:fail -gt 0) {
  Write-Output "FAILED: $($script:fail) check(s)"
  exit 1
} else {
  Write-Output "ALL PASS"
  exit 0
}
