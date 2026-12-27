# Palladium Direct3D 11 / XAudio2 変換 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Palladium 単体版の Direct3D 9 / D3DX9 / DirectSound8 依存を Direct3D 11 / DirectXMath / XAudio2（Windows SDK のみ）へ置換し、現行機能と見た目を維持する。

**Architecture:** `EffectRenderer`（デバイス注入型 DX11 クラス＋グローバルポインタと薄い自由関数）を新設し、既存の CPU 側頂点生成・チャンネルエンジンはそのままに固定機能描画を HLSL＋ステートオブジェクト＋動的 VB へ置換する。単体ホスト `dx11_gfx.cpp` がデバイス・スワップチェーン・HUD テキスト・XAudio2 を所有し、エフェクトコードは `g_pEffectRenderer` 経由で描画する。

**Tech Stack:** C++ (Win32 x86, MSVC v143, MultiByte/CP932), Direct3D 11 (`d3d11.lib` / `dxgi.lib` / `d3dcompiler.lib`), DirectXMath, XAudio2 (`xaudio2.lib`), Win32 GDI, PowerShell/batch ビルド

**Spec:** `docs/superpowers/specs/2026-12-27-palladium-dx11-conversion-design.md`

## Global Constraints

- Win32 32bit / MSVC v143 / `CharacterSet=MultiByte` / `/source-charset:utf-8 /execution-charset:.932` を維持する。
- DirectX SDK (June 2010) のヘッダ・ライブラリ（`DXSDK_DIR`）に依存しない最終状態にする。
- 使用ライブラリは Windows SDK の `d3d11.lib` / `dxgi.lib` / `d3dcompiler.lib` / `xaudio2.lib` / `ole32.lib`（XAudio2 の COM 初期化用） / `winmm.lib` / `user32.lib` / `gdi32.lib` / `advapi32.lib` のみ（`d3d9` / `d3dx9` / `dsound` は削除）。
- CPU 側の頂点生成、色計算（`MulColor255` / `MulColor128` / `PackColorRGBA`）、チャンネルエンジン、ADPCM デコーダ、`ReadData()` のループ、`.spw` ヘッダ解析は変更しない。
- `tests/engine_tests.cpp` の既存テストはすべて通り、`cmd /c tests\build_tests.bat` の出力が `ALL PASS` であること。
- `build.bat` のビルド出力が `Build OK: palladium.exe` であること。
- バックバッファは `InitD3D` 時のクライアント領域サイズで固定し、WM_SIZE で再作成しない。AltanaView 投影は aspect 800/600 の定数のまま。
- HUD テキストの合格基準はピクセル一致ではなく機能的・可読性の同等（Arial / 高さ 12 相当、矩形・色・中央揃えを現行維持）。
- 各タスクのコミットは、このプランが承認された実行フロー（subagent-driven-development または executing-plans）の一部として行う。

## Review Focus

- `g_pEffectRenderer == NULL`（ヘッドレステスト・初期化前）で `GetEffectViewMatrix` / `GfxDrawPrimitives` / `CreatTex` を呼んでもクラッシュせず、View は `BuildAltanaCamera` にフォールバックし描画系は失敗を返す。
- テクスチャ未設定の描画（ElementA のグループ描画、リング要素）が白 SRV バインド経由で D3D9 の `MODULATE4X` 相当（`saturate(tex * color * 4)`）を再現する。
- DXT1 / DXT3 / パレットテクスチャの上下反転・BGR 順・透過が DX9 版と一致する。
- レンダラ初期化直後・1 フレーム目の View は identity、以降は Altana カメラ View になる（`UpdateEffectFrame` が `RenderFrame` より先に走る現行順序を維持）。
- XAudio2 で再生中のエフェクト切替・ループ境界・アプリ終了時にハング、クラッシュ、音残り、リークが起きない。

---

### Task 1: DirectSound8 を XAudio2 に置き換える

**Files:**
- Modify: `palladium.h`（`dsound.h` → `xaudio2.h`、音声グローバル、lib 指定）
- Modify: `sound.h`（`WaveBuffer` のメンバ）
- Modify: `sound.cpp`（初期化・再生・ストリーミング・破棄）
- Modify: `tests/build_tests.bat`（`dsound.lib` / `dxguid.lib` → `xaudio2.lib`）

**Interfaces:**
- Consumes: `g_ffxiDir`, `WaveBuffer::ReadData` / `InitPlayback` / `decodeADPCM`（既存）
- Produces:
  - `extern IXAudio2* g_pXAudio2;` `extern IXAudio2MasteringVoice* g_pMasterVoice;` `extern BOOL g_bDSOK;`
  - `BOOL InitSoundDS(HWND hwnd);` `void CleanUpDS(void);`（シグネチャ・名前は現行維持）
  - `WaveBuffer::Play()` → `m_pVoice->Start(0, 0)`、`WaveBuffer::Stop()` → `m_pVoice->Stop(0, 0)`

