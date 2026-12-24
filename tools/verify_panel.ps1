param(
  [string]$Exe = (Join-Path $PSScriptRoot "..\palladium.exe"),
  [string]$WorkDir = (Get-Item (Join-Path $PSScriptRoot "..")).FullName,
  [int]$TimeoutMs = 8000
)

Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class PanelWin {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hWnd, ref POINT lpPoint);
  [DllImport("user32.dll", CharSet = CharSet.Ansi)] public static extern IntPtr FindWindowA(string lpClassName, string lpWindowName);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr hDlg, int nIDDlgItem);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageA(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
  [DllImport("user32.dll", EntryPoint = "SendMessageA", CharSet = CharSet.Ansi)] public static extern IntPtr SendMessageString(IntPtr hWnd, uint Msg, IntPtr wParam, StringBuilder lParam);
  [DllImport("user32.dll", CharSet = CharSet.Ansi)] public static extern int GetWindowTextA(IntPtr hWnd, StringBuilder lpString, int nMaxCount);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT lpRect);
  [DllImport("user32.dll")] public static extern bool PostMessageA(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
  [DllImport("user32.dll")] public static extern IntPtr GetMenu(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern uint GetMenuState(IntPtr hMenu, uint uId, uint uFlags);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT lpRect);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr hWndInsertAfter, int X, int Y, int cx, int cy, uint uFlags);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
}
"@

$WM_COMMAND      = 0x111
$WM_CLOSE        = 0x10
$WM_KEYDOWN      = 0x100
$CB_GETCOUNT     = 0x146
$CB_GETCURSEL    = 0x147
$CB_SETCURSEL    = 0x14E
$CB_GETLBTEXT    = 0x148
$CB_GETLBTEXTLEN = 0x149
$LB_GETCOUNT     = 0x18B
$LB_GETCURSEL    = 0x188
$LB_SETCURSEL    = 0x186
$LB_GETTEXT      = 0x189
$LB_GETTEXTLEN   = 0x18A
$CBN_SELCHANGE   = 1
$LBN_SELCHANGE   = 1
$IDM_TOGGLE_PANEL = 1001
$MF_BYCOMMAND     = 0
$MF_CHECKED       = 8
$SWP_NOSIZE       = 0x1
$SWP_NOZORDER     = 0x4
$SWP_NOACTIVATE   = 0x10

function MakeWParam([int]$id, [int]$code) { return [IntPtr](($code -shl 16) -bor $id) }

$script:fail = 0
function Check([bool]$cond, [string]$name) {
  if ($cond) { Write-Output "PASS: $name" }
  else { Write-Output "FAIL: $name"; $script:fail++ }
}

function Wait-Window([string]$class, [int]$timeoutMs) {
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
    $h = [PanelWin]::FindWindowA($class, [NullString]::Value)
    if ($h -ne [IntPtr]::Zero) { return $h }
    Start-Sleep -Milliseconds 50
  }
  return [IntPtr]::Zero
}

function Get-WindowText([IntPtr]$h) {
  $sb = New-Object System.Text.StringBuilder 512
  [void][PanelWin]::GetWindowTextA($h, $sb, $sb.Capacity)
  return $sb.ToString()
}

function Get-ComboText([IntPtr]$combo, [int]$index) {
  $len = [int][PanelWin]::SendMessageA($combo, $CB_GETLBTEXTLEN, [IntPtr]$index, [IntPtr]::Zero)
  if ($len -lt 0) { return $null }
  $sb = New-Object System.Text.StringBuilder ($len + 2)
  [void][PanelWin]::SendMessageString($combo, $CB_GETLBTEXT, [IntPtr]$index, $sb)
  return $sb.ToString()
}

function Get-ListText([IntPtr]$list, [int]$index) {
  $len = [int][PanelWin]::SendMessageA($list, $LB_GETTEXTLEN, [IntPtr]$index, [IntPtr]::Zero)
  if ($len -lt 0) { return $null }
  $sb = New-Object System.Text.StringBuilder ($len + 2)
  [void][PanelWin]::SendMessageString($list, $LB_GETTEXT, [IntPtr]$index, $sb)
  return $sb.ToString()
}

