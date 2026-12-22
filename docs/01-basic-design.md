# ffxitool5 (Palladium.cpp) 再構築・Direct3D 9 対応 基本設計書

- 日付: 2026-12-22（レビュー指摘反映版）
- 状態: **Draft（再レビュー完了・ユーザー承認待ち）**
- 対象バイナリ: `ffxitool5.exe` (Ver.8.02.05.0, 内部名 Palladium, 2008-02-05 ビルド)
- 関連文書:
  - 機能設計書: `02-functional-design.md`
  - 詳細設計書: `03-detailed-design.md`
  - 検討メモ: `2026-12-22-palladium-dx9-reconstruction-design.md`

---

## 1. 文書の目的

本書は、`ffxitool5.exe` のソース再構築および Direct3D 8 → Direct3D 9 移植に
おける**基本設計（システム全体の構成・境界・制約・データフロー・外部 IF）**を
定義する。機能ごとの振る舞いは機能設計書、関数・構造体・アルゴリズムの詳細は
詳細設計書で定義する。

---

## 2. システム概要

### 2.1 背景

- `ffxitool5.exe` は Final Fantasy XI のエフェクト DAT を表示する Windows アプリ
  （ウィンドウクラス名 `Palladium`、初期タイトル `FFXIエフェクトビュア`）。
- ソース（`Palladium.cpp`）は現存せず、`old_src/` には他ツール
  （ffxitool / 2 / 3 / 4 など）と共有モジュールのみが残っている。
- 本プロジェクトでは、Ghidra による静的解析結果と `old_src/` を根拠に
  `Palladium.cpp` を再構築し、Visual Studio 2022 + Direct3D 9 でビルド・実行
  できるようにする。

### 2.2 再構築版の位置づけ

- 目的は「原作者のソースを原文どおり復元すること」ではなく、
  **元バイナリの処理構造・挙動を再現できる C++ ソースを再構築すること**。
- 関数アドレス（例: `0x405E30 LoadEffect`）をコメント・設計書に残し、
  Ghidra 解析結果と照合可能とする。
- 現在の再構築版はビルド・起動・タイトル表示までは確認済みだが、
  エレメントクラス割り当ての誤り等により、エフェクト本体の描画は
  オリジナルと不一致（再レビュー対象）。

---

## 3. スコープ

### 3.1 対象（In Scope）

| 項目 | 内容 |
|---|---|
| 対象実行ファイル | `ffxitool5.exe` のみ |
| 再構築対象コード範囲 | ユーザーコード **0x401000〜0x40671D**（`0x406720` 未満、`WinMain` 終端の `RET 0x10` まで） |
| 対象外コード | `0x406720` 以降の静的 CRT、および約 `0x410000〜0x42ECD9` の静リンク Direct3D8/D3DX8/DirectSound8 ラッパー（D3D9/D3DX9 と VS2022 CRT に置換） |
| 対象ソース | `reconstructed/Palladium.cpp`（単一ファイル） |
| 移植対象 API | Direct3D 8 → Direct3D 9（DirectSound は 8 のまま） |
| 対象機能 | エフェクト DAT 読み込み、テクスチャ登録、タイムライン、パーティクル、エレメント描画、SE 再生、キー操作、ウィンドウ/メインループ、終了処理 |
| ビルド環境 | VS2022 (v143, Win32) + DirectX SDK (June 2010) |
| 検証 | ビルド、起動、タイトル、画面スクリーンショット比較、キー操作、終了処理、サウンド（ADPCM デコード／再生状態） |

### 3.2 対象外（Out of Scope）

- `ffxitool.exe` / `ffxitool2.exe` / `ffxitool3.exe` / `ffxitool4.exe` /
  `ffxi解析.exe` の再構築
- UI の新規追加、操作性改善、設定画面の追加
- 新しい FFXI エフェクト形式への対応
- 性能最適化、マルチスレッド化の改善（ただし既存の音声スレッド構成は明記する）
- バイナリ完全一致（コンパイラ・ライブラリ差により不可能）

---

## 4. 前提条件・制約

