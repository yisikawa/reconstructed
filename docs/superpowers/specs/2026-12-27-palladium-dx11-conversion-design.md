# Palladium Direct3D 9 → Direct3D 11 変換設計（単体版フェーズ）

## 目的

Palladium の Direct3D 9 / D3DX9（DirectX SDK (June 2010) 依存）を
Direct3D 11 / DirectXMath（Windows SDK のみ）に置き換え、あわせて
DirectSound8 を XAudio2 に置き換える。

第 1 段階では **Palladium 単体で現状の機能をすべて維持すること**をゴールとする。
将来 `D:\projects\ModelTest`（EwhM、DX11・x64・DirectXMath 移行済み）へ統合する
前提で、デバイス注入可能な境界と ModelTest と同じ行列・シェーダ規約に合わせておくが、
実際の統合作業は本設計の対象外とする。

実装手順・具体的なシグネチャ・状態設定値・テストコードは
実装計画書 `docs/superpowers/plans/2026-12-27-palladium-dx11-conversion.md` に分離している。

## ゴール / 非ゴール

### ゴール

- DirectX SDK (June 2010) なしでビルド・実行できる（Windows SDK 10.0 のヘッダと
  `d3d11.lib` / `dxgi.lib` / `d3dcompiler.lib` / `xaudio2.lib` / `ole32.lib`（XAudio2 の COM 初期化用）
  ほか Windows SDK のライブラリのみ）
- 現行機能の維持:
  - `effect_renew.txt` の読み込みとパネル（カテゴリ・エフェクト一覧・schedule コンボ）
  - AltanaView カメラ（RH、fov 1.0、aspect 800/600、near 0.125、far 64）での描画
  - エレメント A / B / C / Ring の描画、2 パス override 描画、パーティクルの深度順描画
  - 固定機能で行っていたテクスチャ合成・ブレンド・Z 制御の等価な再現
  - HUD テキスト（`g_debugLog`、エフェクト未選択時のメッセージ）
  - XAudio2 によるサウンド再生（`.spw` の ADPCM / PCM 再生、ループ、停止）
  - `k` / `m` / Space 操作、メニュー、パネル表示切替、800×600 ウィンドウ
  - `tests/engine_tests.exe` がすべて通る

### 非ゴール（今回変更しない）

- `effect_renew.txt` ローダー、パネル UI、メニュー、ウィンドウ操作
- DAT 読み込み・チャンク解析・チャンネルエンジン・パーティクル更新・
  色計算（`MulColor255` / `MulColor128` / `PackColorRGBA` 等）・CPU 側行列計算の式
- エフェクトの視覚的な挙動変更（等価性を優先する）
- サウンドの ADPCM デコード式、`.spw` ヘッダ解析、`ReadData` のループ処理、
  チャンクサイズ計算（音声 API 以外の部分は変更しない）
- パン／音量制御の新規追加、音声デバイス切替 UI（現行に存在しない機能）
- ModelTest への実際の統合、DLL 化、x64 化、`/MD` への変更
- ウィンドウリサイズへの追従（現行は WM_SIZE を DefWindowProc に委譲しており、
  D3D9 は初期化時のクライアント領域サイズでバックバッファを作り、そのままクライアント
  領域へ伸縮表示している。同じ挙動を維持する）

### アンチゴール

- D3D9 の固定機能パイプラインを別途再実装して「形だけ DX11」にすること
  （DirectXMath を使う純粋な DX11 パイプラインに置き換える）
- D3DX9 / DirectSound の DLL を実行時に残すこと
- エフェクトごとの個別補正で見た目を合わせること（シェーダ・ステートの等価変換で対応する）

## 制約

- Win32 32bit / MSVC v143 / MultiByte (CP932)、`/source-charset:utf-8 /execution-charset:.932`
- `build.bat` と `Palladium.vcxproj`（Debug/Release Win32）でビルドできること
- `tests/build_tests.bat` で `tests/engine_tests.exe` をビルド・実行できること
- Windows SDK 10.0 に含まれるヘッダ・ライブラリのみ使用する
- バックバッファは `InitD3D` 時点のクライアント領域サイズで固定し、WM_SIZE では再作成しない。
  `Present` は同期なし（現行の 30fps ループを維持）
