# Palladium (ffxitool5) 再構築版 — Direct3D 9 対応

## 概要

`ffxitool5.exe`(Ver.8.02.05.0, 内部名 Palladium, 2008-02-05 ビルド)の Ghidra 解析結果と
`old_src/` の共有モジュール (ffxi.cpp / ffxidx3d.cpp / Selenium.cpp) を元に、
`Palladium.cpp` を再構築し、**Direct3D 8 → Direct3D 9** に移植したものです。
その後、責務ごとに複数ファイルへリファクタリングしています。

- 元バイナリ: Direct3D 8 (`d3d8.dll` / `d3dx8`) + DirectSound 8 (`dsound.dll`)
- 本ソース: **Direct3D 9 (`d3d9.dll` / `d3dx9_43.dll`)** + DirectSound 8 (`dsound.dll`)
- サウンド処理・エフェクト DAT パーサ・パーティクル処理・タイムライン処理は
  ほぼ同じ構造で再現しています。

## ファイル

| ファイル | 説明 |
|---|---|
| `palladium.h` / `effect_elements.h` / `sound.h` | 共通型・定数・クラス宣言・共有グローバル/関数プロトタイプ |
| `palladium_main.cpp` | エントリポイント (`WinMain` / `WndProc` / `LoadEffect` / `effect.txt` 読み込み) |
| `palladium_util.cpp` | 共通ユーティリティ (`Utf8ToAnsi` / `Rand01` / `DebugPrintf` / `LogAppend` / `MulColorARGB` / `InterpKeyframe`) |
| `ffxi_file.cpp` | FFXI データアクセス (`FFXIFile`、VTABLE/FTABLE 解決) |
| `d3d_gfx.cpp` | Direct3D 9 初期化・テクスチャキャッシュ・フレーム描画 |
| `sound.cpp` | サウンド (`WaveBuffer` / ADPCM / DirectSound / `.spw` 読み込み) |
| `effect_elements.cpp` | エレメント描画 (`EffectElementA/B/C`) |
| `effect_data.cpp` | エフェクトデータ解析・グループ生成・スケジュール |
| `effect_runtime.cpp` | パーティクル更新・描画・タイムライン処理 |
| `panel.cpp` | エフェクトパネル UI |
| `Palladium.rc` | アイコンリソース (`main` = `main3.ico`, old_src から流用) |
| `main3.ico` | アイコン |
| `Palladium.sln` / `Palladium.vcxproj` | Visual Studio 2022 用ソリューション / プロジェクト (Win32, Release/Debug) |
| `build.bat` | MSVC 2022 + DirectX SDK (June 2010) でのビルドスクリプト |
| `ffxitool5_rebuilt.exe` | ビルド結果 (検証用) |
| `effect.txt` | エフェクト名定義 (`*EFFECT INFO`、UTF-8)。`*EFFECT INFO` 内の `//` 行のうちカンマを含まない行はエフェクトパネルのカテゴリ名になる（`//2910,br_s` のようなカンマ付きのコメントアウト行は無視）。`reconstructed` 単体で動作するよう同梱 |
| `ffxitool.ini` | `[GENERIC]` セクションの設定ファイル（`LEVEL` はデバイス選択に未使用。`PANEL` / `PANEL_CATEGORY` / `PANEL_EFFECT` はエフェクトパネルの状態保存用） |
| `tools/verify_window.ps1` | 起動・タイトル・GREEN ピクセル数・キー切替・終了を検証する PowerShell スクリプト |
| `tools/verify_panel.ps1` | エフェクトパネル（パレット表示・カテゴリ/一覧・即時反映・メニュー切替・メイン移動追従・`ffxitool.ini` 永続化・`k` キーとの同期）を自動検証する PowerShell スクリプト |
| `docs/01-basic-design.md` / `02-functional-design.md` / `03-detailed-design.md` | 基本設計・機能設計・詳細設計 |
| `docs/superpowers/plans/2026-12-22-palladium-dx9-fixes.md` (+ `.ja.md`) | 実装計画 |
| `docs/superpowers/plans/2026-12-23-palladium-refactor.md` | リファクタリング実装計画 |

## ビルド

必要条件:
- Visual Studio 2022 (MSVC v14.x, x86 ツールセット)
- DirectX SDK (June 2010) — `d3dx9.h` / `d3dx9.lib` 用
  - 環境変数 `DXSDK_DIR` が未設定の場合は `build.bat` 内で
    `C:\Program Files (x86)\Microsoft DirectX SDK (June 2010)\` を使用します。

```bat
cd reconstructed
build.bat
```

手動ビルドの場合:

```bat
call "...\VC\Auxiliary\Build\vcvars32.bat"
set INCLUDE=%DXSDK_DIR%Include;%INCLUDE%
set LIB=%DXSDK_DIR%Lib\x86;%LIB%
rc /nologo /fo Palladium.res Palladium.rc
cl /nologo /EHsc /MT /O2 /source-charset:utf-8 /execution-charset:.932 ^
   palladium_main.cpp palladium_util.cpp ffxi_file.cpp d3d_gfx.cpp sound.cpp effect_elements.cpp effect_data.cpp effect_runtime.cpp panel.cpp Palladium.res /link /SUBSYSTEM:WINDOWS /OUT:ffxitool5_rebuilt.exe
