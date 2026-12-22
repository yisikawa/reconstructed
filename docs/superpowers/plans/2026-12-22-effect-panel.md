# エフェクト選択パネル Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `effect.txt` の8カテゴリと項目を一覧表示する独立パレットウィンドウを追加し、メニューで表示/非表示を切り替え、選択状態を `ffxitool.ini` に保存する。

**Architecture:** 単一ファイル Win32/D3D9 アプリ(`Palladium.cpp`)に、標準 Win32 コントロール(`COMBOBOX` + `LISTBOX`)を持つオーナー付きトゥールウィンドウ(`WS_EX_TOOLWINDOW`)を追加する。`effect.txt` パーサをカテゴリ対応に拡張し、選択時は既存の `LoadEffect()` を呼ぶ。パレットは D3D 描画に重ならないため描画干渉がない。

**Tech Stack:** C++ (MSVC v143, Win32, ANSI API), Direct3D 9, PowerShell(P/Invoke による UI 検証スクリプト)。

**Spec:** `docs/superpowers/specs/2026-12-22-effect-panel-design.md`

## Global Constraints

- **git commit / push を行わない**(ユーザーのグローバル指示。変更は未コミットのまま残す)。作業ブランチは `develop`。
- ビルド設定・文字コードフラグ(`/source-charset:utf-8 /execution-charset:.932`)は変更しない。ソース文字列リテラルは日本語のまま書いてよい(実行時 CP932 になる)。
- 既存のキー操作(`k` / `m` / `Space` / `1`〜`9` / `Q`〜`R`)、描画、サウンド、`LoadEffect()` のタイトル形式を変更しない。
- `effect.txt` / `ffxitool.ini` は実行時カレントディレクトリ(`.\`)から開く。パスは `".\\effect.txt"` / `".\\ffxitool.ini"` のまま。
- Win32 API は ANSI 版(`...A`)を使う。文字列は CP932 バイト列で扱う。
- 変更は原則 `Palladium.cpp`、検証用 `tools/verify_panel.ps1`、`README.md` のみ。
- 検証スクリプトは実行前に `ffxitool.ini` をバックアップし、終了時に必ず復元する。
- ビルド確認: PowerShell で `Set-Location d:\projects\reconstructed; cmd /c .\build.bat` → 末尾に `Build OK: ffxitool5_rebuilt.exe`。

## Review Focus

- **重複するエフェクト番号**(2967 / 5160〜5163): 行インデックスで選択し、その行の番号を適用する。番号からの同期は最初に一致する項目を選ぶ(テスト: Task 2 のスクリプトで 2967 の2行目を選択して同番号が適用されること、Task 4 の同期確認)。
- **カテゴリより前の項目・カテゴリ0件・effect.txt 不在**: パネルはクラッシュせず空リスト/選択なしで動作する(`category = -1` の項目をパネルに出さない)。(Task 2 の防御実装 + レビュー確認)
- **不正な ini 値**: `PANEL_CATEGORY` が範囲外、`PANEL_EFFECT` が存在しない番号や非数値の場合は既定値へフォールバックする(Task 4 のスクリプトで範囲外値・未定義番号を入れて起動確認)。
- **コメントアウトされた項目**: `//2910,br_s` 等(カンマあり)はカテゴリにも項目にもならない(カンマ無しの `//` 行だけカテゴリ)。(Task 2 スクリプトのカテゴリ数 8・白魔法 155 件の確認で検出)
- **パレットにフォーカスがある状態**: リストボックスの矢印キーは標準動作で選択を移動し即反映される。メインの `k`/`m` はパレットにフォーカスがある間は届かない(仕様どおり)。パレット非表示・×で閉じた後に再表示しても選択状態が残る(Task 3 スクリプトで確認)。

---

### Task 1: `effect.txt` パーサをカテゴリ対応に拡張

**Files:**
- Modify: `Palladium.cpp`(グローバル定義 `EffectNameEntry` 付近、および `WinMain` の effect.txt パース部分)

**Interfaces:**
- Consumes: 既存 `g_effectNames[4096]`, `g_effectNameCount`, `EffectNameEntry { int no; char name[64]; }`
- Produces:
  - `struct EffectNameEntry { int no; char name[64]; int category; }`(`category` は `g_categories` のインデックス、カテゴリ外は `-1`)
  - `#define MAX_EFFECT_CATEGORIES 16`
  - `struct EffectCategory { char name[64]; int first; int count; };`
  - `static EffectCategory g_categories[MAX_EFFECT_CATEGORIES];`
  - `static int g_categoryCount = 0;`
  - `static bool Utf8ToAnsi(const char* src, char* dst, int cbDst);` — UTF-8 を CP932(CP_ACP)へ変換し成功時 `true`。失敗時は `dst` 未変更で `false`(呼び出し側は元の文字列をそのまま使う)。

- [ ] **Step 1: `EffectNameEntry` 付近に型とヘルパーを追加する**

`Palladium.cpp` の `struct EffectNameEntry` を上記 Interfaces のとおりに拡張し、`EffectCategory` / `g_categories` / `g_categoryCount` を追加する。既存の名前変換コード(MultiByteToWideChar + WideCharToMultiByte)を `Utf8ToAnsi` に切り出し、名前変換とカテゴリ名変換の両方で使う:

```cpp
static bool Utf8ToAnsi(const char* src, char* dst, int cbDst)
{
    wchar_t wname[256];
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, wname,
                            (int)(sizeof(wname) / sizeof(wname[0]))) <= 0)
        return false;
    return WideCharToMultiByte(CP_ACP, 0, wname, -1, dst, cbDst, NULL, NULL) > 0;
}
```

- [ ] **Step 2: `WinMain` のパースループをカテゴリ対応にする**

`inEffectInfo` ブロック内で `currentCategory` をローカル変数(`int currentCategory = -1;`)として持つ。変更後の規則:

- BOM スキップは従来どおり。
- `p[0] == '/'` の場合:
  - `inEffectInfo` かつ `p[1] == '/'` のとき、`p + 2` 以降から CR/LF を除去した文字列 `rest` を見る。
  - `rest[0] != '\0'` かつ `strchr(rest, ',') == NULL` かつ `g_categoryCount < MAX_EFFECT_CATEGORIES` なら新カテゴリ:
    - `g_categories[g_categoryCount].first = g_effectNameCount;`
    - `g_categories[g_categoryCount].count = 0;`
    - カテゴリ名は `Utf8ToAnsi(rest, ...)` の結果(失敗時は `rest`)を `lstrcpynA(..., 64)` で格納。
    - `currentCategory = g_categoryCount; g_categoryCount++;`
  - それ以外(コメントアウト項目 `//2910,br_s` 等)は無視して `continue`。
- `p[0] == '*'` は従来どおり `inEffectInfo` 更新。
- 項目行: 従来どおり番号・名前を格納し、追加で `g_effectNames[g_effectNameCount].category = currentCategory;` を設定。`currentCategory >= 0` なら `g_categories[currentCategory].count++`。

- [ ] **Step 3: ビルドで構文・型を確認する**

Run: `Set-Location d:\projects\reconstructed; cmd /c .\build.bat`
Expected: 末尾に `Build OK: ffxitool5_rebuilt.exe`(警告は既存分のみ)。

*(パーサの動作確認は Task 2 の `verify_panel.ps1` でカテゴリ数 8・各カテゴリ件数・名前一覧を確認する。)*

---

### Task 2: 独立パレットウィンドウと選択の即反映を実装

**Files:**
- Modify: `Palladium.cpp`(グローバル、`LoadEffect()`、`WinMain`)
- Create: `tools/verify_panel.ps1`

**Interfaces:**
- Consumes: Task 1 の `g_categories`, `g_categoryCount`, `g_effectNames[].category`, `Utf8ToAnsi`; 既存 `LoadEffect()`, `g_effectNo`, `g_hwndMain`
- Produces:
  - 定数: `#define IDM_TOGGLE_PANEL 1001`, `#define IDM_EXIT 1002`, `#define IDC_PANEL_CATEGORY 2001`, `#define IDC_PANEL_LIST 2002`
  - グローバル: `static HWND g_hwndPanel = NULL; static HWND g_hwndCategory = NULL; static HWND g_hwndEffectList = NULL; static HMENU g_hMenuMain = NULL; static HFONT g_hFontPanel = NULL; static bool g_panelUpdating = false; static int g_panelCategory = 0;`
  - 関数:
    - `static void CreateEffectPanel(HINSTANCE hInstance);` — ウィンドウクラス `"PalladiumPanel"` 登録、パレット生成(`CreateWindowExA(WS_EX_TOOLWINDOW, "PalladiumPanel", "エフェクト一覧", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, ...)`)、コントロール生成・フォント設定・カテゴリ/項目の populate・`g_hwndPanel` 格納。
    - `static void PositionEffectPanel(void);` — 現在位置調整用(Task 3 で使用。Task 2 では作成直後に呼ぶだけ)。
    - `static void PopulatePanelList(int categoryIndex);`
    - `static void ApplyPanelEffect(int effectNo);`
    - `static void SyncPanelToCurrentEffect(void);`
    - `static LRESULT CALLBACK PanelWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);`
  - `LoadEffect()` の `return` 3箇所(成功・mainチャンク失敗・ファイル読込失敗)すべての直前で `SyncPanelToCurrentEffect();` を呼ぶ。

- [ ] **Step 1: 検証スクリプトの骨格と Task 2 用テストを書く(失敗するテスト)**

`tools/verify_panel.ps1` を作成する。仕様:
- `param([string]$Exe = (Join-Path $PSScriptRoot "..\ffxitool5_rebuilt.exe"), [string]$WorkDir = (Get-Item (Join-Path $PSScriptRoot "..")).FullName, [int]$TimeoutMs = 8000)`
- `Add-Type` で `user32.dll` の P/Invoke を定義: `FindWindowA`, `GetDlgItem`, `SendMessageA`, `SendMessageString`(LB_GETTEXT 用に `StringBuilder` 版), `GetWindowTextA`, `IsWindow`, `IsWindowVisible`, `GetWindowRect`, `PostMessageA`, `GetMenu`, `GetMenuState`, `GetClientRect`。
- 使用メッセージ定数: `WM_COMMAND=0x111`, `WM_CLOSE=0x10`, `WM_KEYDOWN=0x100`, `CB_GETCOUNT=0x146`, `CB_GETCURSEL=0x147`, `CB_SETCURSEL=0x14E`, `CB_GETLBTEXT=0x148`, `CB_GETLBTEXTLEN=0x149`, `LB_GETCOUNT=0x18B`, `LB_GETCURSEL=0x188`, `LB_SETCURSEL=0x186`, `LB_GETTEXT=0x189`, `LB_GETTEXTLEN=0x18A`, `CBN_SELCHANGE=1`, `LBN_SELCHANGE=1`。`MakeWParam(id, code) => [IntPtr](($code -shl 16) -bor $id)`。
- 実行前に `ffxitool.ini` をバックアップ(内容を文字列で保持)し、`try/finally` で必ず書き戻す。`finally` でプロセスを `Kill()`。
- ヘルパー `Wait-Window($class, $timeoutMs)` は 50ms 間隔で `FindWindowA($class, $null)` をポーリング。
- Task 2 で入れるアサーション(各項目を `PASS: ...` / `FAIL: ...` で出力し、`$fail++`、最後に `if ($fail -gt 0) { exit 1 } else { "ALL PASS"; exit 0 }`):
  1. 起動後 8 秒以内に `FindWindowA("PalladiumPanel", $null)` が非 0 で、`IsWindowVisible` が真。
  2. パレットの `GetWindowRect.Left` がメインウィンドウ(`MainWindowHandle`)の `Right` 以上(右隣に配置)。
  3. `GetDlgItem(panel, 2001)` の `CB_GETCOUNT` が `8`、index 0 のテキストが `白魔法`、index 1 が `黒魔法`。
  4. `GetDlgItem(panel, 2002)` の `LB_GETCOUNT` が `155`(白魔法)、先頭行テキストが `2801 ケアル`、`2848 シェル` の行が存在し `LB_GETCURSEL` がその行。
  5. カテゴリを 1(黒魔法)へ: `CB_SETCURSEL 1` 後、`SendMessage(panel, WM_COMMAND, MakeWParam(2001, CBN_SELCHANGE), combo)` → リスト件数 `141`、先頭行 `2944 ファイア`。
  6. リスト先頭を選択: `LB_SETCURSEL 0` → `WM_COMMAND` `MakeWParam(2002, LBN_SELCHANGE)` → 500ms 待ってメインウィンドウのタイトルに `2944` と `ファイア` が含まれる。
  7. 黒魔法のまま、`2967 サンダーIV`(行インデックス 23)と `2967 サンダーV`(行インデックス 24)のうち**2行目**を選択 → タイトルに `2967` と `サンダーV` が含まれる(重複番号の行選択。行インデックスは `2944 ファイア` を 0 とした位置)。

- [ ] **Step 2: スクリプトを実行して失敗を確認する**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\verify_panel.ps1`
Expected: パレットが見つからず FAIL で終了(終了コード 1)。`ffxitool.ini` は元のまま。

- [ ] **Step 3: パレットのコントロール生成とレイアウトを実装する**

- `"PalladiumPanel"` クラスを `WinMain` 内(`RegisterClassA("Palladium")` の後)で `RegisterClassA`(lpfnWndProc=PanelWndProc, hCursor=IDC_ARROW, hbrBackground=`COLOR_BTNFACE+1`)。
- `CreateEffectPanel`:
  - クライアント 220×400 になるよう `AdjustWindowRectEx` してから `CreateWindowExA`。
  - `g_hFontPanel = CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, 0, "MS Gothic");`
  - `g_hwndCategory = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 0, 0, g_hwndPanel, (HMENU)IDC_PANEL_CATEGORY, hInstance, NULL);`
  - `g_hwndEffectList = CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL, 0, 0, 0, 0, g_hwndPanel, (HMENU)IDC_PANEL_LIST, hInstance, NULL);`
  - 両コントロールと `g_hwndPanel` に `WM_SETFONT` で `g_hFontPanel` を設定。
  - コンボへ `g_categories[i].name` を `CB_ADDSTRING` で追加。`g_panelCategory` は現在の `g_effectNo` を含むカテゴリ(無ければ 0。`g_categoryCount == 0` なら空のまま)とし、`CB_SETCURSEL` と `PopulatePanelList(g_panelCategory)` を実行。
  - `PositionEffectPanel()` を呼ぶ。
- `PanelWndProc` の `WM_SIZE`: `GetClientRect` し、コンボを `MoveWindow(8, 8, cw-16, 200, TRUE)`、リストを `MoveWindow(8, 44, cw-16, ch-52, TRUE)`。`WM_DESTROY` では `g_hwndPanel = NULL;`。
- `PopulatePanelList(categoryIndex)`: 範囲外なら `LB_RESETCONTENT` のみ。`LB_RESETCONTENT` 後、`first`〜`first+count-1` の各項目を `wsprintfA(buf, "%d %s", no, name)` で `LB_ADDSTRING`。各文字列は `char buf[128]`。

- [ ] **Step 4: 選択の即反映と同期を実装する**

- `ApplyPanelEffect(effectNo)`: `if (g_effectNo == effectNo) return; g_effectNo = effectNo; LoadEffect();`
- `PanelWndProc` の `WM_COMMAND`:
  - `LOWORD(wParam) == IDC_PANEL_LIST && HIWORD(wParam) == LBN_SELCHANGE`: `g_panelUpdating` なら無視。`LB_GETCURSEL` が `0..count-1` なら `entryIdx = g_categories[g_panelCategory].first + sel` として `ApplyPanelEffect(g_effectNames[entryIdx].no)`。
  - `LOWORD(wParam) == IDC_PANEL_CATEGORY && HIWORD(wParam) == CBN_SELCHANGE`: `g_panelUpdating` なら無視。`CB_GETCURSEL` を範囲確認して `g_panelCategory` 更新、`g_panelUpdating = true` → `PopulatePanelList` → 現在の `g_effectNo` に一致する行があれば `LB_SETCURSEL` → `g_panelUpdating = false`。
- `SyncPanelToCurrentEffect()`:
  - `g_hwndPanel == NULL` または `g_categoryCount == 0` なら何もしない。
  - `g_effectNames` から `no == g_effectNo && category >= 0` の最初の要素を探す。無ければ `LB_SETCURSEL -1` のみ。
  - 見つかったら、その `category` が `g_panelCategory` と異なれば `g_panelCategory` 更新 + `CB_SETCURSEL` + `PopulatePanelList`。`g_panelUpdating = true` で囲んで `LB_SETCURSEL` を相対インデックスへ設定し、`LB_SETTOPINDEX` で見える位置へ。最後に `g_panelUpdating = false`。
- `LoadEffect()` の 3 つの return 前に `SyncPanelToCurrentEffect();` を追加(リソース解放やエラー表示は変更しない)。
- `WinMain` で effect.txt パースの直後、既存の `LoadEffect();` の前に `CreateEffectPanel(hInstance);` を追加。

- [ ] **Step 5: ビルドしてスクリプトを実行する**

Run: `Set-Location d:\projects\reconstructed; cmd /c .\build.bat` → `Build OK: ffxitool5_rebuilt.exe`
Run: `powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\verify_panel.ps1`
Expected: `ALL PASS`、終了コード 0。

---

### Task 3: メインメニューによる表示/非表示とウィンドウ挙動

**Files:**
- Modify: `Palladium.cpp`(`WinMain`, `WndProc`, `PanelWndProc`, 新規メニュー生成ヘルパー)
- Modify: `tools/verify_panel.ps1`

**Interfaces:**
- Consumes: Task 2 の `g_hwndPanel`, `g_hMenuMain`, `PositionEffectPanel`, `IDM_TOGGLE_PANEL`, `IDM_EXIT`
- Produces:
  - `static void CreateMainMenu(void);` — メニュー生成し `SetMenu(g_hwndMain, g_hMenuMain)`。`InitD3D` より前に呼ぶ。
  - `static void ToggleEffectPanel(void);`
  - `static void SavePanelState(void);` — Task 3 では `PANEL` のみ書く(Task 4 で残りを追加)。
  - `WndProc` の `WM_COMMAND` / `WM_MOVE` / `WM_DESTROY` 処理。

- [ ] **Step 1: スクリプトに表示切替テストを追加する(失敗するテスト)**

`verify_panel.ps1` に追加:
- 8. メインへ `SendMessage(main, WM_COMMAND, 1001, 0)`(1回目)→ パレットの `IsWindowVisible` が偽。もう一度 → 真。
- 9. パレットへ `PostMessage(panel, WM_CLOSE, 0, 0)` → 500ms 後に `IsWindow(panel)` は真かつ `IsWindowVisible` は偽。メインメニュー状態 `GetMenuState(GetMenu(main), 1001, 0)`(バイト指定 `MF_BYCOMMAND=0`)に `MF_CHECKED(8)` が含まれない。
- 10. メインへ `WM_COMMAND 1001` で再表示 → 真。このときリストの `LB_GETCURSEL` が閉じる前と同じ(選択保持)。
- 11. パレット左上がメインの右隣: メインを `SetWindowPos` で右へ 100px 移動(または `WM_MOVE` 発火)した後、パレットの `Left` が移動後のメイン `Right` 以上。

- [ ] **Step 2: スクリプト実行で失敗を確認する**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\verify_panel.ps1`
Expected: メニュー未実装のため切替テストが FAIL(終了コード 1)。