- [ ] **Step 1: `palladium.h` の音声ヘッダ・グローバル・lib を更新する**

  - `#include <dsound.h>` を `#include <xaudio2.h>` に変更
  - `#pragma comment(lib, "dsound.lib")` / `dxguid.lib` を削除し `xaudio2.lib` と `ole32.lib`（XAudio2 の COM 初期化用）を追加
  - `LPDIRECTSOUND8 g_pDSD` / `LPDIRECTSOUNDBUFFER g_pDSP` の extern を
    `IXAudio2* g_pXAudio2;` / `IXAudio2MasteringVoice* g_pMasterVoice;` に変更（`g_bDSOK` は維持）

- [ ] **Step 2: `sound.h` / `sound.cpp` を XAudio2 化する**

  - `InitSoundDS`: `XAudio2Create(&g_pXAudio2, 0, XAUDIO2_DEFAULT_PROCESSOR)` →
    `g_pXAudio2->CreateMasteringVoice(&g_pMasterVoice)`、成功で `g_bDSOK = TRUE`、失敗で `FALSE`
  - `CleanUpDS`: `g_pMasterVoice->DestroyVoice()` → `g_pXAudio2->Release()`（NULL ガード）
  - `WaveBuffer` に `IXAudio2SourceVoice* m_pVoice` と送信中チャンク用の CPU PCM バッファ管理を追加し、
    `IDirectSoundBuffer* m_pDSB` / `IDirectSoundNotify* m_lpDSN` を削除
  - `IXAudio2VoiceCallback` 実装（`WaveBuffer` が継承、またはメンバの専用オブジェクト）を追加。
    `OnBufferEnd` で `SetEvent(m_hEvent)` のみ行い、他のコールバックは空実装
  - `WaveBuffer::Init`: `CreateSourceVoice(&m_pVoice, &m_wavefmt, 0, XAUDIO2_DEFAULT_FREQ_RATIO, cb)`。
    `CreateEventA(NULL, TRUE, FALSE, NULL)`。`FirstFill()` で最初のチャンク
    （`m_buffersize / 2` バイト、`SysMemPitch` なしの PCM）を `SubmitSourceBuffer`
  - `FirstFill` / `ThreadProc` の ADPCM デコード・PCM コピー・ゼロ埋め・`idle` 判定・`Stop()` 条件は
    現行ロジックを維持し、書き込み先だけを CPU チャンクバッファ＋`SubmitSourceBuffer`
    （`XAUDIO2_BUFFER`、`LoopCount = 0`）に変更する。チャンクバッファは `OnBufferEnd` 後に再利用する
  - `CrearImg`: `m_abort = 1` → `SetEvent` → スレッド待機（5 秒、タイムアウト時のみ `TerminateThread`）→
    `m_pVoice->Stop(0, 0)` → `FlushSourceBuffers()` → `DestroyVoice()` → チャンクバッファ解放 →
    イベント・スレッドハンドルクローズ
  - XAudio2 のネイティブループ（`LoopBegin` / `LoopLength` / `LoopCount`）は使わず、現行どおり
    `ReadData()` で巻き戻す。パン／音量は現行未使用のため設定しない
  - `tests/build_tests.bat` のリンクライブラリから `dsound.lib` / `dxguid.lib` を外し `xaudio2.lib` / `ole32.lib` を追加

- [ ] **Step 3: ビルドと既存テストを確認する**

Run: `cmd /c tests\build_tests.bat`
Expected: `Build OK: engine_tests.exe` に続き全テスト `PASS`、最後に `ALL PASS`

Run: `cmd /c build.bat`
Expected: `Build OK: palladium.exe`

- [ ] **Step 4: 手動スモーク確認（可能なら音の出る環境で）**

`palladium.exe` を起動しサウンド付きエフェクトを選択、再生・ループ・切替・終了でハングやクラッシュがないこと。
音の有無は FFXI データ環境依存のため、データが無い環境では起動・終了のみ確認する。

- [ ] **Step 5: Commit**

```bash
git add palladium.h sound.h sound.cpp tests/build_tests.bat
git commit -m "feat: replace DirectSound8 with XAudio2"
```

---

### Task 2: D3DX 数学を DirectXMath 互換ヘッダへ移行する

**Files:**
- Create: `dx11_math.h`
- Modify: `palladium.h`（`d3dx9.h` 削除、`dx11_math.h` 追加、`d3dx9.lib` 削除、`g_pFont` 削除）
- Modify: `palladium_main.cpp`（D3DXFont 生成削除）
- Modify: `d3d_gfx.cpp`（`ID3DXFont` / HUD テキスト呼び出し削除、D3DX 数学を新ヘッダへ）
- Modify: `tests/engine_tests.cpp`（数学互換テスト追加）
- Modify: `Palladium.vcxproj` / `build.bat` / `tests/build_tests.bat`（`d3dx9.lib` 削除、`dx11_math.h` 追加）