- AltanaView の投影行列は現行どおり aspect 800/600 の定数のまま
- 文字列は現行どおり CP932 の ANSI 文字列として扱う
- 音声は XAudio2 を使用し、DirectSound8 のヘッダ・ライブラリ・型はすべて削除する

## 検討した方式

| 方式 | 内容 | 評価 |
|---|---|---|
| 案 A | 単体完結の DX11 レンダラへ置換 | 動くが、ModelTest 統合時にデバイス・スワップチェーン・テクスチャ生成が重複し再作業が必要 |
| **案 A'（採用）** | デバイス注入型の DX11 エフェクトレンダラ＋単体ホスト | 単体で完結しつつ、ModelTest 統合時はホストを差し替えるだけ。数学ヘッダ・シェーダ規約・テクスチャ形式を ModelTest と揃える |
| 案 B | エレメントクラスまで DX11 ネイティブに全面書き換え | ModelTest の `DxMath.h`・`CreateTextureSrv()`・`row_major` CB 規約を流用できず、変更量と視覚回帰リスクが大きい |
| 案 C | D3D9On12 / DXVK 等の互換レイヤー | コード変更は最小だが DX9/D3DX9 依存が残り、外部 DLL 依存も増える |

採用理由: 第 1 段階の要求「Palladium 単体で現状機能を満足」を満たしつつ、
ModelTest 側の既存資産（`include/ewhm/DxMath.h`、`AppRenderer` の DX11 初期化、
`CreateTextureSrv` のフォーマット変換、`row_major float4x4` の CB 規約）と噛み合わせられるため。
音声は Windows SDK 標準で複数ボイスのミックスとストリーミングを備える XAudio2 を採用する。

## 全体アーキテクチャ

```
+----------------------------- 単体ホスト (dx11_gfx.cpp) -----------------------------+
| ウィンドウ / スワップチェーン / RTV・DSV / Present / HUD テキスト / XAudio2         |
+----------------------------------------------------------------------------------------+
                     | device, context を注入           ^ 描画呼び出し
                     v                                  |
+----------------------------- EffectRenderer (effect_renderer.cpp) -------------------+
| シェーダ / 入力レイアウト / ステートオブジェクト / 動的 VB / CB / テクスチャ SRV キャッシュ |
| View・Proj 保持 / グループ状態スナップショット                                      |
+----------------------------------------------------------------------------------------+
                     ^ GfxDrawPrimitives 等の薄い自由関数（g_pEffectRenderer 経由）
                     |
+---------------- 既存エフェクトエンジン（CPU 側ロジックは不変） ------------------------+
| effect_data / effect_elements / effect_runtime / effect_channel / ffxi_file        |
+----------------------------------------------------------------------------------------+
```

- `dx11_math.h` が D3DX 数学型・関数の互換層を提供し、既存コードとテストの変更を最小化する。
- エフェクト描画は CPU 側で頂点を生成・ワールド変換し、シェーダは View / Proj のみを適用する。
- テクスチャは `typedef ID3D11ShaderResourceView GfxTexture;` として既存のポインタ型を置き換える。

## 主要な設計判断

### 数学互換層

- ModelTest の `include/ewhm/DxMath.h` と同じ D3DX 互換型・関数（DirectXMath ベース）を
  `dx11_math.h` に用意し、Palladium が必要とする RH 系カメラ関数と
  `D3DXMatrixRotationYawPitchRoll` を追加する。
- 行列規約は D3DX と同じ row-major / 行ベクトル（`v * M`）を維持し、HLSL 側は
  ModelTest と同じ `row_major float4x4` で受けて `mul(pos, matrix)` する。
- 既存の `D3DMATRIX` 64 バイト・row-major レイアウトは互換エイリアスで維持する。
- 将来 ModelTest の `include/ewhm/DxMath.h` と共通化できる形を保つ。

### デバイス・表示

- `D3D11CreateDeviceAndSwapChain` で生成。ドライバは HARDWARE、失敗時 WARP にフォールバック。
  Feature Level は 11_0 → 10_1 → 10_0。