| 分類 | 内容 |
|---|---|
| OS / アーキテクチャ | Windows x86 (Win32)。64bit Windows 上の WOW64 実行を含む |
| コンパイラ | MSVC v143 (Visual Studio 2022) |
| グラフィックス | Direct3D 9 (`d3d9.dll`, `d3dx9_43.dll`)。`d3dx9_43.dll` は DirectX End-User Runtime 等で配布される前提 |
| サウンド | DirectSound 8 (`dsound.dll`) |
| その他ライブラリ | `winmm`, `user32`, `gdi32`, `advapi32` |
| 文字コード | ソース UTF-8、実行時文字列 CP932（`/source-charset:utf-8 /execution-charset:.932`） |
| 実行時データ | FFXI データフォルダ（レジストリ `HKLM\SOFTWARE\PlayOnline\InstallFolder\0001` またはカレントディレクトリ）。32bit プロセスからは WOW6432Node にリダイレクトされ得る |
| 実行時データ | `effect.txt`（`*EFFECT INFO` セクション、CP932、名前最大 63 文字） |
| 設定ファイル | `.\ffxitool.ini`（`[GENERIC] LEVEL` を読み書きするが、値はデバイス選択に未使用） |
| 参照ソース | `old_src/`（2015 年版、ffxitool5 のソースそのものではない） |
| 元バイナリ | Direct3D 8 + D3DX8 静的リンク、DirectSound 8、MSVC 32bit |
| 既知の環境差 | 2026 年時点の FFXI データに対し、オリジナル `ffxitool5.exe` もエフェクト 2848 で C0000005 を起こす |

---

## 5. システム構成

### 5.1 実行時構成（コンポーネント図）

```
┌─────────────────────────────────────────────────────────────┐
│                    ffxitool5_rebuilt.exe                    │
│                                                             │
│  ┌──────────────┐   ┌──────────────┐   ┌────────────────┐  │
│  │  WinMain /   │──▶│ FFXI File    │──▶│ EffectData     │  │
│  │  WndProc     │   │ Access       │   │ Parser         │  │
│  │  (UI/Input)  │   │ (VTABLE/DAT) │   │ (Effect/Group) │  │
│  └──────┬───────┘   └──────────────┘   └───────┬────────┘  │
│         │                                     │            │
│         ▼                                     ▼            │
│  ┌──────────────┐   ┌──────────────┐   ┌────────────────┐  │
│  │ Main Loop    │──▶│ Particle     │──▶│ Renderer       │  │
│  │ (33ms, ×2)   │   │ System       │   │ (D3D9)         │  │
│  └──────┬───────┘   └──────────────┘   └───────┬────────┘  │
│         │                                     │            │
│         ▼                                     ▼            │
│  ┌──────────────┐   ┌──────────────┐   ┌────────────────┐  │
│  │ Sound        │   │ Texture      │   │ D3D9 Device /  │  │
│  │ Module       │   │ Cache        │   │ D3DX9 Font     │  │
│  │ (DSound8)    │   │ (CreatTex)   │   │                │  │
│  │ + worker thr │   └──────────────┘   └────────────────┘  │
│  └──────────────┘                                          │
└─────────────────────────────────────────────────────────────┘
         │                     │                    │
         ▼                     ▼                    ▼
   FFXI data files       effect.txt           ffxitool.ini
   VTABLE/FTABLE/ROMn    (effect names)       (GENERIC/LEVEL)
```

- **音声ワーカースレッド**: ロード済み（`Init` 成功）の `WaveBuffer` ごとに 1 本。
  DirectSound の位置通知イベントで起床し、`ReadData` → ADPCM デコード →
  `IDirectSoundBuffer::Lock/Unlock` を繰り返す。破棄時は `CrearImg` で
  `SetEvent` → `WaitForSingleObject` → `TerminateThread` を行う。
- メインスレッドは 33ms 周期で `UpdateEffectFrame` を 2 回呼び、`RenderFrame` を 1 回呼ぶ。

### 5.2 モジュール構成

単一ファイル `reconstructed/Palladium.cpp` 内を論理ブロックに分割する。

