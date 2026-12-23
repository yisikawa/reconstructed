# Palladium.cpp リファクタリング Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 約3,080行の単一ファイル `Palladium.cpp` の挙動を変えずに、責務ごとの複数 `.cpp`/`.h` に分割し、可読性と保守性を上げる。

**Architecture:** 共通型・グローバル・関数プロトタイプを `palladium.h`（エレメントクラスは `effect_elements.h`）に集約し、FFXI データアクセス／Direct3D9／サウンド／エフェクトエレメント／エフェクトデータ／実行時処理／パネル UI／エントリの 9 モジュールへ分割する。各タスクは「関数を移動 → `build.bat` と `Palladium.vcxproj` を更新 → ビルド・テスト」で完結し、途中でも常にビルド可能な状態を保つ。

**Tech Stack:** C++ (MSVC v143, Win32, ANSI API), Direct3D 9, DirectSound 8, PowerShell 検証スクリプト, MSBuild。

**Spec:** なし（設計判断は本書「設計方針」節および実装前の会話で確定済み）

**ベース:** `main` ブランチの `cd14f4a`（`Remove shared ROM\0\0.DAT loading and fallback` 済み）

## 設計方針

- 元バイナリの関数アドレスコメント（`// 0x405E30` 等）はリファクタリング後に不要と判断したため、最終タスクで全削除する。処理内容を説明するコメント・設計上のコメントは残す。
- 挙動は一切変更しない（処理順、描画順、INI キー、タイトル文字列、エラーメッセージ、effect.txt 形式、VTABLE/FTABLE 解決を維持）。
- グローバル変数は、複数ファイルから参照するものだけ `palladium.h` で `extern` 宣言し、定義は所有モジュールに置く。1 ファイル内だけで使うものは `static` のまま残す。
- 関数プロトタイプは呼び出し側の `.cpp` から見えるよう `palladium.h`（または `effect_elements.h`）に置く。元の `static` 関数は他モジュールから使う場合のみ非 `static` にする。
- 既知の `EffectElementA::Draw` クラッシュ（effect 56586 等、`m_numGroups > 0` 時の頂点オフセット超過）は挙動維持のため本計画のスコープ外。修正は別タスクで行う。

## 分割後のファイル構成

| ファイル | 責務 | 移動する主なシンボル |
|---|---|---|
| `palladium.h` | 共通定義 | インクルード、定数、構造体（`DATHEAD`, `D3DTEXVERTEX`, `SimpleVertex`, `TexCacheEntry`, `FFXIFile`, `Particle`, `SoundElement`, `EffectGroup`, `Effect`, `EffectNameEntry`, `EffectCategory`）、`extern` グローバル、モジュール間プロトタイプ |
| `effect_elements.h` | A/B/C クラス定義 | `EffectElement` 基底、`EffectElementA/B/C` のクラス宣言 |
| `palladium_util.cpp` | 小物ユーティリティ | `Utf8ToAnsi`, `Rand01`, `DebugPrintf`, `LogAppend`, `MulColorARGB` |
| `ffxi_file.cpp` | FFXI データアクセス | `InitFFXIDataFolder`, `_GetFileNameFromIDsub`, `GetFIDFromID`, `GetFileNameFromID`, `FFXIFile::LoadFile/Load/FindChunk`、`g_ffxiDir`, `g_effectFile` |
| `d3d_gfx.cpp` | Direct3D9 基盤 | `CreatTex`, `InitD3D`, `CleanUpD3D`, `FindCachedTexture`, `RegisterTextureChunk`, `RenderFrame`、`g_pD3D`, `g_pD3DDevice`, `g_bSetupOK`, `g_bD3DReady`, `g_pFont`, `g_d3dCaps`, `g_texCache`, `g_texCount` |
| `sound.cpp` | サウンド | `WaveBuffer` 系クラス定義・実装、ADPCM、`InitSoundDS`, `CleanUpDS`, `LoadSe`, `ImgLoad`, `InitSoundElement`, `ParseSoundElement`, `SpawnSoundElement`、`g_pDSD`, `g_pDSP`, `g_bDSOK` |
| `effect_elements.cpp` | エレメント実装 | `EffectElement` メソッド、`EffectElementA/B/C::Setup/Draw/ReleaseChild` |
| `effect_data.cpp` | エフェクトデータ | `ClearParticles`, `FreeGroupData`, `FreeEffect`, `SetupMainChunk`, `FindMainChunk`, `SpawnSubEffect`, `IsTargetScheduleName`, `EnumerateSchedules`, `ChooseDefaultSchedule`, `RefreshScheduleCombo`, `LoadEffectGroup`, `ParseEffectGroupChunk`, `CreateEffectGroup`、`g_schedules`, `g_scheduleCount`, `g_selectedSchedule`, `g_pEffect` |
| `effect_runtime.cpp` | 実行時処理 | `UpdateParticle`, `UpdateParticleSystem`, `DrawParticleSprite`, `DrawEffectGroup`, `UpdateEffectFrame`, `DrawEffectFrame` |
| `panel.cpp` | エフェクトパネル | `PositionEffectPanel`, `PopulatePanelList`, `ApplyPanelEffect`, `PanelSelectedNameForEffect`, `SyncPanelToCurrentEffect`, `LayoutEffectPanel`, `ReadPanelIniInt`, `SavePanelState`, `ToggleEffectPanel`, `PanelWndProc`, `CreateEffectPanel`, `CreateMainMenu`、パネル系グローバル |
| `palladium_main.cpp` | エントリ | `LoadEffect`, `WndProc`, `WinMain`, `effect.txt` 読み込み、`g_effectNo`, `g_effectNameCount` 等 |

