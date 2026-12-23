# effect_renew.txt パス直読みローダー Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `effect_renew.txt`（`path,name`）だけを読み、VTABLE/FTABLE を使わずに DAT を直接開くローダーへ移行する。

**Architecture:** `EffectNameEntry` から番号を削除し、選択状態を `g_effectIndex`（行 index）で表す。`FFXIFile` は `LoadDirect(relPath)` のみで DAT を開き、VTABLE/FTABLE 関連コードと `effect.txt` フォールバックを削除する。パネル・INI（`PANEL_INDEX`）・キー操作も行 index ベースに統一する。

**Tech Stack:** C++ (Win32 x86, MSVC v143), PowerShell 統合検証スクリプト

**Spec:** `docs/superpowers/specs/2026-12-23-effect-renew-path-loader-design.md`

## Global Constraints

- `effect_renew.txt` の行形式: `path,name`（番号なし）。カテゴリは `//カテゴリ名`。
- 同じ DAT パスを複数行が指してよい。行の同一性は `g_effectNames` の行 index で扱う。
- アプリ本体（`*.cpp` / `*.h`）から VTABLE/FTABLE 参照・`effect.txt` 読み込み・番号キー操作を完全に削除する。
- タイトルは `FFXITool5 <name> <relative path> Ver.8.02.05.0`。
- パネルのリストは名前のみ表示。
- INI の選択行は `PANEL_INDEX`（0 始まりの global index）に保存し、旧 `PANEL_EFFECT` は読まない。
- `g_effectIndex` の初期値は 0（ケアル）。不正な `PANEL_INDEX` は無視して 0 のまま。
- ビルドは `build.bat` で行い、`Build OK: ffxitool5_rebuilt.exe` を確認する。
- 検証はリポジトリ外の一時ディレクトリで行い、リポジトリの `ffxitool.ini` を変更しない。

## Review Focus

- `effect_renew.txt` が存在しない / 空のとき、クラッシュせずリストなしで起動する。
- `PANEL_INDEX` が負数・範囲外のとき、既定の 0（ケアル）へ戻る。
- 同じ DAT パスを指す複数行があり、選んだ行の名前がタイトルに反映される（行 index で区別される）。
- カテゴリ変更後、`g_effectIndex` が属するカテゴリならその行が選択され、属さなければ未選択になる。
- `k` / `m` をリスト端で押してもクラッシュせず、それ以上移動しない。

---

### Task 1: パス直読み検証スクリプト（失敗するテスト）

**Files:**
- Create: `tools/verify_effect_renew.ps1`

**Interfaces:**
- Consumes: `ffxitool5_rebuilt.exe`（リポジトリルート）、`effect_renew.txt`
- Produces: PowerShell 検証スクリプト（終了コード 0 = ALL PASS、1 = FAIL）

- [ ] **Step 1: `tools/verify_effect_renew.ps1` を作成する**

  - `tools/verify_window.ps1` と同様の Win32 P/Invoke でウィンドウタイトルと子コントロールを取得する。
  - 作業ディレクトリは `$env:TEMP` 配下に新規作成し、`ffxitool5_rebuilt.exe` と `effect_renew.txt` のみコピーする（`effect.txt` はコピーしない）。
  - ケース 1: `ffxitool.ini` を `[GENERIC]\r\nLEVEL=1\r\n` にして起動。
    - タイトルが `FFXITool5 ケアル ROM\10\9.DAT Ver.8.02.05.0` であること。
    - プロセスが生存していること。
    - パネルのリストボックス先頭行が `ケアル`（番号なし）であること。
  - ケース 2: `ffxitool.ini` を `[GENERIC]\r\nLEVEL=1\r\nPANEL=1\r\nPANEL_CATEGORY=0\r\nPANEL_INDEX=47\r\n` にして起動。
    - タイトルが `FFXITool5 シェル ROM\10\56.DAT Ver.8.02.05.0` であること。
    - リストの選択行が `シェル` であること。
  - ケース 3: `ffxitool.ini` を `[GENERIC]\r\nLEVEL=1\r\nPANEL=1\r\nPANEL_CATEGORY=0\r\nPANEL_INDEX=999999\r\n` にして起動。
    - タイトルが `FFXITool5 ケアル ROM\10\9.DAT Ver.8.02.05.0` であること（不正 index は無視）。
  - ケース 4: 同じ DAT を指す行の区別。`ffxitool.ini` を `[GENERIC]\r\nLEVEL=1\r\nPANEL=1\r\nPANEL_INDEX=664\r\n` にして起動。
    - タイトルが `FFXITool5 プロマシア ミッション ROM3\9\70.DAT Ver.8.02.05.0` であること。
    - 同じ ini で `PANEL_INDEX=674` にすると、タイトルが
      `FFXITool5 プロマシア ミッション (英語) ROM3\9\70.DAT Ver.8.02.05.0` になること。
  - ケース 5: `k` / `m` の端での停止。`PANEL_INDEX=682` で起動し `k` キーを送信後も
    プロセスが生存しタイトルが変わらないこと。`PANEL_INDEX=0` で `m` を送信後も
    同様に生存しタイトルが変わらないこと。
  - 各ケース終了時にプロセスを Kill し、一時ディレクトリを削除する。

