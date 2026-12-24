param(
  [string]$Exe = (Join-Path $PSScriptRoot "..\palladium.exe"),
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
$WM_COMMAND      = 0x111
$CB_SETCURSEL    = 0x14E
$CBN_SELCHANGE   = 1
$LB_GETCOUNT     = 0x18B
$LB_GETCURSEL    = 0x188
$LB_SETCURSEL    = 0x186
$LB_GETTEXT      = 0x189
$LB_GETTEXTLEN   = 0x18A
$LBN_SELCHANGE   = 1
$IDC_PANEL_CATEGORY = 2001
$IDC_PANEL_LIST  = 2002

# Parse effect_renew.txt into per-category entry counts so a row index can be
# selected through the panel UI (category combo + listbox).
$script:categories = @()
$inEffectInfo = $false
$currentCat = -1
foreach ($line in [IO.File]::ReadAllLines($EffectList, [System.Text.Encoding]::UTF8)) {
  if ($line.StartsWith("//")) {
    if ($inEffectInfo) {
      $rest = $line.Substring(2)
      if ($rest.Length -gt 0 -and -not $rest.Contains(",")) {
        $script:categories += @{ First = 0; Count = 0 }
        $currentCat = $script:categories.Count - 1
      }
    }
    continue
  }
  if ($line.StartsWith("*")) {
    $inEffectInfo = $line.StartsWith("*EFFECT INFO")
  } elseif ($inEffectInfo -and $line.Contains(",") -and $currentCat -ge 0) {
    $cat = $script:categories[$currentCat]
    if ($cat.Count -eq 0) {
      $total = 0
      for ($i = 0; $i -lt $currentCat; $i++) { $total += $script:categories[$i].Count }
      $cat.First = $total
    }
    $cat.Count++
  }
}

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
  Copy-Item -LiteralPath $Exe -Destination (Join-Path $root "palladium.exe")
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

function Start-CaseApp([string]$workDir, [int]$timeoutMs) {
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  $proc = Start-Process -FilePath (Join-Path $workDir "palladium.exe") -WorkingDirectory $workDir -PassThru
  $main = [IntPtr]::Zero
  while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
    $proc.Refresh()
    if ($proc.HasExited) { break }
    if ($proc.MainWindowHandle -ne [IntPtr]::Zero) { $main = $proc.MainWindowHandle; break }
    Start-Sleep -Milliseconds 50
  }
  $remain = [Math]::Max(0, $timeoutMs - [int]$sw.ElapsedMilliseconds)
  $panel = Wait-Window "PalladiumPanel" $remain
  $combo = [IntPtr]::Zero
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
    $combo = [EffectRenewWin]::GetDlgItem($panel, $IDC_PANEL_CATEGORY)
  }
  return @{ Proc = $proc; Main = $main; Panel = $panel; Combo = $combo; List = $list; Sw = $sw; WorkDir = $workDir }
}

function Select-EffectRow($app, [int]$row) {
  if ($app.Panel -eq [IntPtr]::Zero -or $app.Combo -eq [IntPtr]::Zero -or $app.List -eq [IntPtr]::Zero) { return $false }
  for ($c = 0; $c -lt $script:categories.Count; $c++) {
    $cat = $script:categories[$c]
    if ($row -ge $cat.First -and $row -lt ($cat.First + $cat.Count)) {
      $rel = $row - $cat.First
      [void][EffectRenewWin]::SendMessageA($app.Combo, $CB_SETCURSEL, [IntPtr]$c, [IntPtr]::Zero)
      [void][EffectRenewWin]::SendMessageA($app.Panel, $WM_COMMAND, [IntPtr](($CBN_SELCHANGE -shl 16) -bor $IDC_PANEL_CATEGORY), $app.Combo)
      [void][EffectRenewWin]::SendMessageA($app.List, $LB_SETCURSEL, [IntPtr]$rel, [IntPtr]::Zero)
      [void][EffectRenewWin]::SendMessageA($app.Panel, $WM_COMMAND, [IntPtr](($LBN_SELCHANGE -shl 16) -bor $IDC_PANEL_LIST), $app.List)
      Start-Sleep -Milliseconds 500
      return $true
    }
  }
  return $false
}