- バックバッファは `InitD3D` 時のクライアント領域サイズで固定し、WM_SIZE では再作成しない
  （D3D9 の `BackBufferWidth/Height = 0` と同じ挙動）。
- スワップチェーンは Windowed / `DXGI_SWAP_EFFECT_DISCARD` / `R8G8B8A8_UNORM` / MSAA なし。
  深度は `D24_UNORM_S8_UINT`。Present は同期なし。
- クリア色は D3D9 の `0xff2a172d` を RGBA フロートへ変換して再現する。
- D3D9 のソフトウェア／REF フォールバックは DX11 では HARDWARE → WARP に置き換える。

### テクスチャ

- DXT3 / DXT1 / パレット形式をそれぞれ `BC2_UNORM` / `BC1_UNORM` / `B8G8R8A8_UNORM` の
  IMMUTABLE テクスチャ＋SRV として生成する。パレット展開の上下反転とバイト順は現行を維持する。
- テクスチャの生成・解放は既存のキャッシュ構造（`g_texCache`）と解放箇所
  （`LoadEffect` でのキャッシュクリア、WinMain 終了時）をそのまま使い、SRV の
  `Release()` に置き換える。
- 未バインドテクスチャ用に 1×1 の白 SRV をレンダラ初期化時に生成し、
  D3D9 でテクスチャ未設定時のデフォルト（白）を再現する。

### 固定機能パイプラインの置換

- シェーダは VS / PS 各 1 本（HLSL は exe に組み込んだ文字列を実行時コンパイルする）。
  PS は `saturate(texSample * vertexColor * 4.0)` で `D3DTOP_MODULATE4X` を再現する。
- テクスチャ未設定の描画も白 SRV をバインドして同じ PS を通し、乗算規則を統一する。
- 入力レイアウトは `D3DTEXVERTEX` / `SimpleVertex` / `RingVertex` の 3 種。
  頂点色は `B8G8R8A8_UNORM` として読み込み D3D9 と同じ RGBA を得る。
- `DrawPrimitiveUP` は再利用する動的頂点バッファ（`Map(WRITE_DISCARD)`）に置き換える。
  三角形リスト／ストリップの構成と頂点数計算は現行どおり。
- サンプラはリニアフィルタ／ラップ（1 MIP のみ）。

### レンダーステート

- 固定機能ステートはイミュータブルなステートオブジェクトへ置換し、組み合わせをキャッシュする。
  D3D9 のデフォルト（例: 深度比較は `LESS_EQUAL`）を明示的に再現する。
- ブレンド式は `blendFlags` に、深度は `groupFlags` に、2 パス目のブレンド／Z 無効化は
  override パスにそれぞれ対応させる。
- `IDirect3DStateBlock9` は廃止し、レンダラが変更するバインドを
  `GfxStateSnapshot` で保存・復元する。グループ終了時に必ず元へ戻す。

### レンダラ境界

- `EffectRenderer` は `ID3D11Device*` / `ID3D11DeviceContext*` を `Initialize()` で注入され、
  シェーダ・ステート・VB・白 SRV・保持行列・キャッシュをインスタンス内に所有する。
- 既存エフェクトコードはグローバルポインタ `g_pEffectRenderer` 経由の薄い自由関数
  （`GfxDrawPrimitives` / `GfxSetGroupStates` / `GfxBeginGroup` / `GfxEndGroup` /
  `GfxSetViewProj` / `GetEffectViewMatrix` / `CreatTex` ほか）を使う。
- `g_pEffectRenderer == NULL`（ヘッドレステスト・初期化前）のとき、描画系は何もせず失敗を返し、
  テクスチャ生成・キャッシュ参照は NULL を返し、`GetEffectViewMatrix` は
  `BuildAltanaCamera` にフォールバックする。
- ヘッドレステストは `effect_renderer.cpp` のみをリンクし、ホスト（ウィンドウ・スワップチェーン・
  HUD テキスト）はリンクしない。HUD テキストは単体ホスト側の機能とする。

### View 行列の契約