- [ ] **Step 2: 現在のビルドで失敗することを確認する**

Run: `pwsh -NoProfile -File tools/verify_effect_renew.ps1`
Expected: FAIL（`PANEL_INDEX=47` が読まれず `ケアル` のまま、およびリスト表示形式が旧実装の場合）

- [ ] **Step 3: Commit**

```bash
git add tools/verify_effect_renew.ps1
git commit -m "test: add effect_renew path loader verification"
```

---

### Task 2: VTABLE/FTABLE と番号ベース処理の削除・パス直読み化

**Files:**
- Modify: `palladium.h`
- Modify: `ffxi_file.cpp`
- Modify: `palladium_main.cpp`
- Modify: `panel.cpp`
- Modify: `README.md`（ファイル説明・データ形式の記述更新）

**Interfaces:**
- Consumes: `docs/superpowers/specs/2026-12-23-effect-renew-path-loader-design.md`
- Produces:
  - `struct EffectNameEntry { char path[256]; char name[64]; int category; };`
  - `extern int g_effectIndex;`
  - `bool FFXIFile::LoadDirect(const char* relPath);`
  - `void ApplyPanelEffect(int effectIndex);`
  - `const char* PanelSelectedNameForEffect(int effectIndex);`

- [ ] **Step 1: `palladium.h` を変更する**

  - `EffectNameEntry` から `int no;` を削除し、`char path[256]; char name[64]; int category;` にする。
    `Effect names loaded from effect.txt` のコメントも `effect_renew.txt` に更新する。
  - `extern int g_effectNo;` と `extern bool g_effectPathMode;` を削除し、`extern int g_effectIndex;` を追加する。
  - `DWORD GetFIDFromID(DWORD dwID);` と `BOOL GetFileNameFromID(LPSTR filename, DWORD dwID);` の宣言を削除する。
  - `FFXIFile::Load(DWORD fno);` の宣言を削除する（`LoadFile` / `LoadDirect` / `FindChunk` は残す）。
  - `ApplyPanelEffect` / `PanelSelectedNameForEffect` の引数名を `effectIndex` に変更する。

- [ ] **Step 2: `ffxi_file.cpp` から VTABLE/FTABLE 解決を削除する**

  - `_GetFileNameFromIDsub`、`GetFIDFromID`、`GetFileNameFromID`、`FFXIFile::Load(DWORD)` を削除する。
  - `FFXIFile::LoadDirect(const char* relPath)` は `filename = g_ffxiDir + relPath` として `LoadFile()` を呼ぶ現実装を維持する。
  - `InitFFXIDataFolder` と `FFXIFile::LoadFile` / `FindChunk` は残す。コメントから VTABLE/FTABLE の記述を除く。