## Global Constraints

- ユーザーの明示指示があるまで `git commit` / `git push` を行わない。変更は working tree に残す。
- ビルド設定・文字コードフラグ（`/source-charset:utf-8 /execution-charset:.932`）、Win32、リンクライブラリ（`d3d9.lib; d3dx9.lib; dsound.lib; dxguid.lib; winmm.lib; user32.lib; gdi32.lib; advapi32.lib`）を変更しない。
- `build.bat` の `cl` 対象と `Palladium.vcxproj` の `<ClCompile Include="..." />` を、新規 `.cpp` 追加のたびに同期する。
- `ffxitool.ini` は変更しない（テストスクリプトによるバックアップ/復元には従う）。
- 各タスク完了時に `build.bat`、`tools/verify_panel.ps1`、`tools/verify_window.ps1` で回帰確認する。
- `verify_panel.ps1` はフォアグラウンド依存テストがあるため、VS Code が前面だとフレークし得る。失敗時は可視コンソール経由（`cmd.exe /c "cd /d D:\projects\reconstructed && powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_panel.ps1"`）で再実行して結果を記録する。

## Review Focus

- モジュール間リンク: 分割後に未解決シンボル／重複定義／`static` のまま他ファイルから参照、が起きないこと（各タスクのビルド成功とリンクエラーなしで確認）。
- グローバル初期化と状態引き継ぎ: `g_effectNo`, `g_effectFile`, `g_pEffect`, `g_categories`, `g_effectNames`, `g_schedules`, `g_selectedSchedule` の定義が 1 か所だけになり、起動時・`LoadEffect()` 時の状態が変わらないこと（`verify_panel.ps1` の永続化・k/m・カテゴリ同期テストで確認）。
- UI 文字列・INI 互換: タイトル形式、メッセージボックス文言、`PANEL`/`PANEL_CATEGORY`/`PANEL_EFFECT` の読み書き、effect.txt パース結果が完全に同一であること（`verify_panel.ps1`、`verify_window.ps1` の TITLE/GREEN/ALIVE で確認）。
- 描画・サウンドの順序: `RenderFrame` → `DrawEffectFrame` → `DrawEffectGroup` → `DrawParticleSprite` → `EffectElement*::Draw` の呼び出し関係、`UpdateEffectFrame` の更新順、サウンドのスレッド/再生順が変わらないこと（verify スクリプトと起動確認で確認）。
- コメント削除の安全性: 最終タスクのアドレスコメント削除で処理コードや動作説明コメントを巻き込まないこと（削除後に grep とビルド・テストで確認）。

---

### Task 1: 共通ヘッダ `palladium.h` を作成する

**Files:**
- Create: `palladium.h`
- Modify: `Palladium.cpp`（先頭の include 追加、宣言の移動）