| モジュール | 責務 | 主要関数（元アドレス） |
|---|---|---|
| 共通定義 | DAT ヘッダ、頂点、キャッシュ、ログ、色演算、補間 | `DATHEAD`, `D3DTEXVERTEX`, `FFXIFile`, `LogAppend`（再構築側ヘルパー）, `DebugPrintf` (0x402D70), `MulColorARGB` (0x4034E0), `InterpKeyframe` (0x403940) |
| ファイルアクセス | FFXI インストール先解決、VTABLE/FTABLE 参照、DAT 読み込み、チャンク探索 | `InitFFXIDataFolder` (0x401000), `_GetFileNameFromIDsub` (0x4010D0), `GetFIDFromID` (0x401280), `GetFileNameFromID` (0x4012E0), `FFXIFile::LoadFile` (0x401360), `FFXIFile::Load` (0x401440), `FFXIFile::FindChunk` (0x402D00) |
| サウンド | DirectSound8 初期化、spw 読み込み、ADPCM/PCM デコード、SE 再生、後始末 | `InitSoundDS` (0x4014A0), `CleanUpDS` (0x401540), `decodeADPCM` (0x401A10), `WaveBuffer::Init` (0x402410), `LoadSe` (0x4028F0), `ImgLoad` (0x402BC0), `WaveBuffer::CrearImg` (0x401920), `Play` (0x4019F0、Ghidra 名 `StopSound` は誤命名) |
| グラフィックス基盤 | D3D9 初期化/終了、テクスチャ生成、キャッシュ登録 | `InitD3D` (0x401740), `CleanUpD3D` (0x4018D0), `CreatTex` (0x401580), `RegisterTextureChunk` (0x402DF0) |
| エフェクトデータ | main チャンク、グループ、エレメント、アニメーションチャンネル解析 | `SetupMainChunk` (0x403A70), `FindMainChunk` (0x403AC0), `ParseEffectGroupChunk` (0x4041B0), `LoadEffectGroup` (0x4046D0), `CreateEffectGroup` (0x4055A0) |
| エレメント | 3 種の描画エレメント（setup/draw） | `EffectElementA` = vtable 0x430204: Setup 0x403C80 / Draw 0x403E20（kind 0x0B, type 0x1F）、`EffectElementB` = vtable 0x4301DC: Setup 0x402FA0 / Draw 0x403030（kind 0x0E, type 0x21）、`EffectElementC` = vtable 0x4301EC: Setup 0x403580 / Draw 0x403650（kind 0x1D, type 0x25） |
| 粒子 | パーティクル生成・更新・削除 | `UpdateParticleSystem` (0x404750), `UpdateParticle` (0x403880) |
| 描画 | フレーム描画、状態設定、カメラ、HUD | `RenderFrame` (0x405AB0), `DrawEffectFrame` (0x4058F0), `DrawEffectGroup` (0x405610), `DrawParticleSprite` (0x4050B0) |
| エフェクト管理 | エフェクト読み込み、タイムライン、解放 | `LoadEffect` (0x405E30), `UpdateEffectFrame` (0x4057A0), `FreeEffect` (0x405990), `FreeGroupData` (0x403A00) |
| UI / 制御 | ウィンドウ、キー入力、メインループ | `WndProc` (0x406120), `WinMain` (0x406350) |

**Ghidra 名との対応（注）**:
- `SetupElementChunk_A` (0x402FA0) / `DrawMesh_LOD` (0x403030) = 本設計の **EffectElementB**
- `SetupElementChunk_B` (0x403580) / `DrawTexturedTriangles` (0x403650) = 本設計の **EffectElementC**
- `BuildMeshVertexBuffer` (0x403C80) / `DrawMeshIndexed` (0x403E20) = 本設計の **EffectElementA**

### 5.3 データ所有権・ライフタイム

| リソース | 所有者 | 寿命・解放 |
|---|---|---|
| DAT ファイルバッファ `pdat` | `FFXIFile` (`g_effectFile`) | `LoadEffect` の先頭で旧 `g_pEffect` 解放後に `FFXIFile::Load` が再確保。Effect/Group/Element からは非所有ポインタで参照 |
| テクスチャ | グローバルキャッシュ `g_texCache[4096]` | `LoadEffect` 冒頭と `WinMain` 終了時に全 `Release`。エレメントは非所有ポインタを保持 |
| `Effect` / `EffectGroup` / `Element` / `Particle` / `SoundElement` | `g_pEffect` ツリー | `new` で生成。`LoadEffect` 再読み込み時および終了時に解放（終了時 `FreeEffect` は再構築側の追加） |
| `WaveBuffer` | `SoundElement::wave` | `ImgLoad` が生成。元は `FreeEffect` が `CrearImg()` 後 `delete`（元の deleting dtor `0x402CE0` は `CrearImg()` を呼ばない）。再構築版は `~WaveBuffer()` も `CrearImg()` を呼ぶ（冪等なため実害は小さいが差分）。再構築版では `LoadEffect` の `WaveBuffer::Init` 失敗時の `delete` でも `CrearImg()` が走る（元は deleting dtor のみで走らない） |
| 音声スレッド | `WaveBuffer` | 1 `WaveBuffer` につき 1 スレッド。`CrearImg()` で停止・終了 |