function Start-TestApp {
  $st = [System.Diagnostics.Stopwatch]::StartNew()
  $proc = Start-Process -FilePath $Exe -WorkingDirectory $WorkDir -PassThru
  $mainH = [IntPtr]::Zero
  while ($st.ElapsedMilliseconds -lt $TimeoutMs) {
    $proc.Refresh()
    if ($proc.HasExited) { break }
    if ($proc.MainWindowHandle -ne [IntPtr]::Zero) { $mainH = $proc.MainWindowHandle; break }
    Start-Sleep -Milliseconds 50
  }
  return @{ Proc = $proc; Main = $mainH; Sw = $st }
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

function Wait-Foreground([IntPtr]$expected, [int]$timeoutMs) {
  $st = [System.Diagnostics.Stopwatch]::StartNew()
  while ($st.ElapsedMilliseconds -lt $timeoutMs) {
    if ([PanelWin]::GetForegroundWindow() -eq $expected) { return $true }
    Start-Sleep -Milliseconds 50
  }
  return ([PanelWin]::GetForegroundWindow() -eq $expected)
}

function Wait-PanelReady([IntPtr]$panel, [IntPtr]$main, [int]$timeoutMs) {
  $st = [System.Diagnostics.Stopwatch]::StartNew()
  while ($st.ElapsedMilliseconds -lt $timeoutMs) {
    if ($panel -ne [IntPtr]::Zero) {
      $rCombo = [PanelWin]::GetDlgItem($panel, 2001)
      $rList  = [PanelWin]::GetDlgItem($panel, 2002)
      if ($rCombo -ne [IntPtr]::Zero -and $rList -ne [IntPtr]::Zero) {
        $cn = [int][PanelWin]::SendMessageA($rCombo, $CB_GETCOUNT, [IntPtr]::Zero, [IntPtr]::Zero)
        $ln = [int][PanelWin]::SendMessageA($rList, $LB_GETCOUNT, [IntPtr]::Zero, [IntPtr]::Zero)
        $t = ""
        if ($main -ne [IntPtr]::Zero) { $t = Get-WindowText $main }
        if ($cn -gt 0 -and $ln -gt 0 -and $t.Length -gt 0) { return $true }
      }
    }
    Start-Sleep -Milliseconds 50
  }
  return $false
}

$p = $null
try {
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  $p = Start-Process -FilePath $Exe -WorkingDirectory $WorkDir -PassThru

  # wait for the main window handle
  $main = [IntPtr]::Zero
  while ($sw.ElapsedMilliseconds -lt $TimeoutMs) {
    $p.Refresh()
    if ($p.HasExited) { break }
    if ($p.MainWindowHandle -ne [IntPtr]::Zero) { $main = $p.MainWindowHandle; break }
    Start-Sleep -Milliseconds 50
  }
  Check ($main -ne [IntPtr]::Zero) "メインウィンドウが見つかる"

  $remain = [Math]::Max(0, $TimeoutMs - [int]$sw.ElapsedMilliseconds)
  $panel = Wait-Window "PalladiumPanel" $remain

  # 1. panel exists and is visible within timeout
  Check ($panel -ne [IntPtr]::Zero) "1. パレットウィンドウが起動後 ${TimeoutMs}ms 以内に存在する"
  if ($panel -ne [IntPtr]::Zero) {
    # The panel is created hidden, positioned, then shown with SW_SHOWNOACTIVATE;
    # FindWindowA can observe it in the brief hidden interval before ShowWindow.
    $visSw = [System.Diagnostics.Stopwatch]::StartNew()
    while (-not [PanelWin]::IsWindowVisible($panel) -and $visSw.ElapsedMilliseconds -lt 2000) {
      Start-Sleep -Milliseconds 20
    }
    Check ([PanelWin]::IsWindowVisible($panel)) "1. パレットウィンドウが表示されている"

    # wait for panel initialization (controls created, list populated, positioned)
    while ($sw.ElapsedMilliseconds -lt $TimeoutMs) {
      $readyList = [PanelWin]::GetDlgItem($panel, 2002)
      if ($readyList -ne [IntPtr]::Zero) {
        $n = [int][PanelWin]::SendMessageA($readyList, $LB_GETCOUNT, [IntPtr]::Zero, [IntPtr]::Zero)
        $tmpR = New-Object 'PanelWin+RECT'
        [void][PanelWin]::GetWindowRect($panel, [ref]$tmpR)
        if ($n -gt 0 -and $tmpR.Right -gt $tmpR.Left) { break }
      }
      Start-Sleep -Milliseconds 50
    }

    # 1b. showing the panel at startup must not steal foreground from the main window
    $fgStartOk = Wait-Foreground $main 1500
    $fgStart = [PanelWin]::GetForegroundWindow()
    Check $fgStartOk "1. 起動直後のフォアグラウンドはメインウィンドウ (fg=$fgStart, main=$main)"

    # controls must be laid out inside the panel client area without any resize
    $geoCombo = [PanelWin]::GetDlgItem($panel, 2001)
    $geoList  = [PanelWin]::GetDlgItem($panel, 2002)
    $client = New-Object 'PanelWin+RECT'
    [void][PanelWin]::GetClientRect($panel, [ref]$client)
    $origin = New-Object 'PanelWin+POINT'
    [void][PanelWin]::ClientToScreen($panel, [ref]$origin)
    $cliL = $origin.X; $cliT = $origin.Y
    $cliR = $origin.X + $client.Right; $cliB = $origin.Y + $client.Bottom
    foreach ($pair in @(@("カテゴリコンボ", $geoCombo), @("エフェクトリスト", $geoList))) {
      $label = $pair[0]; $h = $pair[1]
      if ($h -eq [IntPtr]::Zero) { Check $false "$label のジオメトリ: コントロールが存在しない"; continue }
      $r = New-Object 'PanelWin+RECT'
      [void][PanelWin]::GetWindowRect($h, [ref]$r)
      $w = $r.Right - $r.Left; $ht = $r.Bottom - $r.Top
      Check ($w -gt 0 -and $ht -gt 0) "$label が非ゼロサイズ (w=$w, h=$ht)"
      Check ($r.Left -ge $cliL -and $r.Top -ge $cliT -and $r.Right -le $cliR -and $r.Bottom -le $cliB) "$label がパネルクライアント領域内 (ctrl=$($r.Left),$($r.Top),$($r.Right),$($r.Bottom) client=$cliL,$cliT,$cliR,$cliB)"
    }

    # 2. panel is positioned to the right of the main window
    $mr = New-Object 'PanelWin+RECT'
    $pr = New-Object 'PanelWin+RECT'
    [void][PanelWin]::GetWindowRect($main, [ref]$mr)
    [void][PanelWin]::GetWindowRect($panel, [ref]$pr)
    Check ($pr.Left -ge $mr.Right) "2. パレットの左端($($pr.Left))がメインの右端($($mr.Right))以上"

    # 3. category combo
    $combo = [PanelWin]::GetDlgItem($panel, 2001)
    $list  = [PanelWin]::GetDlgItem($panel, 2002)
    Check ($combo -ne [IntPtr]::Zero) "3. カテゴリコンボ(ID 2001)が存在する"
    if ($combo -ne [IntPtr]::Zero) {
      $cbCount = [int][PanelWin]::SendMessageA($combo, $CB_GETCOUNT, [IntPtr]::Zero, [IntPtr]::Zero)
      Check ($cbCount -eq 8) "3. カテゴリ件数が 8 (actual=$cbCount)"
      $cat0 = Get-ComboText $combo 0
      $cat1 = Get-ComboText $combo 1
      Check ($cat0 -eq "白魔法") "3. カテゴリ[0]が '白魔法' (actual='$cat0')"
      Check ($cat1 -eq "黒魔法") "3. カテゴリ[1]が '黒魔法' (actual='$cat1')"
    }

    # 4. white magic list populated and row 0 (ケアル) selected
    Check ($list -ne [IntPtr]::Zero) "4. エフェクトリスト(ID 2002)が存在する"
    if ($list -ne [IntPtr]::Zero) {
      $lbCount = [int][PanelWin]::SendMessageA($list, $LB_GETCOUNT, [IntPtr]::Zero, [IntPtr]::Zero)
      Check ($lbCount -eq 155) "4. 白魔法リスト件数が 155 (actual=$lbCount)"
      $row0 = Get-ListText $list 0
      Check ($row0 -eq "ケアル") "4. 先頭行が 'ケアル' (actual='$row0')"
      $curSel = [int][PanelWin]::SendMessageA($list, $LB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
      Check ($curSel -eq 0) "4. 先頭行が選択中 (sel=$curSel)"

      # 5. switch category to 1 (黒魔法)
      [void][PanelWin]::SendMessageA($combo, $CB_SETCURSEL, [IntPtr]1, [IntPtr]::Zero)
      [void][PanelWin]::SendMessageA($panel, $WM_COMMAND, (MakeWParam 2001 $CBN_SELCHANGE), $combo)
      $lbCount2 = [int][PanelWin]::SendMessageA($list, $LB_GETCOUNT, [IntPtr]::Zero, [IntPtr]::Zero)
      Check ($lbCount2 -eq 141) "5. 黒魔法リスト件数が 141 (actual=$lbCount2)"
      $row0b = Get-ListText $list 0
      Check ($row0b -eq "ファイア") "5. 黒魔法先頭行が 'ファイア' (actual='$row0b')"

      # 6. select first row -> title reflects ファイア
      [void][PanelWin]::SendMessageA($list, $LB_SETCURSEL, [IntPtr]0, [IntPtr]::Zero)
      [void][PanelWin]::SendMessageA($panel, $WM_COMMAND, (MakeWParam 2002 $LBN_SELCHANGE), $list)
      Start-Sleep -Milliseconds 500
      $title6 = Get-WindowText $main
      Check ($title6.Contains("ファイア")) "6. 先頭行選択でタイトルに ファイア (actual='$title6')"

      # 7. select duplicate-number row 24 (サンダーV) -> title contains サンダーV
      $row23 = Get-ListText $list 23
      $row24 = Get-ListText $list 24
      Check ($row23 -eq "サンダーIV" -and $row24 -eq "サンダーV") "7. 行23/24 が 'サンダーIV' / 'サンダーV' (actual='$row23' / '$row24')"
      [void][PanelWin]::SendMessageA($list, $LB_SETCURSEL, [IntPtr]24, [IntPtr]::Zero)
      [void][PanelWin]::SendMessageA($panel, $WM_COMMAND, (MakeWParam 2002 $LBN_SELCHANGE), $list)
      Start-Sleep -Milliseconds 500
      $title7 = Get-WindowText $main
      $sel24 = [int][PanelWin]::SendMessageA($list, $LB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
      Check ($title7.Contains("サンダーV")) "7. 2行目選択でタイトルに サンダーV (actual='$title7')"
      Check ($sel24 -eq 24) "7. 行24選択後も LB_GETCURSEL が 24 のまま (actual=$sel24)"

      [void][PanelWin]::SendMessageA($list, $LB_SETCURSEL, [IntPtr]23, [IntPtr]::Zero)
      [void][PanelWin]::SendMessageA($panel, $WM_COMMAND, (MakeWParam 2002 $LBN_SELCHANGE), $list)
      Start-Sleep -Milliseconds 500
      $title7b = Get-WindowText $main
      $sel23 = [int][PanelWin]::SendMessageA($list, $LB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
      Check ($title7b.Contains("サンダーIV")) "7. 行23選択でタイトルに サンダーIV (actual='$title7b')"
      Check ($sel23 -eq 23) "7. 行23選択後 LB_GETCURSEL が 23 (actual=$sel23)"
    }

    # 8. toggle panel via main menu command (WM_COMMAND 1001): visible -> hidden -> visible
    [void][PanelWin]::SendMessageA($main, $WM_COMMAND, [IntPtr]$IDM_TOGGLE_PANEL, [IntPtr]::Zero)
    $vis8a = [PanelWin]::IsWindowVisible($panel)
    Check (-not $vis8a) "8. WM_COMMAND 1001 (1回目)でパレットが非表示 (visible=$vis8a)"
    [void][PanelWin]::SendMessageA($main, $WM_COMMAND, [IntPtr]$IDM_TOGGLE_PANEL, [IntPtr]::Zero)
    $vis8b = [PanelWin]::IsWindowVisible($panel)
    Check $vis8b "8. WM_COMMAND 1001 (2回目)でパレットが再表示 (visible=$vis8b)"
    $fg8Ok = Wait-Foreground $main 500
    $fg8 = [PanelWin]::GetForegroundWindow()
    Check $fg8Ok "8. メニューからの再表示後もフォアグラウンドはメインウィンドウのまま (fg=$fg8, main=$main)"

    # 9. WM_CLOSE on panel hides it without destroying, and unchecks the menu item
    $selBeforeClose = -1
    if ($list -ne [IntPtr]::Zero) {
      $selBeforeClose = [int][PanelWin]::SendMessageA($list, $LB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
    }
    [void][PanelWin]::PostMessageA($panel, $WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 500
    $exists9 = [PanelWin]::IsWindow($panel)
    $vis9 = [PanelWin]::IsWindowVisible($panel)
    Check ($exists9 -and -not $vis9) "9. WM_CLOSE 後もパレットは破棄されず非表示 (exists=$exists9, visible=$vis9)"
    $hMenu = [PanelWin]::GetMenu($main)
    $menuState9 = -1
    if ($hMenu -ne [IntPtr]::Zero) {
      $menuState9 = [int][PanelWin]::GetMenuState($hMenu, [uint32]$IDM_TOGGLE_PANEL, [uint32]$MF_BYCOMMAND)
    }
    Check ($hMenu -ne [IntPtr]::Zero -and $menuState9 -ge 0 -and (($menuState9 -band $MF_CHECKED) -eq 0)) "9. メニュー項目 1001 のチェックが外れている (hMenu=$hMenu, state=$menuState9)"

    # 10. reopen via WM_COMMAND 1001; list selection preserved; menu checked
    [void][PanelWin]::SendMessageA($main, $WM_COMMAND, [IntPtr]$IDM_TOGGLE_PANEL, [IntPtr]::Zero)
    $vis10 = [PanelWin]::IsWindowVisible($panel)
    Check $vis10 "10. WM_COMMAND 1001 でパレットが再表示 (visible=$vis10)"
    $selAfterReopen = -1
    if ($list -ne [IntPtr]::Zero) {
      $selAfterReopen = [int][PanelWin]::SendMessageA($list, $LB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
    }
    Check ($selBeforeClose -ge 0 -and $selAfterReopen -eq $selBeforeClose) "10. 再表示後もリスト選択が保持される (before=$selBeforeClose, after=$selAfterReopen)"
    $menuState10 = -1
    if ($hMenu -ne [IntPtr]::Zero) {
      $menuState10 = [int][PanelWin]::GetMenuState($hMenu, [uint32]$IDM_TOGGLE_PANEL, [uint32]$MF_BYCOMMAND)
    }
    Check ($menuState10 -ge 0 -and (($menuState10 -band $MF_CHECKED) -ne 0)) "10. メニュー項目 1001 がチェックされている (state=$menuState10)"

    # 11. panel follows main window when main moves (WM_MOVE)
    $swpFlags = $SWP_NOSIZE -bor $SWP_NOZORDER -bor $SWP_NOACTIVATE
    [void][PanelWin]::SetWindowPos($main, [IntPtr]::Zero, 100, 100, 0, 0, [uint32]$swpFlags)
    Start-Sleep -Milliseconds 200
    $mr11a = New-Object 'PanelWin+RECT'
    $pr11a = New-Object 'PanelWin+RECT'
    $okMrA = [PanelWin]::GetWindowRect($main, [ref]$mr11a)
    $okPrA = [PanelWin]::GetWindowRect($panel, [ref]$pr11a)
    Check ($okMrA -and $okPrA -and $pr11a.Left -ge $mr11a.Right) "11. メイン移動後(100,100)もパレット左端($($pr11a.Left))がメイン右端($($mr11a.Right))以上"

    [void][PanelWin]::SetWindowPos($main, [IntPtr]::Zero, 200, 100, 0, 0, [uint32]$swpFlags)
    Start-Sleep -Milliseconds 200
    $mr11b = New-Object 'PanelWin+RECT'
    $pr11b = New-Object 'PanelWin+RECT'
    $okMrB = [PanelWin]::GetWindowRect($main, [ref]$mr11b)
    $okPrB = [PanelWin]::GetWindowRect($panel, [ref]$pr11b)
    Check ($okMrB -and $okPrB -and $pr11b.Left -ge $mr11b.Right) "11. メインを右へ100px移動後もパレット左端($($pr11b.Left))がメイン右端($($mr11b.Right))以上"
    Check ($okPrA -and $okPrB -and $pr11b.Left -gt $pr11a.Left) "11. パレットがメインに追従して右へ移動 (left $($pr11a.Left) -> $($pr11b.Left))"

    # 12. re-select black magic row 0 (2944 ファイア) and check the title, and that no ini is created
    if ($list -ne [IntPtr]::Zero -and $combo -ne [IntPtr]::Zero) {
      [void][PanelWin]::SendMessageA($list, $LB_SETCURSEL, [IntPtr]0, [IntPtr]::Zero)
      [void][PanelWin]::SendMessageA($panel, $WM_COMMAND, (MakeWParam 2002 $LBN_SELCHANGE), $list)
      Start-Sleep -Milliseconds 500
      $title12 = Get-WindowText $main
      Check ($title12.Contains("ファイア")) "12. 行0選択し直しでタイトルに ファイア (actual='$title12')"
    }
    Check (-not (Test-Path -LiteralPath (Join-Path $WorkDir "ffxitool.ini"))) "12. ffxitool.ini が作成されない"
  }
  Stop-TestApp $p
  $p = $null

  # 14. restart without ini: default panel state (visible, row 0 selected)
  $l14 = Start-TestApp
  $p = $l14.Proc
  $main14 = $l14.Main
  Check ($main14 -ne [IntPtr]::Zero) "14. 再起動後メインウィンドウが見つかる"
  $panel14 = Wait-Window "PalladiumPanel" ([Math]::Max(0, $TimeoutMs - [int]$l14.Sw.ElapsedMilliseconds))
  Check ($panel14 -ne [IntPtr]::Zero) "14. 再起動後パレットウィンドウが存在する"
  if ($panel14 -ne [IntPtr]::Zero) {
    Check (Wait-PanelReady $panel14 $main14 $TimeoutMs) "14. パレットの初期化が完了する"
    $p.Refresh()
    Check (-not $p.HasExited) "14. プロセスが生存している"
    $vis14 = [PanelWin]::IsWindowVisible($panel14)
    Check $vis14 "14. パレットは既定で表示されている (visible=$vis14)"
    $combo14 = [PanelWin]::GetDlgItem($panel14, 2001)
    $list14  = [PanelWin]::GetDlgItem($panel14, 2002)
    $cbSel14 = -1; $catName14 = ""
    if ($combo14 -ne [IntPtr]::Zero) {
      $cbSel14 = [int][PanelWin]::SendMessageA($combo14, $CB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
      if ($cbSel14 -ge 0) { $catName14 = Get-ComboText $combo14 $cbSel14 }
    }
    Check ($cbSel14 -eq 0 -and $catName14 -eq "白魔法") "14. 既定カテゴリは 0(白魔法) (sel=$cbSel14, name='$catName14')"

    # 15. k key on main (panel unfocused) changes title and panel selection follows
    [void][PanelWin]::SetForegroundWindow($main14)
    $fg15Ok = Wait-Foreground $main14 500
    $fg15 = [PanelWin]::GetForegroundWindow()
    Check $fg15Ok "15. k キー送信前のフォアグラウンドがメインウィンドウ (fg=$fg15, main=$main14)"
    $oldTitle15 = Get-WindowText $main14
    $oldCombo15 = -1; $oldList15 = -1
    if ($combo14 -ne [IntPtr]::Zero) { $oldCombo15 = [int][PanelWin]::SendMessageA($combo14, $CB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero) }
    if ($list14 -ne [IntPtr]::Zero) { $oldList15 = [int][PanelWin]::SendMessageA($list14, $LB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero) }
    # 'k' (lowercase, 0x6B) matches the WndProc handler (0x4B is uppercase 'K').
    [void][PanelWin]::PostMessageA($main14, $WM_KEYDOWN, [IntPtr]0x6B, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 500
    $newTitle15 = Get-WindowText $main14
    Check ($newTitle15 -ne $oldTitle15) "15. k キーでタイトルが変化 (before='$oldTitle15', after='$newTitle15')"
    $m15 = [regex]::Match($newTitle15, '^FFXITool5 (.+?) ROM\\')
    $newName15 = ""
    if ($m15.Success) { $newName15 = $m15.Groups[1].Value }
    Check ($newName15.Length -gt 0 -and $newName15 -ne "ケアル") "15. 新しいタイトルからエフェクト名を取得できる (name='$newName15')"
    $newCombo15 = -1; $newList15 = -1; $newRowText15 = ""
    if ($combo14 -ne [IntPtr]::Zero) { $newCombo15 = [int][PanelWin]::SendMessageA($combo14, $CB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero) }
    if ($list14 -ne [IntPtr]::Zero) {
      $newList15 = [int][PanelWin]::SendMessageA($list14, $LB_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
      if ($newList15 -ge 0) { $newRowText15 = Get-ListText $list14 $newList15 }
    }
    Check ($newName15.Length -gt 0 -and $newRowText15 -eq $newName15) "15. 選択行が新しい名前($newName15)に追従 (row='$newRowText15')"
    Check ($newCombo15 -ne $oldCombo15 -or $newList15 -ne $oldList15) "15. コンボ/リストの選択が変化 (combo $oldCombo15->$newCombo15, list $oldList15->$newList15)"
  }
  Stop-TestApp $p
  $p = $null
}
finally {
  if ($p -ne $null) {
    try {
      if (-not $p.HasExited) { $p.Kill(); [void]$p.WaitForExit(3000) }
    } catch { }
  }
}

if ($script:fail -gt 0) { exit 1 } else { Write-Output "ALL PASS"; exit 0 }