- [ ] **Step 3: メニュー生成とハンドラを実装する**

- `CreateMainMenu()`:
```cpp
g_hMenuMain = CreateMenu();
HMENU hView = CreatePopupMenu();
AppendMenuA(hView, MF_STRING, IDM_TOGGLE_PANEL, "エフェクトパネル(&P)");
AppendMenuA(hView, MF_SEPARATOR, 0, NULL);
AppendMenuA(hView, MF_STRING, IDM_EXIT, "終了(&X)");
AppendMenuA(g_hMenuMain, MF_POPUP, (UINT_PTR)hView, "表示(&V)");
SetMenu(g_hwndMain, g_hMenuMain);
```
- `WinMain`: `CreateWindowExA` の直後(`InitD3D` より前)に `CreateMainMenu();` を呼ぶ。
- `CreateEffectPanel` 内で、表示状態に応じて `CheckMenuItem(g_hMenuMain, IDM_TOGGLE_PANEL, MF_BYCOMMAND | MF_CHECKED)` を設定(表示は既定で真)。
- `WndProc`:
  - `case WM_COMMAND:` の既存 `return 0;` を置き換え: `IDM_TOGGLE_PANEL` → `ToggleEffectPanel(); return 0;`、`IDM_EXIT` → `PostMessageA(hWnd, WM_CLOSE, 0, 0); return 0;`、その他 `return 0;`。
  - `case WM_MOVE:` `if (g_hwndPanel && IsWindowVisible(g_hwndPanel)) PositionEffectPanel(); return 0;`
  - `case WM_DESTROY:` 既存の `PostQuitMessage(0)` の前に `if (g_hwndPanel) { DestroyWindow(g_hwndPanel); g_hwndPanel = NULL; }`。