**Interfaces:**
- Produces: 全モジュールが共有する型・定数・`extern` 変数・関数プロトタイプ。
- Consumes: 既存 `Palladium.cpp` の先頭宣言部（`DATHEAD`〜パネル系グローバル、約 47〜280 行）。

- [ ] **Step 1:** `Palladium.cpp` 冒頭の `#define` 群・構造体定義（`DATHEAD`, `D3DTEXVERTEX`, `SimpleVertex`, `TexCacheEntry`, `FFXIFile`, `Particle`, `SoundElement`, `EffectGroup`, `Effect`, `EffectNameEntry`, `EffectCategory`）を `palladium.h` に移動する。`#pragma pack(push,1)/pop` の範囲と構造体レイアウトは変更しない。
- [ ] **Step 2:** 各 `.cpp` から参照するグローバルを `extern` 宣言する（`g_ffxiDir`, `g_pD3D`, `g_pD3DDevice`, `g_bSetupOK`, `g_hwndMain`, `g_bD3DReady`, `g_pFont`, `g_d3dCaps`, `g_pDSD`, `g_pDSP`, `g_bDSOK`, `g_effectNo`, `g_debugLog`, `g_texCache`, `g_texCount`, `g_effectFile`, `g_pEffect`, `g_categories`, `g_categoryCount`, `g_effectNames`, `g_effectNameCount`, `g_effectTitleName`、パネル・スケジュール用の共有変数）。
- [ ] **Step 3:** 他モジュールから呼ぶ関数のプロトタイプを追加する（セクション分割で外部公開が必要なもの。各タスクで追加していく形でもよい）。
- [ ] **Step 4:** `Palladium.cpp` の先頭で `#include "palladium.h"` する。`palladium.h` には標準ヘッダ（`<windows.h>`, `<stdio.h>`, `<stdlib.h>`, `<stdarg.h>`, `<string.h>`, `<mmsystem.h>`, `<mmreg.h>`, `<dsound.h>`, `<d3d9.h>`, `<d3dx9.h>`）を含める。
- [ ] **Step 5:** `build.bat` を実行し `Build OK`、`verify_panel.ps1` が `ALL PASS`、`verify_window.ps1` が `ALIVE=True` を確認する。

---

### Task 2: `palladium_util.cpp` を分離する

**Files:**
- Create: `palladium_util.cpp`
- Modify: `Palladium.cpp`（関数削除）, `palladium.h`, `build.bat`, `Palladium.vcxproj`

**Interfaces:**
- Consumes: `g_debugLog`。
- Produces: `bool Utf8ToAnsi(const char* src, char* dst, int cbDst);`, `float Rand01();`, `void DebugPrintf(LPCSTR fmt, ...);`, `void LogAppend(const char* fmt, ...);`, `DWORD MulColorARGB(DWORD a, DWORD b);`

- [ ] **Step 1:** 上記 5 関数（`RAND_SCALE` 定数を含む）を `palladium_util.cpp` に移動し、`palladium.h` にプロトタイプを宣言する。`Rand01` は `static inline` から通常の関数にする（またはヘッダに inline 定義を残す。全参照を確認して選択する）。
- [ ] **Step 2:** `build.bat` の `cl` に `palladium_util.cpp` を追加し、`Palladium.vcxproj` の `<ItemGroup>` に `<ClCompile Include="palladium_util.cpp" />` を追加する。
- [ ] **Step 3:** ビルド・`verify_panel.ps1`・`verify_window.ps1` を実行する。

---

### Task 3: `ffxi_file.cpp` を分離する

**Files:**
- Create: `ffxi_file.cpp`
- Modify: `Palladium.cpp`, `palladium.h`, `build.bat`, `Palladium.vcxproj`

**Interfaces:**
- Consumes: `palladium.h`、`g_ffxiDir`（自ファイルで定義）。
- Produces: `void InitFFXIDataFolder(void);`, `DWORD GetFIDFromID(DWORD dwID);`, `BOOL GetFileNameFromID(LPSTR filename, DWORD dwID);`, `FFXIFile::LoadFile`, `FFXIFile::Load`, `FFXIFile::FindChunk`。