**Interfaces:**
- Consumes: 既存の `D3DXMATRIX` / `D3DXVECTOR3` / `D3DXMatrix*` / `D3DXVec3*` 呼び出し
- Produces: `dx11_math.h` に ModelTest `include/ewhm/DxMath.h` 同等の型・関数に加え
  - `D3DXMatrixLookAtRH(D3DXMATRIX*, const D3DXVECTOR3*, const D3DXVECTOR3*, const D3DXVECTOR3*)`
  - `D3DXMatrixPerspectiveFovRH(D3DXMATRIX*, float fovY, float aspect, float zn, float zf)`
  - `D3DXMatrixRotationYawPitchRoll(D3DXMATRIX*, float yaw, float pitch, float roll)`
  - `#ifndef _D3D9_H_ typedef D3DXMATRIX D3DMATRIX; #endif`（途中状態で `<d3d9.h>` と共存するため。
    Task 4 で `<d3d9.h>` を外した後に有効になる）

- [ ] **Step 1: 失敗するテストを追加する**

`tests/engine_tests.cpp` に `TestDxMathCompat()` を追加し `main()` に
`RunTest("test_dx_math_compat", TestDxMathCompat);` を登録する:

```cpp
static bool TestDxMathCompat()
{
    D3DXMATRIX ypr, expected, tmp;
    D3DXMatrixRotationYawPitchRoll(&ypr, 0.7f, 0.3f, -0.4f);
    // D3DXMatrixRotationYawPitchRoll = Rz(roll) * Rx(pitch) * Ry(yaw)（行ベクトル規約）
    D3DXMatrixRotationZ(&expected, -0.4f);
    D3DXMatrixRotationX(&tmp, 0.3f);
    D3DXMatrixMultiply(&expected, &expected, &tmp);
    D3DXMatrixRotationY(&tmp, 0.7f);
    D3DXMatrixMultiply(&expected, &expected, &tmp);
    for (int i = 0; i < 16; i++)
        if (!Approx(((float*)&ypr)[i], ((float*)&expected)[i])) return false;

    D3DXMATRIX proj;
    D3DXVECTOR3 eye(3.752995f, -1.49013f, 0.678575f);
    D3DXMatrixPerspectiveFovRH(&proj, 1.0f, 800.0f / 600.0f, 0.125f, 64.0f);
    if (!Approx(proj._11, 1.0f / tanf(0.5f) * (600.0f / 800.0f))) return false; // cot(fov/2)/aspect
    if (!Approx(proj._22, 1.0f / tanf(0.5f))) return false;
    if (!Approx(proj._33, 64.0f / (0.125f - 64.0f))) return false;
    if (!Approx(proj._34, -1.0f)) return false;
    if (!Approx(proj._43, 0.125f * 64.0f / (0.125f - 64.0f))) return false;
    if (!Approx(proj._44, 0.0f)) return false;
    return true;
}
```

- [ ] **Step 2: ビルドして失敗を確認する**

Run: `cmd /c tests\build_tests.bat`
Expected: コンパイルエラー（`D3DXMatrixRotationYawPitchRoll` 等の未定義、または旧 D3DX では通るが
`dx11_math.h` が存在しない）

- [ ] **Step 3: `dx11_math.h` を作成し、数学の include を切り替える**

- ModelTest の `D:\projects\ModelTest\include\ewhm\DxMath.h` の内容を移植し、上記 3 関数と
  `D3D_OK` 定義（未定義時）・`D3DMATRIX` エイリアス（`_D3D9_H_` 未定義時のみ）を追加する
- `palladium.h`: `#include <d3dx9.h>` を `#include "dx11_math.h"` に変更。
  `<d3d9.h>` は Task 4 まで残す（include 順は `<d3d9.h>` → `"dx11_math.h"`）
- `palladium.h` の `#pragma comment(lib, "d3dx9.lib")` を削除
- `palladium.h` から `ID3DXFont* g_pFont;` を削除、`D3DXCreateFontIndirectA` 呼び出しと
  `D3DXFONT_DESCA` を含む `palladium_main.cpp` のフォント生成ブロックを削除
- `d3d_gfx.cpp`: `ID3DXFont* g_pFont` 定義、`g_pFont->DrawTextA(...)` 呼び出し、
  `g_pFont->Release()`（`palladium_main.cpp` の終了処理）を削除（HUD テキストは Task 5 で復活）
- `Palladium.vcxproj` / `build.bat` / `tests/build_tests.bat` から `d3dx9.lib` を外し、
  `Palladium.vcxproj` の ClInclude に `dx11_math.h` を追加

- [ ] **Step 4: テストとビルドを確認する**

Run: `cmd /c tests\build_tests.bat`
Expected: コンパイル成功、`ALL PASS`（新規 `test_dx_math_compat` を含む）

Run: `cmd /c build.bat`
Expected: `Build OK: palladium.exe`

- [ ] **Step 5: Commit**