**固定長配列の上限（元バイナリは無検査）**:
- `EffectGroup::particles[1024]`（元は `param_1[0x409]` を上限チェックなし）
- `Effect::groups[256]`, `subEffects[256]`, `sounds[256]`
- テクスチャキャッシュ 4096 件（再構築側の `MAX_TEXTURES` 追加。元は無検査）
- `EffectElementA` のテクスチャ配列 8 本（再構築側の上限。元は `m_numTex` 本ぶん無制限に書き込み）

### 5.4 外部データ・ファイル構成

| 対象 | パス/キー | 用途 |
|---|---|---|
| FFXI インストール先 | `HKLM\SOFTWARE\PlayOnline\InstallFolder\0001` | データフォルダ取得（失敗時はカレントディレクトリ + メッセージ）。32bit プロセスは WOW6432Node にリダイレクトされ得る |
| バーチャルテーブル | ROM1: `VTABLE.DAT` / `FTABLE.DAT`、ROM2〜5: `ROMn\VTABLE2..5.DAT` / `ROMn\FTABLE2..5.DAT` | ファイル番号 → 存在フラグ、実ファイル番号 |
| DAT ファイル | ROM1: `ROM\<directory>\<file>.DAT`、ROM2〜5: `ROMn\<directory>\<file>.DAT`。`directory = FTABLE値 / 0x80`、`file = FTABLE値 % 0x80` | FFXI データ本体（チャンク列） |
| エフェクト名定義 | `.\effect.txt` | `*EFFECT INFO` 以下の `番号,名前`（`/` コメント行あり、最大 4096 件、元は名前 63 文字切り詰め） |
| 設定 | `.\ffxitool.ini` | `[GENERIC] LEVEL` を読み書きするが、デバイス作成には未使用 |
| サウンドファイル | `sound{,1..5}\win\se\seNNN\seNNNNNN.spw`（探索順 sound5→sound0） | SE 再生 |
| コマンドライン | 未使用 | - |

---

## 6. 外部インターフェース

### 6.1 ウィンドウ・画面

| 項目 | 値 |
|---|---|
| ウィンドウクラス名 | `Palladium` |
| 起動時のタイトル | `FFXIエフェクトビュア` |
| ウィンドウサイズ | 640×480 (`0x280 × 0x1e0`)、`WS_OVERLAPPEDWINDOW` |
| アイコン | リソース名 `main`（`LoadIconA(hInstance, "main")`） |
| カーソル | `IDC_ARROW` |
| 背景ブラシ | `BLACK_BRUSH` (`GetStockObject(4)`) |
| メニュー | なし |
| タイトル形式（main 検出時） | `FFXITool5 %s [%d] %s %s`（effect.txt に名前が無い場合は DAT 先頭 4 バイトの 4CC を `%s` に使用） |
| タイトル形式（読み込み失敗 / main 未検出） | `FFXITool5 [%d] %s %s` |
| タイトル例（2848） | `FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0` |
| メッセージ（D3D 失敗） | 元: `Direct3D8の初期化に失敗・・(- -)` / 再構築: `Direct3D9の初期化に失敗・・(- -)` |
| メッセージ（DS 失敗） | `DirectSound8の初期化に失敗・・(- -)` |
| メッセージ（エフェクトなし） | `この番号のエフェクトはありません。`（クライアント矩形の top を 1/3 にした矩形、`DT_CENTER`、白） |
| HUD（デバッグログ） | 固定矩形 `{0,0,320,480}`、Format `0`、色 `0xFFFFFF00`、D3DX フォント (Arial 12) |

### 6.2 入力（キーボード）

`WM_KEYDOWN` で処理。オリジナルの固定番号は asm（`wndproc_dump.txt`）基準:

| キー | 動作 |
|---|---|
| `k` | エフェクト番号 +1（元は最大 1001 回試行） |
| `m` | エフェクト番号 -1（元は最大 1001 回試行） |
| `Space` | 現在のエフェクトを再読み込み |
| `1`〜`8` | 0xAF1, 0xB80, 0xC33, 0xC60, 0xCC3, 0x113C, 0x1330, 0xD4E |
| `9` | 0xC44C |
| `0` | 0xD66 |
| `Q` | 0xBF8 |
| `W` | 0xCED |
| `E` | 0x13AE |
| `R` | 0x13F8 |

※ 参考資料 `REPORT.md` の「0=0xC44C」は誤り（asm では 9=0xC44C、0=0xD66）。

### 6.3 ファイル・レジストリ IF

- 入力: FFXI データ（`VTABLE/FTABLE`、`ROMn\...DAT`）、`effect.txt`、`ffxitool.ini`。
- 副作用: `ffxitool.ini` の `[GENERIC] LEVEL` を毎回 `GetPrivateProfileIntA` で読み、
  同じ値を `WritePrivateProfileStringA` で書き戻す（デバイス選択には使わない）。
- デバッグ出力: `OutputDebugStringA`（`DebugPrintf`）。通常実行時のファイルログはなし
  （※現在のソースには一時的な `DBG()` による `dbg_render.txt` 出力が残っているが、
  承認後除去する）。

### 6.4 終了コード

- `WM_DESTROY` → `PostQuitMessage(0)` → `WinMain` は `msg.wParam` (0) を返す。
- `RegisterClass` 失敗時は `MessageBoxA` 後 `ExitProcess(1)`。
- ウィンドウ作成失敗時は 0 を返す。

---

## 7. データフロー

### 7.1 起動〜初期エフェクト表示

```
WinMain
 ├─ InitFFXIDataFolder()                     FFXI フォルダ取得
 ├─ CreateFontA / RegisterClass / CreateWindow("Palladium")
 ├─ InitD3D(hwnd)                            D3D9 デバイス作成
 ├─ D3DXCreateFontIndirectA                   HUD フォント作成
 ├─ InitSoundDS(hwnd)                        DirectSound8 初期化
 ├─ effect.txt 読み込み                       g_effectNames 構築
 ├─ LoadEffect()                             g_effectNo=0xB20 (2848) を読み込み
 │   ├─ FreeEffect / テクスチャキャッシュ解放
 │   ├─ FFXIFile::Load(2848)                 VTABLE/FTABLE → ROM\10\56.DAT
 │   ├─ DAT チャンク走査 → type 0x20 を RegisterTextureChunk
 │   ├─ FindMainChunk('main', type 7) → SetupMainChunk
 │   └─ ウィンドウタイトル更新
 └─ メインループ (33ms 周期)
     ├─ UpdateEffectFrame ×2
     └─ RenderFrame
```

### 7.2 1 フレームの処理

```
UpdateEffectFrame(effect)        （メインループで 1 描画につき 2 回呼ばれる）
 ├─ タイムライン読み進め (eventTime <= frame)
 │   ├─ type 2    : CreateEffectGroup → ParseEffectGroupChunk
 │   ├─ type 3    : SpawnSubEffect → FindMainChunk
 │   └─ type 0x0B : SpawnSoundElement → ParseSoundElement → InitSoundElement → LoadSe/ImgLoad
 ├─ groups[]: UpdateParticleSystem → UpdateParticle / 寿命切れ削除
 ├─ subEffects[]: 再帰 UpdateEffectFrame
 └─ sounds[]: chunk != 0 かつ curTime < maxTime なら加算

RenderFrame
 ├─ !g_bD3DReady なら早期 return
 ├─ GetClientRect → HUD 矩形 (top += height/3)  ※メッセージ用
 ├─ [エフェクトなし分岐]
 │   ├─ Clear(0xff000000)
 │   ├─ BeginScene → EndScene
 │   ├─ font->DrawTextA(メッセージ, 1/3 矩形, DT_CENTER, 白)
 │   └─ Present
 └─ [エフェクトあり分岐]
     ├─ D3DXMatrixLookAtLH / PerspectiveFovLH / Identity（元は RotationYawPitchRoll(0,0,0) で結果は単位行列）
     ├─ SetTransform(VIEW/PROJECTION/WORLD)
     ├─ LightEnable(0,FALSE) / SetRenderState(...)
     ├─ Clear(0xff2a172d)
     ├─ BeginScene
     ├─ DrawEffectFrame (group → subeffect 再帰 → sound 初回 Play)
     │   └─ DrawEffectGroup → パーティクルごとに DrawParticleSprite
     │        ├─ キーフレーム補間 (位置/回転/スケール/色/UV)
     │        ├─ ワールド行列設定
     │        └─ EffectElementA/B/C::Draw → DrawPrimitiveUP
     ├─ EndScene
     ├─ font->DrawTextA(g_debugLog, 固定矩形 {0,0,320,480}, Format 0, 0xFFFFFF00)
     └─ Present
```