- [ ] **Step 1:** `InitFFXIDataFolder`, `_GetFileNameFromIDsub`, `GetFIDFromID`, `GetFileNameFromID`, `FFXIFile::LoadFile`, `FFXIFile::Load`, `FFXIFile::FindChunk` を移動する。`g_ffxiDir` / `g_effectFile` の定義も移動する。
- [ ] **Step 2:** `palladium.h` の `extern` 宣言とプロトタイプを整合させ、`Palladium.cpp` から削除する。
- [ ] **Step 3:** `build.bat` / `Palladium.vcxproj` を更新し、ビルド・テストを実行する。

---

### Task 4: `d3d_gfx.cpp` を分離する

**Files:**
- Create: `d3d_gfx.cpp`
- Modify: `Palladium.cpp`, `palladium.h`, `build.bat`, `Palladium.vcxproj`

**Interfaces:**
- Consumes: `palladium.h`、`g_pD3DDevice`, `g_pFont`, `g_debugLog`, `DrawEffectFrame`, `g_pEffect`, `g_effectFile`。
- Produces: `IDirect3DTexture9* CreatTex(LPSTR dat);`, `BOOL InitD3D(HWND hwnd);`, `void CleanUpD3D(void);`, `IDirect3DTexture9* FindCachedTexture(const void* id16);`, `BOOL RegisterTextureChunk(BYTE* payload);`, `void RenderFrame(void);`

- [ ] **Step 1:** `CreatTex`, `InitD3D`, `CleanUpD3D`, `d3d_caps` 等の D3D 補助、`FindCachedTexture`, `RegisterTextureChunk`, `RenderFrame` を移動する。`g_pD3D`, `g_pD3DDevice`, `g_bSetupOK`, `g_bD3DReady`, `g_pFont`, `g_d3dCaps`, `g_texCache`, `g_texCount` の定義をこのファイルへ移す。
- [ ] **Step 2:** `RenderFrame` が参照する `DrawEffectFrame` 等のプロトタイプを `palladium.h` 経由で解決する。
- [ ] **Step 3:** `build.bat` / `Palladium.vcxproj` を更新し、ビルド・テストを実行する。

---

### Task 5: `sound.cpp` を分離する

**Files:**
- Create: `sound.cpp`
- Modify: `Palladium.cpp`, `palladium.h`, `build.bat`, `Palladium.vcxproj`

**Interfaces:**
- Consumes: `palladium.h`、`g_ffxiDir`, `g_debugLog`, `FFXIFile` / `DATHEAD`, `g_effectFile`。
- Produces: `BOOL InitSoundDS(HWND hwnd);`, `void CleanUpDS(void);`, `BOOL LoadSe(DWORD no, LPSTR filename);`, `WaveBuffer* ImgLoad(const char* filename);`, `BOOL InitSoundElement(SoundElement* s, BYTE* chunk);`, `BOOL ParseSoundElement(SoundElement* s, FFXIFile* file, int id);`, `void SpawnSoundElement(Effect* e, int maxTime, int id);` など。

- [ ] **Step 1:** `WaveBuffer` / `WaveBufferADPCM` / `WaveBufferPCM` のクラス定義ごと、`WaveThreadProc`, `InitSoundDS`, `CleanUpDS`, ADPCM 関連、`LoadSe`, `ImgLoad`, `InitSoundElement`, `ParseSoundElement`, `SpawnSoundElement` を `sound.cpp` に移動する。`g_pDSD`, `g_pDSP`, `g_bDSOK` の定義も移動する。
- [ ] **Step 2:** `SoundElement` は `WaveBuffer*` の前方宣言のため `palladium.h` に残る。`palladium.h` に必要なプロトタイプを追加する。
- [ ] **Step 3:** `build.bat` / `Palladium.vcxproj` を更新し、ビルド・テストを実行する（`tools/verify_window.ps1` で起動・サウンド初期化エラーが出ないことを確認）。

---

### Task 6: `effect_elements.h` / `effect_elements.cpp` を分離する

**Files:**
- Create: `effect_elements.h`, `effect_elements.cpp`
- Modify: `Palladium.cpp`, `palladium.h`, `build.bat`, `Palladium.vcxproj`

**Interfaces:**
- Consumes: `DATHEAD`, `FFXIFile`, `D3DTEXVERTEX`, `g_pD3DDevice`, `FindCachedTexture`, `MulColorARGB`。
- Produces: `EffectElement` 基底クラス、`EffectElementA/B/C` のクラス宣言と `Setup` / `Draw` / `ReleaseChild` 実装。