```bash
git add dx11_math.h palladium.h palladium_main.cpp d3d_gfx.cpp tests/engine_tests.cpp tests/build_tests.bat build.bat Palladium.vcxproj
git commit -m "refactor: replace D3DX9 math with DirectXMath compatibility header"
```

---

### Task 3: `EffectRenderer`（デバイス注入型 DX11 レンダラ）を追加する

**Files:**
- Create: `effect_renderer.h`, `effect_renderer.cpp`
- Modify: `palladium.h`（`<d3d11.h>` 追加、`GfxTexture`, `GfxVertexLayout`, レンダラ自由関数・globals の宣言、`g_pEffectRenderer`）
- Modify: `tests/engine_tests.cpp`（null レンダラ契約テスト追加）
- Modify: `Palladium.vcxproj` / `build.bat` / `tests/build_tests.bat`（`effect_renderer.cpp` を追加）
- Modify: `tests/build_tests.bat` のリンクに `d3d11.lib dxgi.lib d3dcompiler.lib` を追加

**Interfaces:**
- Consumes: `dx11_math.h`, `D3DXMATRIX`
- Produces（`palladium.h` に宣言、`effect_renderer.cpp` に実装）:
  - `typedef ID3D11ShaderResourceView GfxTexture;`
  - `enum GfxVertexLayout { GFX_LAYOUT_TEXVERTEX = 0, GFX_LAYOUT_SIMPLE = 1, GFX_LAYOUT_COLOR = 2 };`
  - `extern class EffectRenderer* g_pEffectRenderer;`
  - `bool GfxIsReady();`
  - `void GfxSetViewProj(const D3DXMATRIX* view, const D3DXMATRIX* proj);`
  - `bool GetEffectViewMatrix(D3DXMATRIX* outView);`（`d3d_gfx.cpp` の実装を削除し、このタスクで置換）
  - `bool BuildAltanaCamera(D3DXMATRIX* outView, D3DXMATRIX* outProj);`（`d3d_gfx.cpp` から移す）
  - `void GetDefaultCameraForward(float out[3]);`（`d3d_gfx.cpp` から移す）
  - `void GfxBeginGroup();`
  - `void GfxSetGroupStates(DWORD groupFlags, DWORD blendFlags, bool overridePass);`
  - `void GfxEndGroup();`
  - `bool GfxDrawPrimitives(GfxVertexLayout layout, GfxTexture* texture, const void* vertices, UINT vertexCount, UINT stride, D3D11_PRIMITIVE_TOPOLOGY topology);`
  - `GfxTexture* CreateTextureFromDat(LPSTR dat);`
  - `GfxTexture* FindCachedTexture(const void* id16);`（Task 4 で旧 `FindCachedTexture` を置換）
  - `BOOL RegisterTextureChunk(BYTE* payload);`（Task 4 で旧実装を置換）
  - `class EffectRenderer { public: bool Initialize(ID3D11Device*, ID3D11DeviceContext*); void Shutdown(); bool IsInitialized() const; void SetViewProj(const D3DXMATRIX& view, const D3DXMATRIX& proj); const D3DXMATRIX& GetView() const; ... };`
    （シェーダ・ステート・VB・スナップショットの内部詳細は `effect_renderer.h` の private に置く）

実装仕様:

- 埋め込み HLSL 2 本（VS/PS）を `D3DCompile` でコンパイル。PS は `saturate(tex * color * 4.0)`、
  サンプラはリニア／ラップ
- 入力レイアウト 3 種: `D3DTEXVERTEX`（stride 36, pos@0, color@24 B8G8R8A8_UNORM, uv@28）、
  `SimpleVertex`（stride 24, pos@0, color@12, uv@16）、`RingVertex`（stride 16, pos@0, color@12）
- 1×1 白 SRV を `Initialize` で生成し、`texture == NULL` の描画でバインドする
- 動的 VB はレイアウトごとに再利用し、`Map(WRITE_DISCARD)` で転送して `Draw` する
- ステートオブジェクト: ブレンド 5 種（無効、SRCALPHA/INVSRCALPHA/ADD、SRCALPHA/ONE/ADD、
  SRCALPHA/INVSRCALPHA/REV_SUBTRACT、SRCALPHA/ONE/REV_SUBTRACT）、深度 4 種
  （ZENABLE × ZWRITEENABLE、`D3D11_COMPARISON_LESS_EQUAL`）、ラスタ 1 種（CULL_NONE）、サンプラ 1 種。
  `GfxSetGroupStates`: `overridePass == false` のとき
  `blend op = (blendFlags & 2) ? REV_SUBTRACT : ADD`、`dest = (blendFlags & 4) ? INVSRCALPHA : ONE`、
  `ZENABLE = (groupFlags & 0xf) != 0xD`、`ZWRITE = (groupFlags & 0x1000) != 0`。
  `overridePass == true` のときはブレンド ADD / SRCALPHA / ONE、Z 無効・Z 書き込み無効