function Invoke-Case([string]$name, [scriptblock]$body) {
  Write-Output "=== $name ==="
  $dir = $null
  $app = $null
  try {
    $dir = New-CaseWorkDir
    $app = Start-CaseApp $dir $TimeoutMs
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

# ケース 1: 既定は行 0 = ケアル、パネルは表示
Invoke-Case "1" {
  param($app)
  $title = Wait-Title $app.Main $expectedKearu $TimeoutMs
  Check ($title -eq $expectedKearu) "1. タイトルが '$expectedKearu' (actual='$title')"
  $app.Proc.Refresh()
  Check (-not $app.Proc.HasExited) "1. プロセスが生存している"
  $row0 = $null
  if ($app.List -ne [IntPtr]::Zero) { $row0 = Get-ListText $app.List 0 }
  Check ($row0 -eq 'ケアル') "1. リスト先頭行が 'ケアル' (番号なし) (actual='$row0')"
  Start-Sleep -Milliseconds 300
  Check (-not (Test-Path -LiteralPath (Join-Path $app.WorkDir "ffxitool.ini"))) "1. ffxitool.ini が作成されない"
}

# ケース 2: 行 index 47 は シェル
$expectedShell = 'FFXITool5 シェル ROM\10\56.DAT Ver.8.02.05.0'
Invoke-Case "2" {
  param($app)
  Check (Select-EffectRow $app 47) "2. 行 47 をパネルで選択できる"
  $title = Wait-Title $app.Main $expectedShell $TimeoutMs
  Check ($title -eq $expectedShell) "2. タイトルが '$expectedShell' (actual='$title')"
  $sel = Get-SelectedListText $app
  Check ($sel.Text -eq 'シェル') "2. リストの選択行が 'シェル' (row=$($sel.Row), actual='$($sel.Text)')"
}

# ケース 4a: 同じ DAT を指す行 index 664 (プロマシア ミッション)
$expectedProma = 'FFXITool5 プロマシア ミッション ROM3\9\70.DAT Ver.8.02.05.0'
Invoke-Case "4a" {
  param($app)
  Check (Select-EffectRow $app 664) "4a. 行 664 をパネルで選択できる"
  $title = Wait-Title $app.Main $expectedProma $TimeoutMs
  Check ($title -eq $expectedProma) "4a. タイトルが '$expectedProma' (actual='$title')"
}

# ケース 4b: 同じ DAT を指す行 index 674 (プロマシア ミッション (英語))
$expectedPromaEn = 'FFXITool5 プロマシア ミッション (英語) ROM3\9\70.DAT Ver.8.02.05.0'
Invoke-Case "4b" {
  param($app)
  Check (Select-EffectRow $app 674) "4b. 行 674 をパネルで選択できる"
  $title = Wait-Title $app.Main $expectedPromaEn $TimeoutMs
  Check ($title -eq $expectedPromaEn) "4b. タイトルが '$expectedPromaEn' (actual='$title')"
}

# ケース 5a: 末尾行 index 682 で k を送っても生存・タイトル不変
$expectedLast = 'FFXITool5 ブレンナー: 敗北 ROM\161\1.DAT Ver.8.02.05.0'
Invoke-Case "5a" {
  param($app)
  Check (Select-EffectRow $app 682) "5a. 行 682 をパネルで選択できる"
  $title = Wait-Title $app.Main $expectedLast $TimeoutMs
  Check ($title -eq $expectedLast) "5a. 選択後タイトルが行 682 の '$expectedLast' (actual='$title')"
  $r = Send-KeyAndReadTitle $app 0x6B
  Check $r.Alive "5a. k キー送信後もプロセスが生存している"
  Check ($r.After -eq $r.Before) "5a. 末尾で k キー送信後もタイトル不変 (before='$($r.Before)', after='$($r.After)')"
}

# ケース 5b: 先頭行 index 0 で m を送っても生存・タイトル不変
Invoke-Case "5b" {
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