※ 元バイナリは D3DX8 フォントの `Begin/End` を使い、`EndScene` の**後**に
HUD を描画していた。再構築版は D3DX9 の `DrawTextA` を `BeginScene`〜`EndScene` の
内側で呼ぶ（D3D9 では意図的な差分）。

### 7.3 終了処理

```
WndProc(WM_DESTROY) → PostQuitMessage(0)
メインループ終了
 ├─ [再構築版のみ] FreeEffect(g_pEffect) → delete g_pEffect   ※元バイナリは行わない
 │   ├─ groups: FreeGroupData (particles, element) → delete
 │   ├─ subEffects: 再帰 FreeEffect → delete
 │   └─ sounds: WaveBuffer::CrearImg → delete
 ├─ テクスチャキャッシュ全 Release
 ├─ g_pFont Release
 ├─ DeleteObject(hFont)
 ├─ CleanUpD3D() (device → D3D9 release)
 └─ CleanUpDS()  (primary buffer → DirectSound8 release)
```

---

## 8. Direct3D 8 → 9 の基本方針

| 分類 | D3D8 | D3D9 |
|---|---|---|
| コアオブジェクト | `IDirect3D8` / `IDirect3DDevice8` | `IDirect3D9` / `IDirect3DDevice9` |
| デバイス生成 | `Direct3DCreate8(D3D_SDK_VERSION)` | `Direct3DCreate9(D3D_SDK_VERSION)` |
| Present Parameters | D3D8 版 | D3D9 版 + `hDeviceWindow` 設定 |
| FVF 設定 | `SetVertexShader(FVF)` | `SetFVF(FVF)` |
| テクスチャ | `IDirect3DTexture8` | `IDirect3DTexture9`（**元 Levels=0 → 再構築 Levels=1**） |
| 頂点バッファ | `IDirect3DVertexBuffer8` | `IDirect3DVertexBuffer9` |
| フォント | `D3DXCreateFont(hDev, HFONT, &font)` + `Begin/End` | `D3DXCreateFontIndirectA(hDev, &D3DXFONT_DESCA, &font)` + `DrawTextA` |
| デバイス能力 | `D3DCAPS8` | `D3DCAPS9` |
| ライト | `D3DLIGHT8` | コードでは使用せず `LightEnable(0, FALSE)` のみ |
| DirectSound | DirectSound 8 | DirectSound 8 のまま（変更なし） |

### 8.1 D3D8 固有ステートの移行規則

D3D9 では D3D8 の列挙値・定数をそのまま使えないものがあるため、以下の規則で移植する。

1. **テクスチャステージ設定のうちフィルタ系**:
   - D3D8: `SetTextureStageState(0, D3DTSS_MAGFILTER(0x10), D3DTEXF_LINEAR(2))` と
     `SetTextureStageState(0, D3DTSS_MINFILTER(0x11), D3DTEXF_LINEAR(2))`
   - D3D9: 列挙値 0x10/0x11 はステージ設定に存在しない。
     `SetSamplerState(0, D3DSAMP_MAGFILTER(5), D3DTEXF_LINEAR(2))` /
     `SetSamplerState(0, D3DSAMP_MINFILTER(6), D3DTEXF_LINEAR(2))` に移行する。
   - 現状の再構築ソースは旧数値をそのまま `SetTextureStageState` に渡しており、
     D3D9 で黙って無効になる（要修正）。
2. **D3D8 固有のレンダーステート**:
   - `SetRenderState((D3DRENDERSTATETYPE)0x28, 1)` は D3D8 の
     `D3DRS_EDGEANTIALIAS`。D3D9 に同値・同名のステートはないため、
     D3D9 では削除するか `D3DRS_ANTIALIASEDLINEENABLE(176)` 等への置換を検討する。
   - `D3DRS_SHADEMODE = 3`（`D3DSHADE_PHONG(3)` は D3D9 ヘッダにも定義があるが
     D3D9 固定機能では非対応）。D3D9 では `D3DSHADE_GOURAUD(2)` にするか無効化する。
   - 現行ソースは `RenderFrame` で `(0x09, 3)` と `(0x28, 1)` を今もそのまま
     実行しており、上記方針で要修正。