```

- `/source-charset:utf-8 /execution-charset:.932` は、UTF-8 で書かれた日本語 UI 文字列を
  実行時に Shift-JIS (CP932) にするために必要です。
- ビルド結果 `ffxitool5_rebuilt.exe` のインポート DLL は
  `d3d9.dll`, `d3dx9_43.dll`, `dsound.dll`, `winmm.dll`, `user32.dll`, `gdi32.dll`,
  `advapi32.dll`, `kernel32.dll` です (DX8 の `d3d8.dll` は使用しません)。

## 動作について

実行には FFXI のデータ (レジストリ `HKLM\SOFTWARE\PlayOnline\InstallFolder\0001` または
カレントディレクトリの FFXI フォルダ構成) が必要です。
`effect.txt` は UTF-8 で記述します (`*EFFECT INFO` セクション)。旧来の CP932 版もそのまま読み込めます。
本フォルダには `effect.txt` と `ffxitool.ini` を同梱しているため、`reconstructed` フォルダ単体
（`ffxitool5_rebuilt.exe` をこのフォルダから実行）で動作します。検証スクリプト
`tools\verify_window.ps1` も既定でこのフォルダをカレントディレクトリとして起動します。

操作方法 (元バイナリと同じ):
- `k` / `m`: 次のエフェクト / 前のエフェクト (存在する番号までスキップ)
- `Space`: 現在のエフェクトを再読み込み
- `1`〜`8`, `9`, `0`, `Q`, `W`, `E`, `R`: 固定エフェクト番号へジャンプ
  (1=0xAF1, 2=0xB80, 3=0xC33, 4=0xC60, 5=0xCC3, 6=0x113C, 7=0x1330, 8=0xD4E,
   9=0xC44C, 0=0xD66, Q=0xBF8, W=0xCED, E=0x13AE, R=0x13F8)

## エフェクトパネル

メインウィンドウの右隣に表示される独立のパレットウィンドウ（タイトル `エフェクト一覧`）から、
`effect.txt` のカテゴリとエフェクト名を一覧で選んで切り替えられます。
画面右端に収まらない場合はメインウィンドウの左隣に表示されます。

- **表示/非表示**: メインメニュー「表示(V)」→「エフェクトパネル(P)」で切り替えます
  （メニュー項目のチェック状態がパネルの表示状態。パレットの × で閉じた場合も破棄せず非表示にし、
  チェックを外します）。メインウィンドウを移動するとパレットも右隣に追従します。
  パレットの起動時表示・メニューからの再表示はメインウィンドウのフォーカスを奪いません。
- **スケジュール選択**: パレット上部の `schedule` コンボボックスには、選択中エフェクトの DAT に含まれる
  タイムライン（type 7 チャンク: `main` / `mai0` / `sub0` / `tgt0` など）がそのまま並びます。
  選択したスケジュールをルートとして即座に再生します（AltanaView の Schedule と同じ考え方）。
  既定は `tgt*` / `trg*` / `trs*` / `tar*` があればそれを、なければ `main`、それもなければ先頭を選びます。
  別のエフェクトへ切り替えたときは、同じ名前のスケジュールがあれば選択を維持し、なければ既定選択に戻ります。
- **選択**: 上部のカテゴリ（コンボボックス）でカテゴリを選ぶと、下のエフェクト一覧（リストボックス）が
  そのカテゴリの項目に入れ替わります。行は `2801 ケアル` の形式（番号 + 半角スペース + 名前）で表示され、
  項目を選択した時点で即座にそのエフェクトを読み込みます（ダブルクリックや Enter 確定は不要）。
- **キーボード操作との関係**: パレットにフォーカスがある間は、メインウィンドウの `k` / `m` / `1`〜`9`・`0` /
  `Q`〜`R` / `Space` は効きません（エフェクト表示領域をクリックするとメインフォーカスに戻ります）。
  逆にメイン側で `k` / `m` や固定キーでエフェクトを切り替えた場合は、パネルのカテゴリ・選択行が追従します
  （この追従では `ffxitool.ini` は更新されません）。
- **設定の保存 (`ffxitool.ini` の `[GENERIC]` セクション)**

  | キー | 内容 | 既定値 |
  |---|---|---|
  | `PANEL` | パネル表示状態（1=表示, 0=非表示） | 1 |
  | `PANEL_CATEGORY` | 選択中カテゴリの 0 始まり番号（範囲外・不正値は無視） | 現在のエフェクトを含むカテゴリ（無ければ 0） |
  | `PANEL_EFFECT` | 最後に選んだエフェクト番号。起動時にカテゴリ内に存在すればそのエフェクトを読み込む | なし（未指定・不正時は従来どおり 2848 シェル） |

  値はパネルの表示切替・カテゴリ変更・項目選択のたびに書き込まれ、次回起動時に復元されます。
  復元内容は「最後にパネル上で行った操作」を反映したものです。メイン側の `k` / `m` や固定キーによる
  切替はパネルの見た目だけを追従させ、`ffxitool.ini` には書き込まれません。
  自動検証は `tools\verify_panel.ps1` で実行できます。

## Direct3D 9 への移植点

| 元 (D3D8) | 移植後 (D3D9) |
|---|---|
| `Direct3DCreate8(D3D_SDK_VERSION)` / `IDirect3D8` | `Direct3DCreate9(D3D_SDK_VERSION)` / `IDirect3D9` |
| `IDirect3DDevice8` | `IDirect3DDevice9` |
| `SetVertexShader(FVF)` | `SetFVF(FVF)` |
| `IDirect3DTexture8` / `IDirect3DVertexBuffer8` | `IDirect3DTexture9` / `IDirect3DVertexBuffer9` |
| `CreateTexture(..., levels=0, ...)` | `CreateTexture(..., levels=1, ...)` (mip 1 レベル) |
| `DrawPrimitiveUP(type, count, ptr, stride)` | 同じ (`IDirect3DDevice9::DrawPrimitiveUP`) |
| `D3DX8` の `D3DXCreateFont(hDev, HFONT, &font)` | `D3DXCreateFontIndirectA(hDev, &D3DXFONT_DESCA, &font)` |
| `ID3DXFont::Begin/End` + `DrawText` | `ID3DXFont::DrawTextA` (D3DX9 は Begin/End なし) |
| `D3DLIGHT8` / `D3DCAPS8` | `D3DLIGHT9` / `D3DCAPS9` |
| `D3DXMatrix*` (D3DX8) | `D3DXMatrix*` (D3DX9、API 名は同じ) |
| `SetTextureStageState(0, D3DTSS_MAGFILTER/MINFILTER, D3DTEXF_LINEAR)` (D3D8 値 0x10/0x11) | `SetSamplerState(0, D3DSAMP_MAGFILTER/MINFILTER, D3DTEXF_LINEAR)` |
| `SetRenderState(0x09, 3)` (`D3DSHADE_PHONG`) | `SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD)` |
| `SetRenderState(0x28, 1)` (`D3DRS_EDGEANTIALIAS`) | `SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, TRUE)` |
| `D3DTA_DIFFUSE = 0` | 同じ（D3D8・D3D9 共通、変換不要） |

DirectSound 部分は元バイナリと同じ DirectSound 8 (`IDirectSound8` / `IDirectSoundBuffer` /
`IDirectSoundNotify`) のままです。

## 再構築の対応関係 (主な関数)

| 元アドレス | 関数名 | 内容 |
|---|---|---|
| 0x401000 | `InitFFXIDataFolder` | FFXI インストールフォルダ取得 (old_src/ffxi.cpp) |
| 0x4010D0/0x401280/0x4012E0 | `_GetFileNameFromIDsub` / `GetFIDFromID` / `GetFileNameFromID` | VTABLE/FTABLE → DAT パス (ROM1〜ROM5 対応) |
| 0x401360/0x401440 | `FFXIFile::LoadFile` / `Load` | DAT ファイル読み込み |
| 0x4014A0/0x401540 | `InitSoundDS` / `CleanUpDS` | DirectSound8 初期化 |
| 0x401580/0x401740/0x4018D0 | `CreatTex` / `InitD3D` / `CleanUpD3D` | D3D 初期化・テクスチャ生成 (old_src/ffxidx3d.cpp) |
| 0x401A10/0x402410/0x4028F0/0x402BC0 | `decodeADPCM` / `WaveBuffer::Init` / `LoadSe` / `ImgLoad` | サウンド (ADPCM/PCM, SeWave/BGMStream) |
| 0x402DF0 | `RegisterTextureChunk` | type 0x20 画像チャンクをテクスチャキャッシュ登録 |
| 0x403030/0x403650/0x403E20 | `EffectElementB::Draw` / `EffectElementC::Draw` / `EffectElementA::Draw` | エフェクトメッシュ描画 3 種 |
| 0x403880/0x404750/0x4050B0 | `UpdateParticle` / `UpdateParticleSystem` / `DrawParticleSprite` | パーティクル生成・更新・描画 |
| 0x4041B0 | `ParseEffectGroupChunk` | type 5 チャンク (サブチャンクテーブル/アニメーションチャンネル) 解析 |
| 0x4055A0/0x405610/0x4057A0/0x4058F0 | `CreateEffectGroup` / `DrawEffectGroup` / `UpdateEffectFrame` / `DrawEffectFrame` | タイムライン・グループ・サブエフェクト・サウンド制御 |
| 0x405E30 | `LoadEffect` | エフェクト読み込み + ウィンドウタイトル更新 |
| 0x406120 | `WndProc` | キー操作 (k/m/Space/1-0/Q-R) |
| 0x406350 | `WinMain` | 初期化・effect.txt 読込・33ms ループ・描画 |

## 動作確認結果

`tools\verify_window.ps1` とオリジナル `ffxitool5.exe` のスクリーンショット比較による確認結果です。

- ビルド: `build.bat` および MSBuild Release|Win32 が成功
- インポート: `d3d9.dll` / `d3dx9_43.dll` / `dsound.dll` あり、`d3d8.dll` なし
- タイトル: `FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0`
  （`m` キーで `FFXITool5 プロテスV [2847] ROM\10\55.DAT Ver.8.02.05.0` に切替）
- 実行中 `ALIVE=True`、終了コード `0`（オリジナルは終了時 `0xC0000005`）
- エフェクト 2848 の 2 秒時点: GREEN ピクセル数 2325（オリジナル 2295）、
  効果領域の平均 RGB は一致（`screenshots/screenshot_original.png` との大字差分 0.07%）
- 3 秒時点: GREEN 138 前後（オリジナル 149）で近似。4 秒はオリジナルが
  3〜4 秒付近でほぼ停止／クラッシュするため比較対象外
- サウンド: DirectSound セッションが Active、ピーク値はオリジナルとほぼ一致し、
  エフェクト切替で再起動・ハングなし（耳での再生確認は未実施）

## 再現性修正の要点

- **エレメント kind 割り当て**: `0x0B → EffectElementA`（type 0x1F）、
  `0x0E → EffectElementB`（type 0x21）、`0x1D → EffectElementC`（type 0x25）
- **色チャネルセッター**: `SetBlue/SetGreen/SetRed/SetAlpha` は正規化 float に
  `255.0f` を乗算してから int 切り捨て（元 asm 0x402E60〜0x402EF0、定数 0x4301c8）。
  この乗算がないと全アルファが 0 になり描画されません
- **パーティクル type 6 / 7 / 0x1F**: 元 asm に合わせて半径計算・乱数消費順・軸スケール・
  正規化・Y 成分（`rec+0x10 * 0.0f`）を修正。方向正規化は type 0x1F の後に実行
- **ワールド行列順**: `Translation(0,0,0) → Scaling → RotY(rot[1]) → RotX(rot[0])
  → RotZ(rot[2]) → Translation(pos)`（元 asm 0x40543F〜0x405552 で確認）
- **HUD**: デバッグログは固定矩形 `{0,0,320,480}`・Format 0・色 `0xFFFFFF00`
- **細部**: `k`/`m` の最大試行 1001 回、タイムライン長と `.spw` ヘッダの符号付き char、
  `nSamplesPerSec` の `& 0x7fffffff`、`ParseSoundElement` のルートサイズ検証、
  effect.txt 名前一覧 4096 件・大小区別 `strncmp`
- 一時デバッグ計測（`DBG()` / `dbg_render.txt`）は除去済み

## 意図的な差分・注意点

- `CreateTexture` のミップレベル数は元の 0 ではなく 1（トップレベルのみ生成）
- `EffectElementC::Draw` にのみ、`g_effectFile` 全体に対する範囲ガードを追加
  （範囲外の頂点はゼロのまま残し、全三角形は描画）
- 終了時に `FreeEffect` を実行する（元はプロセス終了任せ）。`~WaveBuffer()` も
  `CrearImg()` を呼ぶため `FreeEffect` と二重呼び出しになるが冪等
- HUD フォントは D3DX9 の非アンチエイリアス描画のため、オリジナル（D3DX8）より
  字形が硬い（文言・位置は一致）
- テクスチャはグローバルキャッシュ (`g_texCache`) が所有し、キャッシュ側でのみ Release
  します（元の要素クラスによる Release との二重解放を回避）
- 元コードの境界チェック欠如（パーティクル配列など）は一部そのままですが、
  `LogAppend` とテクスチャキャッシュ／`EffectElementA` テクスチャ数には上限を追加しています
- 元の `ParseEffectGroupChunk` / `LoadEffectGroup` には `dwSize >= 8` の事前検査がなく、
  極端に短い DAT では読み取り範囲外になる既知の未修正点があります