- `GfxBeginGroup` / `GfxEndGroup`: 以下のバインドを `Get*` で保存し、`GfxEndGroup` で復元する:
  ブレンドステート＋ブレンドファクタ＋サンプルマスク、深度ステンシルステート＋ステンシル参照値、
  ラスタライザステート、ビューポート、IA 入力レイアウト／トポロジ／頂点バッファ、
  VS/PS シェーダ、VS/PS 定数バッファ（b0）、PS シェーダリソース（t0）、PS サンプラ（s0）
- VS の定数バッファ b0 は `row_major float4x4 matView; row_major float4x4 matProj;` で、
  `SV_POSITION = mul(mul(float4(pos,1), matView), matProj)`
- 頂点シェーダ入力: POSITION（R32G32B32_FLOAT）、COLOR（B8G8R8A8_UNORM）、TEXCOORD（R32G32_FLOAT）。
  `layout_color` は TEXCOORD なし（uv は 0 として扱う）
- 描画前状態: ラスタは CullMode NONE / SOLID / DepthClipEnable TRUE / Multisample FALSE /
  Scissor FALSE。サンプラは MIN_MAG_MIP_LINEAR / Address WARP
- `SetViewProj`: 保持 View/Proj を更新し CB b0 に書き込む。初期値は両方 identity
- `GetEffectViewMatrix`: `g_pEffectRenderer && g_pEffectRenderer->IsInitialized()` なら保持 View、
  それ以外は `BuildAltanaCamera` の View を返す
- `BuildAltanaCamera`: 現行の定数（eye / fwd / up / fov 1.0 / aspect 800/600 / near 0.125 / far 64）を
  `D3DXMatrixLookAtRH` / `D3DXMatrixPerspectiveFovRH` で生成する（`d3d_gfx.cpp` から移す）
- `CreateTextureFromDat`: `g_pEffectRenderer` が初期化済みなら DAT オフセット（`xx=+4`, `yy=+8`,
  `DXT3/DXT1` 判定 `+0x28`）を現行どおり解釈し、`BC2_UNORM` / `BC1_UNORM` /
  パレットは `B8G8R8A8_UNORM`（`(yy - jy - 1) * xx + jx` の上下反転を維持）で
  IMMUTABLE テクスチャ＋SRV を返す。未初期化なら `NULL`
- テクスチャキャッシュ `TexCacheEntry::pTex` は Task 4 まで `IDirect3DTexture9*` のまま。
  Task 3 では既存の `d3d_gfx.cpp` の `CreatTex` / `FindCachedTexture` / `RegisterTextureChunk` は
  そのまま残し、新レンダラ用に `CreateTextureFromDat` を別名で追加する。Task 4 で型変更とともに対象を
  置き換える

- [ ] **Step 1: 失敗するテストを追加する**

```cpp
static bool TestGfxNullRendererContracts()
{
    if (GfxIsReady()) return false;
    D3DXMATRIX view, expected, dummy;
    if (!GetEffectViewMatrix(&view)) return false;
    BuildAltanaCamera(&expected, &dummy);
    for (int i = 0; i < 16; i++)
        if (!Approx(((float*)&view)[i], ((float*)&expected)[i])) return false;
    BYTE vtx[16] = {};
    if (GfxDrawPrimitives(GFX_LAYOUT_TEXVERTEX, NULL, vtx, 3, 36,
                          D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST)) return false;
    if (CreateTextureFromDat(NULL) != NULL) return false;
    GfxSetViewProj(&expected, &dummy); // must not crash with NULL renderer
    GfxBeginGroup(); GfxEndGroup();    // must not crash with NULL renderer
    return true;
}
```

`main()` に `RunTest("test_gfx_null_renderer_contracts", TestGfxNullRendererContracts);` を登録する。

- [ ] **Step 2: コンパイル失敗を確認する**

Run: `cmd /c tests\build_tests.bat`
Expected: `EffectRenderer` / `GfxDrawPrimitives` / `CreateTextureFromDat` 未定義で失敗

- [ ] **Step 3: `effect_renderer.h` / `effect_renderer.cpp` を実装する**

上記 Interfaces と実装仕様どおりに作成する。既存の `d3d_gfx.cpp` の
`BuildAltanaCamera` / `GetDefaultCameraForward` / `GetEffectViewMatrix` は削除し、
`palladium.h` の宣言どおり `effect_renderer.cpp` の実装を使う。このタスク時点では旧 DX9 描画経路が
残るため、`tests/build_tests.bat` と `Palladium.vcxproj` / `build.bat` には
`d3d_gfx.cpp` と `effect_renderer.cpp` の両方を入れる（重複定義に注意）。

- [ ] **Step 4: ビルドとテストを確認する**

Run: `cmd /c tests\build_tests.bat`
Expected: `ALL PASS`
Run: `cmd /c build.bat`
Expected: `Build OK: palladium.exe`

- [ ] **Step 5: Commit**