- `ToggleEffectPanel()`: `g_hwndPanel` が無ければ return。`BOOL vis = IsWindowVisible(g_hwndPanel);` → `ShowWindow(g_hwndPanel, vis ? SW_HIDE : SW_SHOW);` → 表示する場合は `PositionEffectPanel();` → `CheckMenuItem(g_hMenuMain, IDM_TOGGLE_PANEL, MF_BYCOMMAND | (vis ? MF_UNCHECKED : MF_CHECKED));` → `SavePanelState();`
- `PanelWndProc` の `WM_CLOSE`: `ShowWindow(hWnd, SW_HIDE);` + メニューチェックを外す + `SavePanelState(); return 0;`(破棄しない)。
- `PositionEffectPanel()`: `GetWindowRect(g_hwndMain, &r); GetWindowRect(g_hwndPanel, &pr);` で幅 `w=pr.right-pr.left`, 高さ `h=pr.bottom-pr.top`。`SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0)` で作業領域取得。`x = r.right + 8; if (x + w > wa.right) x = r.left - w - 8; if (x < wa.left) x = wa.left; y = r.top; if (y + h > wa.bottom) y = wa.bottom - h; if (y < wa.top) y = wa.top;` として `SetWindowPos(g_hwndPanel, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);`
- `SavePanelState()`(Task 3 時点): `WritePrivateProfileStringA("GENERIC", "PANEL", IsWindowVisible(g_hwndPanel) ? "1" : "0", ".\\ffxitool.ini");` (`g_hwndPanel` が NULL ならスキップ。Task 4 で他のキーを追加)。