3. **D3DTA 定数**:
   - `D3DTA_DIFFUSE = 0x00000000`、`D3DTA_CURRENT = 0x00000001` は
     D3D8・D3D9 で共通（差異なし）。
   - 再構築ソースは `D3DTA_DIFFUSE` シンボルを使用しており正しい（変更不要）。

### 8.2 オリジナルとの意図的差分（管理一覧）

| 項目 | 元バイナリ | 再構築版 | 理由 |
|---|---|---|---|
| 終了時 `FreeEffect` | 呼ばない（プロセス終了任せ） | `FreeEffect` + delete を実行 | 音声スレッド/資源の明示解放 |
| 範囲ガード | なし（範囲外で C0000005） | `EffectElementC::Draw` のみ DAT ファイル範囲を検査し、無効頂点をゼロのまま描画 | 現行 FFXI データでのクラッシュ回避（方針は要承認） |
| 音声ヘッダ解析の文字 | 符号付き char を int 化 | unsigned char | 安全側（差異は注記） |
| `CreateTexture` Levels | 0（全ミップ） | 1（トップのみ） | 再構築時の暫定差（元準拠 Levels=0 へ戻すか要承認） |
| `WaveBuffer` デストラクタ | deleting dtor 0x402CE0 は `CrearImg()` を呼ばない | `~WaveBuffer()` が `CrearImg()` を呼ぶ（`FreeEffect` と二重呼び出しだが冪等） | 解放漏れ防止 |
| `k`/`m` の再試行回数 | 1001 回 | 1000 回 | 実装バグ（要修正） |
| フォント描画 | D3DX8 `Begin/End` + `DrawText`（EndScene 後） | D3DX9 `DrawTextA`（BeginScene 内） | D3DX9 仕様 |
| HUD 矩形/フラグ | デバッグログは固定 {0,0,320,480}, Format 0 | 現状は 1/3 矩形 + DT_CENTER（**不一致・要修正**） | 実装バグ |
| 配列上限 | なし（無検査） | 上限ありはテクスチャキャッシュ 4096 と ElementA テクスチャ 8 本のみ。`particles[1024]` / `groups[256]` / `subEffects[256]` / `sounds[256]` は元同様未検査 | 安全側 |
| effect.txt 名前一覧 | 4096 件 | 1024 件（`g_effectNames[1024]`） | 再構築側の差（要統一検討） |
| パーティクル type 6/7/0x1F | type 6: 半径 `rec[8]+rand()*RAND_SCALE*rec[4]` と乱数 4 回、type 7: `rec+0xc/+0x10/+0x14` 乗算と正規化、type 0x1F: `rec+0x10` に 0.0f 乗算（Y 非加算） | 一部近似・不一致（詳細は 02 F-12 / 03 §2.5） | 要修正 |
| ワールド行列順 | `Scale * RotY * RotX * RotZ * Translation` | `Scale * RotX * RotY * RotZ * Translation` | 実装バグ（要修正） |
| エレメント kind 割り当て | 0x0B→A, 0x0E→B, 0x1D→C | 現状 0x0B→C, 0x1D→A | 実装バグ（要修正、描画未達の直接原因候補） |

---

## 9. 非機能要件

| 項目 | 方針 |
|---|---|
| ビルド容易性 | `Palladium.sln` を VS2022 で開く、または `build.bat` でビルド可能 |
| 文字化け防止 | `/source-charset:utf-8 /execution-charset:.932` を必ず指定 |
| 依存関係 | DirectX SDK (June 2010) の Include/Lib をプロジェクトで自動参照 |
| ログ | 通常実行ではファイルログを出さない（一時 `DBG()` は承認後除去） |
| 安全性 | 範囲外データはガードして非クラッシュ（案・要承認）。差分として明記 |
| 保守性 | 関数コメントに元アドレスを残し、Ghidra 解析と対応付ける |
| 再現性 | 同一 FFXI データ・同一フレームで比較可能な検証手順を用意する |

---

## 10. 受け入れ基準（レビュー反映案）