```bash
git add effect_renderer.h effect_renderer.cpp palladium.h tests/engine_tests.cpp tests/build_tests.bat build.bat Palladium.vcxproj
git commit -m "feat: add device-injected DX11 effect renderer"
```

---

### Task 4: アプリを DX11 ホスト・レンダラへ切り替え、DX9 依存を削除する

**Files:**
- Create: `dx11_gfx.h`, `dx11_gfx.cpp`（`d3d_gfx.cpp` の置換）
- Delete: `d3d_gfx.cpp`
- Modify: `palladium.h`（`d3d9.h` 削除、DX11 ヘッダ・globals・プロトタイプ）
- Modify: `effect_elements.h` / `effect_elements.cpp`（`GfxTexture*`、`GfxDrawPrimitives`、`m_pVB` 削除）
- Modify: `effect_data.cpp`（`overrideTex` 型）
- Modify: `effect_runtime.cpp`（`DrawEffectGroup` のステート、`overrideTex` 型、`GetEffectViewMatrix` の新実装を使用）
- Modify: `palladium_main.cpp`（`g_pSwapChain`/`g_pRTV`/`g_pDSV` などの後始末、`RenderFrame` 呼び出しは維持）
- Modify: `Palladium.vcxproj` / `build.bat` / `tests/build_tests.bat`（`dx11_gfx.cpp` 追加・`d3d_gfx.cpp` 削除、DXSDK 参照削除、lib 更新）
- Modify: `tests/engine_tests.cpp`（`test_gfx_null_renderer_contracts` 登録）

**Interfaces:**
- Consumes: Task 3 の `EffectRenderer` / 自由関数、Task 2 の `dx11_math.h`
- Produces:
  - `dx11_gfx.h`: `BOOL InitD3D(HWND hwnd);` `void CleanUpD3D(void);` `void RenderFrame(void);`
  - グローバル（`palladium.h`）: `ID3D11Device* g_pDevice; ID3D11DeviceContext* g_pContext; IDXGISwapChain* g_pSwapChain; ID3D11RenderTargetView* g_pRTV; ID3D11DepthStencilView* g_pDSV;`
  - `effect_elements.h` の `DrawWithParams(..., GfxTexture* overrideTex, ...)`
  - `palladium.h` の `EffectGroup::overrideTex` / `TexCacheEntry::pTex` は `GfxTexture*`
  - `CreatTex` / `FindCachedTexture` / `RegisterTextureChunk` は Task 3 の実装
    （`CreateTextureFromDat` 相当）に置き換える（戻り値 `GfxTexture*`）

- [ ] **Step 1: `dx11_gfx.h` / `dx11_gfx.cpp` を作成し `d3d_gfx.cpp` を削除する**

- `InitD3D`:
  - `GetClientRect(hwnd, &rc)` でバックバッファ幅・高さを取得（`CreateWindowExA(..., 800, 600, ...)` の
    クライアント領域サイズを使う）
  - `D3D11CreateDeviceAndSwapChain`（HARDWARE → 失敗時 WARP、Feature Level 11_0/10_1/10_0、
    `DXGI_FORMAT_R8G8B8A8_UNORM`、`DXGI_SWAP_EFFECT_DISCARD`、BufferCount 1、SampleDesc 1、
    Windowed、`DXGI_FORMAT_D24_UNORM_S8_UINT` 深度）
  - RTV/DSV 生成、ビューポート設定、`g_pEffectRenderer` に `EffectRenderer` インスタンスを生成して
    `Initialize(g_pDevice, g_pContext)` を呼ぶ（失敗時はメッセージボックス
    `"Direct3D11の初期化に失敗・・(- -)"` を表示して `FALSE`）
  - 成功で `g_bSetupOK = TRUE`
- `CleanUpD3D`: `g_pEffectRenderer->Shutdown()` → 各ビュー・スワップチェーン・コンテキスト・デバイス解放
- `RenderFrame`:
  - `g_bD3DReady` が FALSE なら return
  - 未選択時: クリア色 `(0,0,0,1)`、深度 1.0、`Present(0,0,0,0)`（Task 5 でメッセージ描画を追加）
  - 選択時: `BuildAltanaCamera` → `GfxSetViewProj`、クリア色
    `(0x2a/255, 0x17/255, 0x2d/255, 1)`、深度 1.0、`DrawEffectFrame(g_pEffect)`、
    `Present(0,0,0,0)`（Task 5 で `g_debugLog` 描画を追加）
- `Palladium.vcxproj` / `build.bat` / `tests/build_tests.bat`:
  - `d3d_gfx.cpp` → `effect_renderer.cpp` + `dx11_gfx.cpp`（テストは `effect_renderer.cpp` のみ）
  - DXSDK_DIR プロパティ・include/lib ディレクトリ・チェックを削除
  - リンクを `d3d11.lib dxgi.lib d3dcompiler.lib xaudio2.lib ole32.lib winmm.lib user32.lib gdi32.lib advapi32.lib`

- [ ] **Step 2: エフェクトコードを新 API へ変換する**