- `GetEffectViewMatrix` は現行 D3D9 の挙動を再現する:
  - レンダラ未初期化／デバイスなし（テスト等）: `BuildAltanaCamera` の View にフォールバック。
  - レンダラ初期化後: 保持 View を返す。初期値は単位行列（D3D9 の SetTransform 前の既定値）。
    `RenderFrame` が毎フレーム `GfxSetViewProj` で Altana View/Proj を設定する。
  - メインループ 1 回目（`UpdateEffectFrame` が `RenderFrame` より先）は identity、
    以降は Altana View となる。

### HUD テキスト

- `ID3DXFont`（Arial, 高さ 12, `DrawTextA`）を、GDI で文字列を DIB に描いてテクスチャ化し
  正射影クアッドで描く軽量テキスト描画に置き換える（追加ライブラリ依存なし）。
- 矩形・色・フラグ（`DT_CENTER`、`{0,0,320,480}` など）は現行呼び出しを維持する。
- 合格基準はピクセル一致ではなく機能的・可読性の同等（フォント・サイズ・矩形・色・中央揃え・
  クリップが同じで読めること）。`LOGFONT.lfHeight` は `-12` を使う。
- 日本語が Arial で表示されない場合は検証時の目視で判断し、フェイス名を静的に `MS Gothic` へ
  変更する（実行時の自動判定は作らない）。

### オーディオ（DirectSound8 → XAudio2）

- エンジンとマスタリングボイスを `InitSoundDS` / `CleanUpDS` で生成・解放する。
- `WaveBuffer` ごとに 1 本の `IXAudio2SourceVoice` を持ち、既存のイベント駆動スレッドと
  チャンクサイズ・ADPCM デコード・`ReadData` のループ処理をそのまま流用する。
- `IXAudio2VoiceCallback::OnBufferEnd` で既存イベントを Set し、スレッドが次のチャンクを
  `SubmitSourceBuffer` する。`pAudioData` は再生完了まで保持し、`OnBufferEnd` 後に再利用する。
- XAudio2 ネイティブのループ機能は使わず、現行どおり `ReadData` で巻き戻す。
- 複数同時再生は XAudio2 のミックスに任せる。パン／音量は現行未使用のため設定しない。

### ビルド設定

- `Palladium.vcxproj` / `build.bat` / `tests/build_tests.bat` から DXSDK 参照と
  `d3d9.lib` / `d3dx9.lib` / `dsound.lib` / `dxguid.lib` を削除し、
  `d3d11.lib` / `dxgi.lib` / `d3dcompiler.lib` / `xaudio2.lib` / `ole32.lib` に変更する。
- テストビルドは `d3d_gfx.cpp` を `effect_renderer.cpp` に置き換え、`dx11_gfx.cpp` はリンクしない。

## 検証方針

具体的なコマンド・試験コード・比較手順は実装計画書に記載する。設計としての受け入れ条件は:

1. DirectX SDK (June 2010) が無い環境でビルド成功し、実行ファイルが
   `d3d9.dll` / `d3dx9_*.dll` / `dsound.dll` に依存しない。
2. 既存の `engine_tests.exe` が全通する（数学互換・null レンダラ契約を含む）。
3. DX9 版（コミット `7cde70d`）と代表エフェクトのスクリーンショットが、ラスタライズ／フィルタの
   LSB 差を除き形状・位置・色・UV・透過で一致する。
4. HUD テキストが現行の矩形・色・中央揃えで判読可能に表示される。
5. XAudio2 で再生・ループ・同時再生・切替・終了が安定して動作する。
6. ステート復元により、エフェクト描画後の HUD や次グループの描画が影響を受けない。

## 将来の ModelTest 統合との境界（今回の実装対象外）

- `EffectRenderer` は device/context を外部から受け取るだけなので、統合時は ModelTest の
  `AppRenderer` が持つ device/context と View/Proj を渡し、現在の RTV/DSV へ描画して
  描画後に ModelTest のステートを復元する。
- 単体ホストが所有するスワップチェーン・ウィンドウ・HUD テキスト・XAudio2 は統合時に
  ModelTest 側の構成へ差し替える。
- `dx11_math.h` は ModelTest の `include/ewhm/DxMath.h` と互換にしておき、統合時に共通ヘッダへ統合する。