1. MSBuild（`Palladium.sln`, Release|Win32）および `build.bat` がエラーなく完了する。
   - MSBuild 出力: `reconstructed\Release\ffxitool5_rebuilt.exe`
   - `build.bat` 出力: `reconstructed\ffxitool5_rebuilt.exe`
2. VS2022 から起動でき、エフェクト 2848 でウィンドウタイトルが
   `FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0` と表示される。
3. エフェクト 2848（シェル）で、オリジナルと同じエフェクト本体が描画される
   （判定方法は下記「検証条件」による）。
4. キー操作（`k` / `m` / `Space` / `1`〜`0` / `Q`〜`R`）で番号・タイトルが切り替わる。
5. 終了操作でプロセスが正常終了する（exit code 0）。
6. ソースに一時デバッグ出力（`DBG`, `dbg_render.txt` 等）や絶対パス出力が残っていない。
7. サウンド: `LoadSe` / `ImgLoad` / ADPCM デコード結果・スレッド終了が計測上正しく、
   再生可能環境では実際に SE が再生される。

### 検証条件（2848 描画比較）

- 比較タイミング: 元は 33ms 実時間駆動のため、**フレーム番号固定の計測モード実装を目標**とする。
  未実装の間は複数時刻のスクリーンショットで比較する（詳細設計 §6.3 と同一方針）。
  元バイナリは現行データで起動後 4〜6 秒程度で C0000005 を起こすため、
  比較はクラッシュ前の早期タイミングで行う。
- 比較範囲:
  - 背景色 `0xff2a172d` が一致する。
  - エフェクト本体（緑色のシェル）の有無・形状・位置・色傾向が一致する。
  - HUD デバッグログは、まず**矩形・Format・色を元仕様に合わせた上で**、
    D3DX8/D3DX9 のフォントメトリクス差による文字形状差のみ既知差分とする。
  - 画素単位の完全一致は求めない（D3DX8 vs D3DX9 のフォント・乱数時刻差のため）。
- 範囲ガード方針: **範囲外データのみスキップするガードを採用**し、差分として
  基本設計・詳細設計に明記する（要承認）。

---

## 11. 既知のリスク・未解決事項

1. **描画パリティ未達**: 再構築版は現在、背景と HUD テキストのみ描画し、
   オリジナルが描画する緑色のシェルが出ない。**エレメント kind 割り当ての逆転
   （0x0B/0x1D）が直接原因候補**（詳細設計書 7 章）。
2. **元データ形式と 2008 年版ツールの不整合**: 2026 年時点の FFXI データで
   オリジナルも C0000005 を起こす。安全ガードの方針を確定する必要がある。
3. **近似・不一致実装**: パーティクル type 6/7/0x1F の式、`DrawParticleSprite` の
   ワールド行列順、`k`/`m` の再試行回数、D3D8 固有ステートの移行
   （`CreatTex` の Levels は §8.2 の管理差分を参照）。
4. **サウンド未検証**: SE 再生・ADPCM デコード・スレッド終了の実動作確認は未実施。
5. **HUD 差分**: D3DX8/D3DX9 のフォントメトリクス差に加え、現行実装の矩形・
   Format が元仕様と異なる（色 `0xFFFFFF00` は一致。要修正）。
6. **一時デバッグ出力**: `DBG()` と `dbg_render.txt` への絶対パス出力が
   ソースに残っている（承認後除去）。
7. **effect.txt 名前一覧容量**: 元 4096 件に対し実装 1024 件（要統一）。
8. **OS 前提**: Windows 10/11 WOW64 環境での動作、`d3dx9_43.dll` の配布前提、
   レジストリの WOW6432Node リダイレクトを考慮する。

---

## 12. 用語

| 用語 | 説明 |
|---|---|
| DAT / チャンク | FFXI のデータファイル。16 バイト単位のチャンク列で構成 |
| DATHEAD | チャンク先頭 16 バイトのヘッダ（id, type:7, next:19 など） |
| main チャンク | type 7、id `main` のエフェクト定義チャンク |
| type 0x20 チャンク | テクスチャ画像チャンク |
| エフェクトグループ | type 5 チャンクで定義される粒子/メッシュの単位 |
| タイムライン | main チャンク内のイベント列（type 2/3/0x0B） |
| エレメント | 描画対象（A: メッシュ、B: LOD メッシュ、C: 補間三角形） |