- `palladium.h`: `#include <d3d9.h>` 削除、`<d3d11.h>` / `<dxgi.h>` / `<d3dcompiler.h>` 追加。
  `LPDIRECT3D9` / `LPDIRECT3DDEVICE9` / `D3DCAPS9` / `g_d3dCaps` 関連を削除。旧 D3D9 プロトタイプ
  （`IDirect3DTexture9* CreatTex` 等）を `GfxTexture*` に変更し、`d3d_gfx.cpp` にあった
  `BuildAltanaCamera` / `GetEffectViewMatrix` / `GetDefaultCameraForward` の実装は
  `effect_renderer.cpp` のものを使う
- `effect_elements.h` / `.cpp`: `IDirect3DTexture9*` → `GfxTexture*`。
  `EffectElementA::m_pVB` と `Setup` 内の `CreateVertexBuffer` ブロックを削除。`g_pD3DDevice` チェックは
  `GfxIsReady()` に置換。描画は `GfxDrawPrimitives` に置換:
  - ElementA `m_numTex` ループ: `GFX_LAYOUT_TEXVERTEX`, `temp + v*3`, `cnt*3`, `36`, `TRIANGLELIST`
  - ElementA `m_numGroups`: 同レイアウト、`texture = overrideTex`（NULL のとき白 SRV はレンダラ側）
  - ElementB: `GFX_LAYOUT_SIMPLE`, `raw`, `count*6`, `24`, `TRIANGLELIST`
  - ElementC: `GFX_LAYOUT_SIMPLE`, `buf`, `m_triCount*3`, `24`, `TRIANGLELIST`
  - Ring: `GFX_LAYOUT_COLOR`, `verts`, `n`, `16`, `TRIANGLESTRIP`
- `effect_data.cpp`: `overrideTex` / `pTex` 周辺の型を `GfxTexture*` に合わせる
- `effect_runtime.cpp`:
  - `DrawGroupParticles(..., GfxTexture* overrideTex, ...)`
  - `DrawEffectGroup`: `IDirect3DStateBlock9` 関連を削除し、`GfxBeginGroup()` →
    `GfxSetGroupStates(gf, blend, false)` → pass 1 描画 → override 条件なら
    `GfxSetGroupStates(gf, blend, true)` → pass 2 描画 → `GfxEndGroup()` に変更
  - `ResetEffectRenderStates` と D3D9 ステート設定を削除
- `palladium_main.cpp`: `g_pFont` 後始末は削除済み。テクスチャ解放箇所は現行どおり
  `LoadEffect` のキャッシュクリアループと WinMain 終了時の `g_texCache` ループの 2 箇所のみ
  （`FreeEffect` / `FreeGroupData` には解放処理はない）。どちらも SRV の `Release()` で解放される。
  終了順序（エフェクト解放 → テクスチャ解放 → `CleanUpD3D` → `CleanUpDS`）を維持する
- `tests/engine_tests.cpp`: Task 3 で追加済みの `test_gfx_null_renderer_contracts` が新実装で通ることを確認する

- [ ] **Step 3: ビルドと既存テストを確認する**

Run: `cmd /c tests\build_tests.bat`
Expected: `Build OK: engine_tests.exe`、`ALL PASS`（`test_gfx_null_renderer_contracts` を含む）

Run: `cmd /c build.bat`
Expected: `Build OK: palladium.exe`

- [ ] **Step 4: 依存 DLL を確認する**

Run: `dumpbin /dependents palladium.exe`
Expected: `d3d9.dll` / `d3dx9_*.dll` / `dsound.dll` が一覧にないこと
（`d3d11.dll` / `dxgi.dll` / `d3dcompiler_*.dll` / `xaudio2_*.dll` は可）

- [ ] **Step 5: 手動スモーク確認**

FFXI データ環境で `palladium.exe` を起動し、エフェクト一覧から代表エフェクトを選択して表示されること、
`k` / `m` / Space、パネル操作が動作することを確認する（HUD テキストは Task 5 で復活）。

- [ ] **Step 6: Commit**

```bash
git add dx11_gfx.h dx11_gfx.cpp palladium.h effect_elements.h effect_elements.cpp effect_data.cpp effect_runtime.cpp palladium_main.cpp tests/engine_tests.cpp tests/build_tests.bat build.bat Palladium.vcxproj
git rm d3d_gfx.cpp
git commit -m "feat: switch Palladium rendering to Direct3D 11"
```

---

### Task 5: HUD テキスト描画を GDI ベースで復活させる

**Files:**
- Modify: `dx11_gfx.cpp` / `dx11_gfx.h`（テキスト描画の初期化・描画関数・終了処理）
- Modify: `d3d_gfx.cpp` 由来の `RenderFrame`（`dx11_gfx.cpp` 内）を更新