- [ ] **Step 4: ビルドとスクリプトで確認する**

Run: `cmd /c .\build.bat` → `Build OK: ffxitool5_rebuilt.exe`
Run: `powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\verify_panel.ps1`
Expected: `ALL PASS`。

---

### Task 4: `ffxitool.ini` への保存と起動時復元

**Files:**
- Modify: `Palladium.cpp`(`CreateEffectPanel`, `SavePanelState`, `PanelWndProc`, `WinMain`, 新規読み込みヘルパー)
- Modify: `tools/verify_panel.ps1`

**Interfaces:**
- Consumes: Task 3 の `SavePanelState`, `g_panelCategory`, `g_effectNames`, `g_categories`
- Produces:
  - `static void SavePanelState(void);` — `[GENERIC]` に `PANEL`(1/0)、`PANEL_CATEGORY`(0始まり整数)、`PANEL_EFFECT`(整数)を書き込む。
  - `static int g_panelInitialCategory = -1;`(読み込んだ `PANEL_CATEGORY` の一時保持。`-1` なら自動決定)

- [ ] **Step 1: スクリプトに永続化・復元テストを追加する(失敗するテスト)**

`verify_panel.ps1` に追加:
- 12. 黒魔法リストの行 0(`2944 ファイア`)を選択し直した後、`ffxitool.ini` を読むと `PANEL=1`、`PANEL_CATEGORY=1`、`PANEL_EFFECT=2944` が含まれる。
- 13. プロセス終了後、ini に `PANEL=0` / `PANEL_CATEGORY=1` / `PANEL_EFFECT=2944` を書き込んでから再起動 → パレットは存在するが不可視。メインタイトルに `2944` と `ファイア` が含まれる(保存エフェクトが起動時に読み込まれる)。メインへ `WM_COMMAND 1001` → パレット表示、コンボ選択 `1`、リスト選択行のテキストが `2944 ファイア`。
- 14. プロセス終了後、ini に `PANEL_CATEGORY=99`、`PANEL_EFFECT=999999`、`PANEL=abc` を書いて再起動 → クラッシュせず、パレットあり(既定表示=真)、タイトルは既定の `2848`(不正 `PANEL_EFFECT` 無視)、カテゴリは 0(白魔法)。
- 15. パレットを非フォーカスにしてメインへ `WM_KEYDOWN` `'k'`(0x4B)を `PostMessage` → 500ms 待ち，タイトルが変化し、選択行が新しい番号に追従(コンボ/リストの選択が変わっている)。
- 16. 終了後、ini に `PANEL=1`、`PANEL_CATEGORY=1`、`PANEL_EFFECT=2944` を入れて再起動 → パレット表示・選択復元されている。