- [ ] **Step 1:** `EffectElement` 基底、`EffectElementA/B/C` のクラス定義を `effect_elements.h` へ移す。`EffectElement` のインラインメソッド（`SwapRedBlue`, `SetAlpha/Blue/Green/Red` 等）の配置を統一する。
- [ ] **Step 2:** `effect_elements.cpp` に `Setup` / `Draw` / `ReleaseChild` の実装を移す。`palladium.h` に `class EffectElement;` 前方宣言と必要な include を整える。
- [ ] **Step 3:** `parse` 側（`ParseEffectGroupChunk`）と `EffectGroup` 定義が `EffectElement` の完全型を必要とするため、`palladium.h` または該当 `.cpp` で `effect_elements.h` を include する。
- [ ] **Step 4:** `build.bat` / `Palladium.vcxproj` を更新し、ビルド・テストを実行する。

---

### Task 7: `effect_data.cpp` を分離する

**Files:**
- Create: `effect_data.cpp`
- Modify: `Palladium.cpp`, `palladium.h`, `build.bat`, `Palladium.vcxproj`

**Interfaces:**
- Consumes: `FFXIFile`, `EffectElementA/B/C`, `InitSoundElement` / `ParseSoundElement` / `SpawnSoundElement`、パネル用のスケジュール変数。
- Produces: `void ClearParticles(EffectGroup* g);`, `BOOL FreeGroupData(EffectGroup* g);`, `BOOL FreeEffect(Effect* e);`, `BOOL SetupMainChunk(Effect* e, BYTE* chunk);`, `BOOL FindMainChunk(Effect* e, FFXIFile* file, DWORD id);`, `void SpawnSubEffect(Effect* e, int param, int id);`, `void EnumerateSchedules(FFXIFile* file);`, `void ChooseDefaultSchedule(void);`, `void RefreshScheduleCombo(void);`, `BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id);`, `BOOL ParseEffectGroupChunk(EffectGroup* g, BYTE* chunk);`, `void CreateEffectGroup(Effect* e, int duration, int id);`。

- [ ] **Step 1:** 上記関数を `effect_data.cpp` に移動する。`g_pEffect`, `g_schedules`, `g_scheduleCount`, `g_selectedSchedule` の定義をこのファイルへ移す（`RefreshScheduleCombo` は `g_hwndSchedule` を参照するため `extern` 宣言を追加）。
- [ ] **Step 2:** `IsTargetScheduleName` などファイル内専用関数は `static` のままにする。
- [ ] **Step 3:** `build.bat` / `Palladium.vcxproj` を更新し、ビルド・テストを実行する。

---

### Task 8: `effect_runtime.cpp` を分離する

**Files:**
- Create: `effect_runtime.cpp`
- Modify: `Palladium.cpp`, `palladium.h`, `build.bat`, `Palladium.vcxproj`

**Interfaces:**
- Consumes: `Effect` / `EffectGroup` / `Particle` / `SoundElement` / `EffectElement` の完全型、`DrawEffectGroup`, `UpdateEffectFrame`, `DrawEffectFrame`, `g_texCache` 等。
- Produces: `BOOL UpdateParticle(EffectGroup* g, Particle* p);`, `BOOL UpdateParticleSystem(EffectGroup* g);`, `BOOL DrawParticleSprite(EffectGroup* g, Particle* p);`, `BOOL DrawEffectGroup(EffectGroup* g);`, `BOOL UpdateEffectFrame(Effect* e);`, `BOOL DrawEffectFrame(Effect* e);`

- [ ] **Step 1:** 上記 6 関数を `effect_runtime.cpp` に移動する。
- [ ] **Step 2:** `palladium.h` のプロトタイプを整理し、`RenderFrame`（d3d_gfx.cpp）から `DrawEffectFrame` が呼べるようにする。
- [ ] **Step 3:** `build.bat` / `Palladium.vcxproj` を更新し、ビルド・テストを実行する。

---

### Task 9: `panel.cpp` を分離する

**Files:**
- Create: `panel.cpp`
- Modify: `Palladium.cpp`, `palladium.h`, `build.bat`, `Palladium.vcxproj`