- [ ] **Step 3: `palladium_main.cpp` を変更する**

  - グローバルを `int g_effectIndex = 0;` にする（`g_effectNo` / `g_effectPathMode` を削除）。
  - `LoadEffect`:
    - `g_effectIndex` が `0 <= index < g_effectNameCount` でなければ失敗（タイトルは空名で更新）。
    - `g_effectNames[g_effectIndex].path` を `g_effectFile.LoadDirect` に渡す。
    - 成功時タイトル: `FFXITool5 <name> <relative path> Ver.8.02.05.0`。名前は `PanelSelectedNameForEffect(g_effectIndex)`、なければ `g_effectNames[g_effectIndex].name`。
    - main チャンク失敗時: `FFXITool5 <relative path> Ver.8.02.05.0`。
    - 読み込み失敗時: `FFXITool5 <name> Ver.8.02.05.0`。
  - `WndProc`:
    - `k`: `g_effectIndex` を 1 ずつ増やし、範囲内で `LoadEffect()` 成功まで最大 1001 回。端で終了。
    - `m`: 同様に減らす。端で終了。
    - `VK_SPACE`: 現在行を再読み込み。
    - `1`〜`0`,`Q`〜`R` の `switch` を削除。
  - `WinMain` の effect リスト解析:
    - `effect_renew.txt` のみを開く（`effect.txt` フォールバックなし）。
    - `*EFFECT INFO` セクションの `path,name` 行を読み、`path` / `name`（UTF-8→ANSI） / `category` を格納する。
    - カテゴリ行 `//名前` の扱いは現状を維持する。
  - INI 復元:
    - `PANEL_EFFECT` を廃止し、`int iniIndex = ReadPanelIniInt("PANEL_INDEX", -1);` を読む。
    - `iniIndex >= 0 && iniIndex < g_effectNameCount && g_effectNames[iniIndex].category >= 0` なら `g_effectIndex = iniIndex`。
    - `PANEL_CATEGORY` の扱いは現状を維持する。

- [ ] **Step 4: `panel.cpp` を変更する**

  - `PopulatePanelList`: 表示を `e->name` のみにする。
  - `ApplyPanelEffect(int effectIndex)`: `g_effectIndex = effectIndex; LoadEffect();`（同一 index でも再読み込みする）。
  - `PanelSelectedNameForEffect(int effectIndex)`: 選択行の global index（`cat->first + sel`）が `effectIndex` と一致する場合のみ `e->name` を返す。
  - `SyncPanelToCurrentEffect`: `g_effectIndex` が範囲外なら選択解除。現在の選択行 global index が一致すれば維持。`entry = &g_effectNames[g_effectIndex]` のカテゴリへ切り替え、`g_effectIndex - cat->first` 行を選択する。
  - `SavePanelState`: `PANEL_INDEX` に `g_effectIndex` を保存する（`PANEL_EFFECT` は書かない）。
  - `PanelWndProc`:
    - リスト変更時: `ApplyPanelEffect(cat->first + sel)`。
    - カテゴリ変更時: `g_effectIndex` がそのカテゴリ範囲内なら相対位置を選択、範囲外なら未選択のまま。
  - `CreateEffectPanel`: 初期カテゴリ決定は `g_panelInitialCategory` を優先し、なければ `g_effectNames[g_effectIndex].category`。続けてカテゴリ内に `g_effectIndex` があればその行を選択する。

- [ ] **Step 5: `README.md` を更新する**

  - `ffxi_file.cpp` の説明から VTABLE/FTABLE を外し、`effect_renew.txt` によるパス直読みの説明を追加する。

- [ ] **Step 6: 静的チェックとビルドを確認する**

Run:
```powershell
Select-String -Path *.cpp,*.h -Pattern 'VTABLE|FTABLE|GetFIDFromID|GetFileNameFromID|g_effectNo|g_effectPathMode|effect\.txt|PANEL_EFFECT'
```
Expected: 一致なし（コメント・コードとも）。

Run: `cmd.exe /c .\build.bat`
Expected: 末尾に `Build OK: ffxitool5_rebuilt.exe`

- [ ] **Step 7: 統合検証を実行する**

Run: `pwsh -NoProfile -File tools/verify_effect_renew.ps1`
Expected: `ALL PASS`（終了コード 0）

補助確認:
- 一時ディレクトリに `effect_renew.txt` を置かず起動し、クラッシュせず生存することを確認する。
- 一時ディレクトリに `effect_renew.txt` を空ファイルで置いて起動し、同様に生存することを確認する。
- パネルのカテゴリを別カテゴリへ切り替えたとき、現在の `g_effectIndex` がそのカテゴリ外なら
  リストが未選択になり、クラッシュしないことを確認する（カテゴリコンボへ `CB_SETCURSEL` +
  `WM_COMMAND CBN_SELCHANGE` を送信して確認）。

- [ ] **Step 8: Commit**

```bash
git add palladium.h ffxi_file.cpp palladium_main.cpp panel.cpp README.md
git commit -m "Use effect_renew.txt paths directly and remove VTABLE/FTABLE lookup"
```