**Interfaces:**
- Consumes: ホストの `g_pDevice` / `g_pContext` / バックバッファサイズ
- Produces:
  - `bool HudInit(void);` `void HudShutdown(void);`
  - `void HudDrawTextA(const char* text, const RECT* rect, UINT flags, DWORD color);`
  - `RenderFrame` から呼ぶ:
    - 未選択: `HudDrawTextA("この番号のエフェクトはありません。", &rc, DT_CENTER, 0xFFFFFFFF)`（`rc.top += (rc.bottom - rc.top) / 3` 維持）
    - 選択時: `HudDrawTextA(g_debugLog, &hud, 0, 0xFFFFFF00)`（`hud = {0,0,320,480}`）

実装仕様:
- `HFONT`: Arial, `lfHeight = -12`, `DEFAULT_CHARSET`, `OUT_DEFAULT_PRECIS`, `DEFAULT_QUALITY`, `PitchAndFamily = 0x30`
- `GetClientRect` を描画時に使う現行と同じ矩形・フラグ・色を使用
- 文字列を 32bit DIB に GDI `DrawTextA` で描画し、動的テクスチャへ転送、正射影クアッドで描画
- テキスト用 VS/PS（スクリーン座標→NDC、`texture * color`、`MODULATE4X` なし、リニア、`SRCALPHA`/`INVSRCALPHA`/`ADD`、深度なし）
- 描画前後でレンダラ／ホストのステートを保存・復元する
- 日本語が Arial で表示されない場合は、目視確認後にフェイス名を静的に `"MS Gothic"` へ変更する
  （実行時自動判定は作らない）

- [ ] **Step 1: テキスト描画を実装し `RenderFrame` に組み込む**

`HudInit` を `InitD3D` 成功後に呼び、`HudShutdown` を `CleanUpD3D` で呼ぶ。
`RenderFrame` に上記 2 箇所の `HudDrawTextA` 呼び出しを追加する。

- [ ] **Step 2: ビルドと既存テストを確認する**

Run: `cmd /c tests\build_tests.bat`
Expected: `ALL PASS`

Run: `cmd /c build.bat`
Expected: `Build OK: palladium.exe`

- [ ] **Step 3: 手動確認（HUD テキスト）**

`palladium.exe` を起動し:
- 通常エフェクト表示時に黄色の `g_debugLog` が左上 `{0,0,320,480}` に読める形で表示されること
- 一覧が空/未選択時に白の `"この番号のエフェクトはありません。"` が中央揃えで表示されること
- 文字が化けないこと（化ける場合は Arial → MS Gothic に変更して再確認）

- [ ] **Step 4: Commit**

```bash
git add dx11_gfx.h dx11_gfx.cpp
git commit -m "feat: restore HUD text rendering on Direct3D 11"
```

---

### Task 6: 最終検証（DX9/DXSDK 非依存・回帰確認）

**Files:**
- No code changes（検証のみ。問題が見つかった場合は該当タスクへ戻って修正する）

**Interfaces:**
- Consumes: Task 1〜5 の成果物、変更前 DX9 版（コミット `7cde70d`）

- [ ] **Step 1: DXSDK 非依存ビルドとテストを確認する**

Run: `cmd /c build.bat`
Expected: `Build OK: palladium.exe`
Run: `cmd /c tests\build_tests.bat`
Expected: `ALL PASS`

- [ ] **Step 2: 依存関係とソース残存を確認する**

Run: `dumpbin /dependents palladium.exe`
Expected: `d3d9.dll` / `d3dx9_*.dll` / `dsound.dll` なし

Run: `grep -rn "d3d9\|d3dx9\|dsound\|Direct3DCreate9\|IDirect3D" --include=*.cpp --include=*.h --include=*.bat --include=*.vcxproj .`
Expected: コメント以外の該当なし（アプリ本体・ビルドスクリプト）

- [ ] **Step 3: 描画の回帰確認（代表エフェクト）**

FFXI データ環境で DX9 版（コミット `7cde70d` からビルドした exe）と新 DX11 版を同じウィンドウサイズで起動し、
以下をスクリーンショット比較する:
- 通常パーティクル（ElementA、複数テクスチャグループ、DXT1/DXT3/パレット）
- ElementB（LOD）／ElementC
- Ring エレメント（トライアングルストリップ、テクスチャなし）
- 2 パス override（type 0x55、`groupFlags & 0x01000000`）
- ブレンド（`blendFlags & 2` / `& 4`）、Z 有効/無効・書き込みの組み合わせ
- クリア色、HUD テキスト（黄色／白メッセージ）
期待: ラスタライズ・フィルタの LSB 差を除き、形状・位置・色・UV・透過が一致。

- [ ] **Step 4: サウンドと操作の回帰確認**

- サウンド付きエフェクト再生、ループ、エフェクト切替、再生中の終了でハング／クラッシュ／音残りがない
- パネルのカテゴリ・リスト・schedule コンボ、`k` / `m` / Space、メニュー、パネル切替が動作する

- [ ] **Step 5: 検証結果を記録する**

問題なければ追加コミットは不要（テストやドキュメント修正があればコミットする）。