- [ ] **Step 2: スクリプト実行で失敗を確認する**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\verify_panel.ps1`
Expected: ini 書き込み・起動時復元テストが FAIL(終了コード 1)。

- [ ] **Step 3: 保存・読み込みを実装する**

- `SavePanelState()` を拡張:
```cpp
static void SavePanelState(void)
{
    if (!g_hwndPanel) return;
    WritePrivateProfileStringA("GENERIC", "PANEL", IsWindowVisible(g_hwndPanel) ? "1" : "0", ".\\ffxitool.ini");
    char buf[32];
    wsprintfA(buf, "%d", g_panelCategory);
    WritePrivateProfileStringA("GENERIC", "PANEL_CATEGORY", buf, ".\\ffxitool.ini");
    wsprintfA(buf, "%d", g_effectNo);
    WritePrivateProfileStringA("GENERIC", "PANEL_EFFECT", buf, ".\\ffxitool.ini");
}
```
- 呼び出し追加: Task 2 のリスト選択ハンドラ(`LBN_SELCHANGE`)とカテゴリ変更ハンドラ(`CBN_SELCHANGE`)の末尾で `SavePanelState();` を呼ぶ(カテゴリ変更時は `PANEL_EFFECT` は現在の `g_effectNo` のまま)。
- `WinMain` の effect.txt パース直後:
  - `int iniVisible = GetPrivateProfileIntA("GENERIC", "PANEL", 1, ".\\ffxitool.ini");`
  - `int iniCat = GetPrivateProfileIntA("GENERIC", "PANEL_CATEGORY", -1, ".\\ffxitool.ini");`
  - `int iniEffect = GetPrivateProfileIntA("GENERIC", "PANEL_EFFECT", 0, ".\\ffxitool.ini");`
  - `iniEffect > 0` かつ `g_effectNames` に `no == iniEffect && category >= 0` が存在すれば `g_effectNo = iniEffect;`
  - `g_panelInitialCategory = (iniCat >= 0 && iniCat < g_categoryCount) ? iniCat : -1;`
  - `CreateEffectPanel(hInstance, iniVisible != 0);`(`CreateEffectPanel` のシグネチャを `static void CreateEffectPanel(HINSTANCE hInstance, bool visible);` に変更。Task 2 では `true` を渡していたものを置き換え)
- `CreateEffectPanel(hInstance, visible)`:
  - ウィンドウスタイルは `WS_POPUP | WS_CAPTION | WS_SYSMENU` に `visible ? WS_VISIBLE : 0` を OR。
  - `g_panelCategory` の初期値: `g_panelInitialCategory >= 0` ならそれ。そうでなければ `g_effectNo` を含むカテゴリ。無ければ `0`(`g_categoryCount == 0` なら populate をスキップ)。
  - コンボの `CB_SETCURSEL`、`PopulatePanelList`、現在の `g_effectNo` に一致する行の `LB_SETCURSEL` を `g_panelUpdating = true` で行う。
  - メニューチェック: `CheckMenuItem(g_hMenuMain, IDM_TOGGLE_PANEL, MF_BYCOMMAND | (visible ? MF_CHECKED : MF_UNCHECKED));`
- `LoadEffect()` による起動時の `SyncPanelToCurrentEffect()` で選択が最終同期される。

- [ ] **Step 4: ビルドとスクリプトで確認する**

Run: `cmd /c .\build.bat` → `Build OK: ffxitool5_rebuilt.exe`
Run: `powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\verify_panel.ps1`
Expected: `ALL PASS`。実行後 `git diff -- ffxitool.ini` が無い(バックアップ復元済み)。

---

### Task 5: README 更新と全体回帰確認

**Files:**
- Modify: `README.md`(機能説明・ini キー表・検証スクリプト一覧)
- Modify: `tools/verify_panel.ps1`(最終調整のみ)

**Interfaces:**
- Consumes: 上記全タスクの成果物
- Produces: 説明更新のみ

- [ ] **Step 1: README.md を更新する**

- 「ファイル」表の `tools/verify_window.ps1` の下に `tools/verify_panel.ps1`(パネル・メニュー・ini 永続化の自動検証)を追記。
- 新セクション「エフェクトパネル」を追加:
  - メニュー「表示(V)」→「エフェクトパネル(P)」で右隣のパレットの表示/非表示を切替(チェック状態が表示状態)。
  - カテゴリ(コンボボックス)とエフェクト一覧(リストボックス)から選択すると即座にエフェクトを読み込む。行表示は `番号 名前`。
  - パレットにフォーカスがある間は `k`/`m`/`1`〜`9` 等のメインキーは効かない(エフェクト画面クリックで戻る)。`k`/`m` 等で切り替えた場合はパネル選択が追従する。
  - `ffxitool.ini` の `[GENERIC]` キー: `PANEL`(1=表示, 0=非表示, 既定 1)、`PANEL_CATEGORY`(0始まりカテゴリ番号)、`PANEL_EFFECT`(最後に選んだエフェクト番号。起動時に存在すればそのエフェクトを読み込む)。
- `effect.txt` の説明に、`//` 行のうちカンマ無しの行がパネルのカテゴリ名になることを追記。
- `docs/01-basic-design.md` 等の既存設計書は変更しない。

- [ ] **Step 2: 全体回帰を実行する**

Run:
```
Set-Location d:\projects\reconstructed
cmd /c .\build.bat
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\verify_panel.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\verify_window.ps1 -WaitMs 2000 -Close
```
Expected:
- `Build OK: ffxitool5_rebuilt.exe`
- `verify_panel.ps1`: `ALL PASS`(終了コード 0)
- `verify_window.ps1`: `TITLE_INITIAL=FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0`(ini が復元された既定状態)、`ALIVE=True`、`EXIT=0`

- [ ] **Step 3: 変更内容の確認**

Run: `git status --short` および `git diff --stat`
Expected: `Palladium.cpp`, `tools/verify_panel.ps1`, `README.md`, `docs/superpowers/specs/2026-12-22-effect-panel-design.md`, `docs/superpowers/plans/2026-12-22-effect-panel.md` のみが変更/追加。`ffxitool5_rebuilt.exe` は無視対象。コミットは行わない。