**Interfaces:**
- Consumes: `LoadEffect`, `g_effectNo`, `g_categories`, `g_effectNames`, `g_schedules`, `g_scheduleCount`, `g_selectedSchedule`, `g_hwndMain`, `g_hMenuMain` 等。
- Produces: パネル UI 関数一式と `CreateMainMenu`。`LoadEffect()` から呼ぶ `SyncPanelToCurrentEffect()` / `PanelSelectedNameForEffect()` を公開する。

- [ ] **Step 1:** `PositionEffectPanel`, `PopulatePanelList`, `ApplyPanelEffect`, `PanelSelectedNameForEffect`, `SyncPanelToCurrentEffect`, `LayoutEffectPanel`, `ReadPanelIniInt`, `SavePanelState`, `ToggleEffectPanel`, `PanelWndProc`, `CreateEffectPanel`, `CreateMainMenu` を `panel.cpp` へ移動する。
- [ ] **Step 2:** パネル専用の静的状態（`g_hwndPanel`, `g_hwndCategory`, `g_hwndEffectList`, `g_hwndSchedule`, `g_hFontPanel`, `g_panelUpdating`, `g_panelCategory`, `g_panelInitialCategory`, `g_hMenuMain` 等）を `panel.cpp` に残し、`WinMain`/`WndProc`/`LoadEffect` から参照するもの（`g_panelInitialCategory` 等）は `extern` 化する。
- [ ] **Step 3:** `build.bat` / `Palladium.vcxproj` を更新し、ビルド・テストを実行する。

---

### Task 10: `palladium_main.cpp` へ整理し、旧 `Palladium.cpp` を削除、アドレスコメントを除去する

**Files:**
- Create: `palladium_main.cpp`
- Delete: `Palladium.cpp`
- Modify: `palladium.h`, `build.bat`, `Palladium.vcxproj`, `README.md`

**Interfaces:**
- Consumes: 各モジュールの公開関数・グローバル。
- Produces: `WinMain`, `WndProc`, `LoadEffect`, `effect.txt` 読み込み。

- [ ] **Step 1:** `WinMain`, `WndProc`, `LoadEffect`, `effect.txt` パーサ（`*EFFECT INFO` 読み込み、カテゴリ/エフェクト名テーブル生成、`g_effectNo` / `g_effectTitleName` 定義）を `palladium_main.cpp` に移動する。`LoadEffect` は先頭の前方宣言を含め `panel.cpp` から呼べるようプロトタイプを `palladium.h` に置く。
- [ ] **Step 2:** 空になった `Palladium.cpp` を削除し、`build.bat` の `cl` 対象を `palladium_main.cpp palladium_util.cpp ffxi_file.cpp d3d_gfx.cpp sound.cpp effect_elements.cpp effect_data.cpp effect_runtime.cpp panel.cpp Palladium.res` に更新する。`Palladium.vcxproj` の `<ClCompile Include>` も同じ 9 ファイルに更新する。
- [ ] **Step 3:** 全ファイルから元バイナリの関数アドレスコメント（`// 0x....` 形式、例 `// 0x405E30`、`// 0x402d00`、`(old_src...)` のアドレス注記）を削除する。処理内容の説明コメント・設計メモは残す。`grep -n "0x40\|0x41\|0x42\|0x43\|0x44" *.cpp *.h` で残存アドレスコメントがないことを確認する（コード中の実アドレス定数・16進リテラルは対象外）。
- [ ] **Step 4:** `README.md` のファイル一覧・ビルド手順（`cl` の対象ファイル）を更新する。既存の「単一ファイル」記述があれば分割後の構成に合わせて修正する。
- [ ] **Step 5:** `build.bat` と Visual Studio / MSBuild（`MSBuild Palladium.sln /p:Configuration=Release /p:Platform=Win32`）の両方でビルド成功を確認する。
- [ ] **Step 6:** `tools/verify_panel.ps1` が `ALL PASS`、`tools/verify_window.ps1` が `ALIVE=True` と期待タイトル（`FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0` 等、ベースラインと同じ）を出すことを確認する。生成した一時スクリーンショットは削除する。
- [ ] **Step 7:** `git status --short` で意図しない変更（`ffxitool.ini` 等）がないことを確認する。コミットは行わない。
