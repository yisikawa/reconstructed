# Palladium 汎用チャンネルエフェクトエンジン Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Palladium の固定マッピング型パーティクル処理を、AltanaView と同等のレコード／チャンネル解釈（list1〜list4・タイムライン op・子グループ・2パス描画）へ置き換える。

**Architecture:** `EffectGroup` が type 5 チャンクの所有コピー（`payloadCopy`）を持ち、list2/list4 の参照解決をロード時に済ませる。パーティクルは `particleStride = 0x108 + extraBytes` の連続バッファ 1 本で管理し、`SpawnParticle`（list2）／`ParticleFrameUpdate`（list3）／`GroupUpdate`／`DrawEffectGroup` に分けて実行する。レコードヘルパ・キーフレーム補間・色変換・タイムライン走査など D3D 非依存の計算は `effect_channel.cpp` に集め、コンソール単体テストで検証する。

**Tech Stack:** C++ (MSVC 2022 / Win32 x86), Direct3D 9, DirectSound 8, PowerShell 統合検証スクリプト, REA MCP（AltanaView 逆解析）

**Spec:** `docs/superpowers/specs/2026-12-24-palladium-channel-engine-design.md`

## Global Constraints

- MSVC 2022 / Win32 x86 / Direct3D 9 / DirectSound 8。`build.bat` と `Palladium.vcxproj` の構成を維持し、新規 `.cpp` は両方に追加する。
- 描画ループは 33ms 周期で `UpdateEffectFrame` を 2 回呼ぶ現行方式を維持する（1 回の `dt` は `1.0f/60.0f` 秒）。
- パーティクルは最大 1024/グループ（`MAX_GROUP_PARTICLES`）。子グループは親あたり `MAX_EFFECT_CHILDREN` (256)、再帰の深さは 8 段。
- 読み込んだ DAT バッファを書き換えない。レコードは `payloadCopy` の所有コピー上で編集する。
- 乱数は既存の `rand()` / `Rand01()` を使う（乱数消費順の一致は非目標）。
- 外部ライブラリ・デバッグ専用依存を追加しない。既存の UI・パネル・スケジュール・サウンド・テクスチャキャッシュ・`effect_renew.txt` 読み込みは変更しない。
- `tools/verify_window.ps1` / `tools/verify_panel.ps1` が通ること。
- AltanaView の挙動確認が必要な箇所は `D:\tool\AltanaView-unpacked\AltanaView.exe` を REA MCP（`mcp__rea__open_binary`）で開いて解析する。関数アドレスは設計書 §5.1・§8 のものを使う。
- コミットは実行フロー（subagent-driven-development / executing-plans）のタスク単位でのみ行う。
- 単体テスト: `cmd.exe /c tests\build_tests.bat` → `Build OK: engine_tests.exe` と `ALL PASS`。
- アプリビルド: `cmd.exe /c .\build.bat` → `Build OK: palladium.exe`。

## Review Focus

- 欠損 ID・長さ 0・範囲外オフセットを含む DAT でも、ロード／走査が無限ループ・クラッシュせず 1 回ログで継続する（Task 3 の不正レコードテスト）。
- 子グループが上限（256 件）・深さ 8 段を超えても生成をスキップしてログのみ、解放漏れや二重解放がない（Task 6 の上限テスト）。
- パーティクルが上限 1024 を超える／寿命切れで消えるときに、連続バッファの詰め直しが壊れない（Task 4・5・6 のバッファテスト）。
- 共有 DAT 由来エレメントの `EffectElementC::Draw` 境界チェックが現在 DAT の範囲と取り違えない（Task 2 の `SetSourceFile` テスト）。
- 2パス描画・ブレンド・カリング・Z ステートがグループ間で漏れない。`0x55` テクスチャ未解決でもクラッシュしない（Task 7 の描画ステート確認、Task 9 の検証）。

---

### Task 1: 単体テスト基盤と純粋ヘルパ

**Files:**
- Create: `effect_channel.h`, `effect_channel.cpp`
- Create: `tests/engine_tests.cpp`, `tests/build_tests.bat`
- Modify: `palladium.h`（`ChanWord`・パーティクル配置定数・レコードヘルパ）
- Modify: `build.bat`, `Palladium.vcxproj`（`effect_channel.cpp` を追加）

**Interfaces:**
- Consumes: 設計書 §5.2（レコード形式）、§5.3（パーティクル DWORD 配置）、§5.6（`EvalKeyframe`）、§5.8（色乗算）
- Produces:
  - `palladium.h`:
    ```cpp
    union ChanWord { DWORD u; float f; const void* p; };
    #define PARTICLE_BASE_BYTES 0x108
    #define P_DW_MATRIX 0x10
    #define P_DW_POS    0x20
    #define P_DW_ROT    0x23
    #define P_DW_SCALE  0x26
    #define P_DW_COLOR  0x29
    #define P_DW_UV     0x2D
    #define P_DW_TEXCOLOR 0x33
    #define P_DW_TEXPARAM 0x37
    #define P_DW_AGE    0x3B
    #define P_DW_RATIO  0x3C
    #define P_DW_GROUP  0x40
    #define P_DW_GROUPID 0x41
    inline int RecType(const BYTE* rec) { return rec[0]; }
    inline int RecLen(const BYTE* rec)  { return (rec[1] & 0x1f) * 4; }
    inline int RecChannel(const BYTE* rec) { return (int)(*(const DWORD*)rec >> 13); }
    inline ChanWord* ParticleExt(BYTE* particle, int ch) { return ((ChanWord*)particle) + 0x42 + ch; }
    ```
  - `effect_channel.h`:
    ```cpp
    #pragma once
    #include "palladium.h"
    // カーソルが指す (time,value) ペア列を newRatio で線形補間し、factor を掛けて返す。
    // カーソルは次区間へ進む。newRatio は 0..1 にクランプ、cursor が NULL なら 0。
    float EvalKeyframe(ChanWord* cursor, float oldRatio, float newRatio, float factor);
    // 0..1 クランプ後 *255 した ARGB（A=上位バイト）
    DWORD PackColorRGBA(float r, float g, float b, float a);
    // 各成分 (a*b+127)/255
    DWORD MulColor255(DWORD color, DWORD mul);
    ```

- [ ] **Step 1: `tests/engine_tests.cpp` と `tests/build_tests.bat` を作成し、失敗するテストを書く**

  `tests/engine_tests.cpp` は `main()` で各テストを呼び、`PASS: <name>` / `FAIL: <name>` を標準出力し、失敗があれば 1 を返す。テストを含め:
  - `test_rec_helpers`: `BYTE r[4] = {0x0B, 0x04, 0, 0}` で `RecType==0x0B`・`RecLen==16`・`RecChannel==0`。`DWORD w = (3u<<13)|(5u<<8)|0x6A` を詰めたレコードで `RecLen==20`・`RecChannel==3`。
  - `test_eval_keyframe`: `static const float k[] = {0.0f,0.0f, 0.5f,10.0f, 1.0f,20.0f};` を使い `EvalKeyframe(&c, 0.0f, 0.25f, 1.0f)` が 5.0、続けて `(0.25f,0.5f)` が 10.0、`(0.5f,1.0f)` が 20.0。別カーソルで `factor=3.14159265f` のとき値×π。`cursor.p = NULL` で 0。
  - `test_color`: `PackColorRGBA(1.0f,0.5f,0.0f,1.0f)==0xFFFF8000u`、範囲外値がクランプされること、`MulColor255(0xFFFFFFFF,0x80808080)==0x80808080`。

  `tests/build_tests.bat` は `build.bat` と同じ vcvars32/DirectX SDK 環境を設定し、次を実行してから `tests\engine_tests.exe` を実行する:
  ```
  cl /nologo /EHsc /MT /O2 /source-charset:utf-8 /execution-charset:.932 /Fe:tests\engine_tests.exe ^
     tests\engine_tests.cpp effect_channel.cpp ffxi_file.cpp palladium_util.cpp ^
     effect_data.cpp effect_runtime.cpp effect_elements.cpp d3d_gfx.cpp sound.cpp ^
     /link /SUBSYSTEM:CONSOLE d3d9.lib d3dx9.lib dsound.lib dxguid.lib winmm.lib user32.lib gdi32.lib advapi32.lib
  ```
  `tests/engine_tests.cpp` にはテスト用スタブとして、`panel.cpp` が定義する `HWND g_hwndSchedule = NULL; bool g_panelUpdating = false;` を置く（`palladium_main.cpp` / `panel.cpp` はコンパイルしない）。

- [ ] **Step 2: テストが失敗することを確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL（未実装の `EvalKeyframe` 等でリンクエラー）

- [ ] **Step 3: `palladium.h` に定数・ヘルパ、`effect_channel.cpp` に実装を追加する**

  `EvalKeyframe` の規則: テーブルは `(time, value)` の float ペア列で、`time == 1.0f` が終端。カーソル `p = (const float*)cursor->p` から `p[2] <= newRatio && p[2] != 1.0f` の間 `p += 2` で進め、区間 `(p[0],p[1])`〜`(p[2],p[3])` を線形補間して `factor` を掛ける。分母 0 は `p[3]` を返す。`oldRatio` は未使用（`(void)oldRatio;`）。

- [ ] **Step 4: テストとアプリビルドを確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: `Build OK: engine_tests.exe`、`ALL PASS`
Run: `cmd.exe /c .\build.bat`
Expected: `Build OK: palladium.exe`

- [ ] **Step 5: Commit**

```bash
git add palladium.h effect_channel.h effect_channel.cpp tests/engine_tests.cpp tests/build_tests.bat build.bat Palladium.vcxproj
git commit -m "feat: add effect channel helpers and engine unit test harness"
```

---

### Task 2: 共有 DAT フォールバックとエレメント生成元ファイル

**Files:**
- Modify: `palladium.h`, `ffxi_file.cpp`, `palladium_main.cpp`
- Modify: `effect_elements.h`, `effect_elements.cpp`
- Modify: `effect_data.cpp`（エレメント生成箇所）、`tests/engine_tests.cpp`（テスト追加）

**Interfaces:**
- Consumes: Task 1 のテスト基盤
- Produces:
  - `extern FFXIFile g_sharedFile; extern bool g_sharedReady;`
  - `void InitSharedFile(void);` — `g_sharedFile.LoadDirect("ROM\\0\\0.DAT")` で読み込み、結果を `g_sharedReady` に格納
  - `DATHEAD* FindChunkFallback(FFXIFile* primary, DWORD id, int type, FFXIFile** usedFile);` — `primary` → 共有 DAT の順で探索し、`usedFile` にヒット元を返す
  - `EffectElement::SetSourceFile(FFXIFile* f)` とメンバ `FFXIFile* m_sourceFile`（コンストラクタで `NULL` 初期化）

- [ ] **Step 1: `tests/engine_tests.cpp` に `test_find_chunk_fallback` を追加する（失敗するテスト）**

  2 つの合成 DAT バッファ（16 バイトのルート `type=1,next=1` + 16 バイトのチャンク）を `FFXIFile` の `pdat`/`dwSize` に `new BYTE[]` で設定し、`g_sharedReady=true` と `g_sharedFile` を差し替えて:
  - 現在 DAT にある ID は現在 DAT のチャンクが返り `usedFile == &primary`
  - 現在 DAT に無く共有 DAT にある ID は共有側が返り `usedFile == &g_sharedFile`
  - 両方に無い ID は `NULL`
  テスト終了時は `g_sharedFile`/`g_sharedReady` を元に戻す。
  - `test_element_source_file`: `EffectElementC el; el.SetSourceFile(&shared);` で `el.m_sourceFile == &shared` になること。

- [ ] **Step 2: テストが失敗することを確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL（`FindChunkFallback` 未定義）

- [ ] **Step 3: `ffxi_file.cpp` / `palladium_main.cpp` に共有 DAT を実装する**

  - `ffxi_file.cpp` に `g_sharedFile`、`g_sharedReady`、`InitSharedFile()`、`FindChunkFallback()` を追加する（実装は 2026-12-23 の `cd14f4a` で削除されたものと同じ探索順・`usedFile` 仕様）。
  - `WinMain` の `InitFFXIDataFolder();` 直後に `InitSharedFile();` を追加する。
  - `SpawnSubEffect` は `FindChunkFallback(e->file, id, 7, &used)` を使い、`sub->file = used ? used : e->file` にする。

- [ ] **Step 4: エレメントの生成元ファイル保持を実装する**

  - `EffectElement` 基底に `SetSourceFile` と `m_sourceFile` を追加する。
  - `EffectElementC::Draw` の `IN_FILE_RANGE` を `m_sourceFile ? m_sourceFile->pdat : NULL` / `m_sourceFile ? m_sourceFile->dwSize : 0` 基準に変更する。
  - `effect_data.cpp` の kind `0x0B`/`0x0E`/`0x1D` は `FindChunkFallback(g->file, id, 0x1F/0x21/0x25, &used)` で探索し、`el->SetSourceFile(used ? used : g->file)` を呼ぶ。

- [ ] **Step 5: テスト・ビルド・回帰確認**

Run: `cmd.exe /c tests\build_tests.bat` → `ALL PASS`
Run: `cmd.exe /c .\build.bat` → `Build OK: palladium.exe`
Run: `pwsh -NoProfile -File tools/verify_window.ps1` → `ALIVE=True`

- [ ] **Step 6: Commit**

```bash
git add palladium.h ffxi_file.cpp palladium_main.cpp effect_elements.h effect_elements.cpp effect_data.cpp tests/engine_tests.cpp
git commit -m "feat: restore shared DAT fallback and track element source files"
```

---

### Task 3: `EffectGroup` データモデル・所有コピー・参照解決

**Files:**
- Modify: `palladium.h`（`EffectGroup` 拡張、`Particle` 削除）
- Modify: `effect_channel.h`, `effect_channel.cpp`（`RemapPayloadOffset`・`AdvanceRecord` 追加）
- Modify: `effect_data.cpp`（`LoadEffectGroup` / `ParseEffectGroupChunk` / `CreateChildGroupFromChunk` / `FreeGroupData` / `CreateEffectGroup`）
- Modify: `effect_runtime.cpp`（旧 `Particle` 依存の関数を外し、ビルドを通すための最小スタブへ置換）
- Modify: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: 設計書 §5.2〜§5.4、§5.3 の `EffectGroup`、Task 1 のヘルパ、Task 2 の `FindChunkFallback`
- Produces:
  - `effect_channel.h`:
    ```cpp
    // chunkOffset はチャンク先頭からの絶対オフセット。payloadCopy 内なら
    // payloadCopy + (chunkOffset - 0x90)、範囲外なら NULL。
    BYTE* RemapPayloadOffset(BYTE* payloadCopy, DWORD payloadSize, DWORD chunkOffset);
    // *rec を 1 レコード進める。len<=0 や listEnd 超過なら false（*rec は変更しない）。
    bool AdvanceRecord(const BYTE** rec, const BYTE* listStart, const BYTE* listEnd);
    ```
  - `palladium.h` の `EffectGroup`（設計書 §5.3 のフィールドをすべて含む。加えて `FFXIFile* file; DWORD id; int depth; float spawnTimerSec; int particleCount;` を持つ）:
    ```cpp
    struct EffectGroup {
        BYTE*  chunk; BYTE* payloadCopy; DWORD payloadSize; BYTE* list[4];
        FFXIFile* file; DWORD id; int depth;
        float durationSec, spawnPeriodSec; int spawnCount; bool flag79;
        int extraBytes, particleStride; float lifetimeSec;
        EffectElement* element; void* pointTable; IDirect3DTexture9* overrideTex;
        BYTE* childChunk[MAX_EFFECT_CHILDREN];
        DWORD groupFlags, blendFlags; float anchor[3]; float groundValue;
        float transform[16]; float frameAccum; float spawnTimerSec;
        int spawnCounter; bool dying;
        BYTE* particles; int particleBytes; int particleCap; int particleCount;
        int spawnBatchCount;
        EffectGroup* children[MAX_EFFECT_CHILDREN]; int childCount;
    };
    inline BYTE* ParticleAt(EffectGroup* g, int i) { return g->particles + i * g->particleStride; }
    ```
  - `BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id);`（3段化: FindChunk → 所有コピー → 参照解決）
  - `EffectGroup* CreateChildGroupFromChunk(EffectGroup* parent, BYTE* chunk);`（上限 256・深さ 8 超は NULL + 1 回ログ）
  - `void CreateEffectGroup(Effect* e, int duration, int id);`（`duration` はフレーム数、`durationSec = duration / 60.0f`）
  - `void FreeGroupData(EffectGroup* g);`（子グループ再帰 → エレメント → `particles` → `payloadCopy` の順で解放）

- [ ] **Step 1: `tests/engine_tests.cpp` にロードのテストを追加する（失敗するテスト）**

  - `test_remap_payload`: `RemapPayloadOffset(payload, 0x100, 0x90)==payload`、`0x90+0xFF` は範囲外で `NULL`、`0x8F` は `NULL`。`AdvanceRecord` が len 0・範囲超過で `false` を返し、`*rec` を変えないこと。
  - `test_load_group_basic`: 合成 type 5 チャンク（`dwSize` 十分、ID `'grp1'`）で、ヘッダ `u16(chunk+0x76)=59`・`chunk[0x78]=1`・`chunk[0x79]=0x10`、list オフセット 4 本を payload 内に向け、list2 先頭に type 1 レコード（`rec[1]=9`、`extraBytes=8`、`kind=0x57`、`lifetime=120`）を置いて `LoadEffectGroup` を呼ぶ。`spawnPeriodSec==1.0f`・`spawnCount==2`・`flag79==true`・`extraBytes==8`・`particleStride==0x110`・`lifetimeSec==2.0f`・`particleCap==MAX_GROUP_PARTICLES`・`particles != NULL`・`list[1] == payloadCopy + (offset-0x90)` を確認。元チャンクのバイト列が変わっていないことも確認する。
  - `test_load_group_malformed`: list オフセットが `0x90` 未満／チャンク長超過、レコード長 0 を含む合成チャンクで `LoadEffectGroup` が停止して `TRUE` を返し、クラッシュ・無限ループしないこと（`list[n]` は空リスト用の終端レコードを指す）。

- [ ] **Step 2: テストが失敗することを確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL（未実装）

- [ ] **Step 3: `RemapPayloadOffset`・`AdvanceRecord` を `effect_channel.cpp` に実装する**

- [ ] **Step 4: `effect_data.cpp` のロード処理を設計書 §5.4 の 3 段構成へ書き換える**

  - 所有コピー: `chunkSize = (((*(DWORD*)(chunk+4)) >> 7) & 0x7ffff) * 16`。`chunkSize <= 0x90` は失敗。`payloadCopy = new BYTE[chunkSize - 0x90]` に `chunk+0x90` 以降をコピーし、`list[0..3]` を `RemapPayloadOffset` で設定（無効オフセットは終端レコード用の 4 バイト 0 を指す）。
  - list1〜4 の走査は `AdvanceRecord` を使い、`RecLen<=0`・範囲外で停止。各 list の未知型は 1 回だけ `LogAppend`（`static bool` の型別フラグ）。
  - 設計書 §5.4 の解決をすべて実装する:
    - type 1: `groupFlags`・`anchor`・`extraBytes`・`particleStride`・`lifetimeSec` 保存、kind 分岐（`0x0B`/`0x0E`/`0x1D` エレメント、`0x3D` は既存サウンド処理、`'dist'(0x22)` 要素なし、`'ring'(0x24)` は Task 8 まで生成スキップ、その他はログのみ）。エレメント探索は Task 2 の `FindChunkFallback` + `SetSourceFile`。
    - type `0x1E`: `blendFlags = *(DWORD*)(rec+4)`。
    - キーフレームバインド `0x21–0x2F`・`0x33–0x36`・`0x59–0x5B`: 現在 DAT のみ `FindChunk(..., 0x19)` → `*(BYTE**)(rec+8) = chunk + 0x10`。
    - `0x4F`: `FindChunkFallback(..., 0x3E, &used)` → `*(BYTE**)(rec+8)` と `g->pointTable`。
    - `0x55`: `FindChunkFallback(..., *(DWORD*)(rec+0x10), 0x20, &used)` → キャッシュになければ `RegisterTextureChunk(chunk + 0x10)` して `FindCachedTexture(chunk + 0x11)`、`g->overrideTex` に保持。未解決ならログのみ。
    - `0x44`/`0x53`/`0x6A`: 現在 DAT の type 5 チャンクを `rec+8` に格納。
    - `0x30`/`0x72`: `groundValue = *(float*)(rec+4)`（0x72 の外部項は 0）。
    - `0x3C`: 現在 DAT の type 5 チャンクを解決。
    - list4 `0x01`: 現在 DAT の type 5 チャンクを解決。`0x05`: `g->dying = true`。`0x04`/`0x07` は無視。
  - 解決後に子グループを生成する: list4 `0x01` と list2 `0x3C` のレコードは `CreateChildGroupFromChunk(g, chunk)` を呼び、`rec+8` に子グループポインタを格納。子グループの `durationSec` は親から継承する。
  - `CreateChildGroupFromChunk` は親 `depth + 1 > 8` または `parent->childCount >= MAX_EFFECT_CHILDREN` で NULL + ログ。成功時は `parent->children[parent->childCount++]` に追加。ルートは `depth=0`、チャンクの `id = *(DWORD*)chunk`。
  - `LoadEffectGroup` は type1 レコードの解決と子グループ生成まで終えた時点で、`spawnTimerSec = 0.0f`・`particleCap = MAX_GROUP_PARTICLES`・`particleBytes = particleCap * particleStride`・`particles = new BYTE[particleBytes]`（ゼロ初期化）を確保する。`CreateEffectGroup` は `ZeroMemory` 後に `durationSec = duration / 60.0f` を設定し、`LoadEffectGroup` を呼ぶ。既存の kind `0x3D` サウンド走査は維持する。
  - `FreeGroupData` は子グループを再帰解放してから自グループの資源を解放する。
  - `EffectGroup` から旧フィールド（`table1..5`・`Particle* particles[]` 等）が消えるため、`effect_runtime.cpp` の旧 `UpdateParticle` / `UpdateParticleSystem` / `DrawParticleSprite` / 旧 `DrawEffectGroup` / 旧 `UpdateEffectFrame` を削除し、次の一時スタブに置き換えてビルドを通す: `BOOL UpdateEffectFrame(Effect* e) { (void)e; return TRUE; }`、`BOOL DrawEffectGroup(EffectGroup* g) { (void)g; return TRUE; }`、`BOOL DrawEffectFrame(Effect* e)` はグループを `DrawEffectGroup` で回し、サウンド再生（現行の `s->wave->Play()` ブロック）だけ維持する。実体は Task 4〜7 で実装する（この時点では描画が一時的に出ないが、ビルド・単体テスト・UI 検証は通る）。

- [ ] **Step 5: テスト・ビルド・回帰確認**

Run: `cmd.exe /c tests\build_tests.bat` → `ALL PASS`
Run: `cmd.exe /c .\build.bat` → `Build OK: palladium.exe`
Run: `pwsh -NoProfile -File tools/verify_window.ps1` → `ALIVE=True`

- [ ] **Step 6: Commit**

```bash
git add palladium.h effect_channel.h effect_channel.cpp effect_data.cpp tests/engine_tests.cpp
git commit -m "feat: load effect groups into owned payload copies with reference resolution"
```

---

### Task 4: パーティクル生成（`SpawnParticle`）

**Files:**
- Modify: `palladium.h`（`void SpawnParticle(EffectGroup* g);`）
- Modify: `effect_runtime.cpp`（Task 3 のスタブ群のうち生成系として `SpawnParticle` を新設）
- Modify: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: `EffectGroup`（Task 3）、`ParticleExt`・`P_*` 定数（Task 1）、設計書 §5.5 の全型
- Produces:
  - `void SpawnParticle(EffectGroup* g);` — `particleCount >= particleCap` ならログ 1 回でスキップ。末尾に 1 粒子を追加し、ゼロ初期化・`scale` 既定 1.0・`transform` に `g->transform` をコピー・`P_DW_GROUP` に `g`・`P_DW_GROUPID` に `g->id` を設定。list2 を `AdvanceRecord` で走査し、設計書 §5.5 の表の型をすべて適用する。最後に `g->spawnCounter++`。
  - `0x3C`/`0x44`/`0x53`/`0x6A` 用に `static void CopyParticleStateToGroup(EffectGroup* child, BYTE* particle)` と `void SyncChildTransform(EffectGroup* child, const float parentTransform[16])` を `effect_runtime.cpp` に用意する（Task 5 から使う）。

- [ ] **Step 1: `tests/engine_tests.cpp` に生成テストを追加する（失敗するテスト）**

  - `test_spawn_channel_init`: 手組みの `EffectGroup`（`list2` に type `0x02` レコード、チャンネル 1、rec+4.. に `(1.0f, 2.0f, 3.0f)` を置く）で `SpawnParticle(&g)`。`particleCount==1`、`scale` 3 値（`P_DW_SCALE`..）が 1.0f、`ParticleExt(p,1)->f==1.0f`・`ch+1==2.0f`・`ch+2==3.0f`、`P_DW_GROUP` のポインタが `&g`、`P_DW_GROUPID==g.id`、`spawnCounter==1`。
  - `test_spawn_cap`: `particleCap=1` で 2 回呼ぶと 2 回目は追加されず `particleCount==1` のまま。
  - `test_spawn_keyframe_bind`: list2 type `0x21`、`rec+8` にキーフレーム先頭ポインタを置いて `SpawnParticle`。`ParticleExt(p, ch+1)->p` がそのポインタと一致。
  - `test_spawn_0x67`: list2 type `0x67` と、事前に設定した初期位置で `pos == -pos * lifetimeSec * 60` になること。

- [ ] **Step 2: テストが失敗することを確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL（`SpawnParticle` 未定義）

- [ ] **Step 3: `SpawnParticle` を設計書 §5.5 の表に従って実装する**

  - 既存 `effect_runtime.cpp` の `0x06`/`0x07`/`0x08`/`0x41`/`0x1F` の式を新レイアウトへ移す。
  - チャンネル書き込みは `ParticleExt(p, ch..)` を使い、キーフレームカーソルは `ParticleExt(p, ch+1)->p` に `*(const void**)(rec+8)` を格納する。
  - `0x44`/`0x53`/`0x6A` は `CreateChildGroupFromChunk(g, *(BYTE**)(rec+8))` で子生成し、ポインタを `ParticleExt(p, ch+0)->p` に格納（`0x44` は状態コピー、`0x53`/`0x6A` は `SyncChildTransform`）。
  - `0x45`/`0x47`/`0x49` は読み飛ばす。`0x4F` は `pointTable` の `chunk+0x10` の count と `chunk+0x20` の点列から `g->spawnCounter % count` の XYZ を加算。`0x55` は `P_DW_TEXCOLOR`/`P_DW_TEXPARAM` に設定。
  - 上記以外の型は 1 回だけログ（設計書 §5.5 の注記）。

- [ ] **Step 4: テスト・ビルド確認**

Run: `cmd.exe /c tests\build_tests.bat` → `ALL PASS`
Run: `cmd.exe /c .\build.bat` → `Build OK: palladium.exe`

- [ ] **Step 5: Commit**

```bash
git add palladium.h effect_runtime.cpp tests/engine_tests.cpp
git commit -m "feat: implement list2 particle spawning with channel state"
```

---

### Task 5: 毎フレーム更新（`ParticleFrameUpdate`）

**Files:**
- Modify: `palladium.h`（宣言追加）
- Modify: `effect_runtime.cpp`
- Modify: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: Task 1 の `EvalKeyframe`、Task 4 の `SyncChildTransform`、設計書 §5.6 の全型
- Produces:
  - `void ParticleFrameUpdate(EffectGroup* g, BYTE* p, float dt);`
  - `static void BuildParticleMatrix(EffectGroup* g, BYTE* p);` — `pos/rot/scale` から `P_DW_MATRIX` を行列化（`groupFlags & 0x00800000` が無ければ `g->transform` を継承）

- [ ] **Step 1: `tests/engine_tests.cpp` に更新テストを追加する（失敗するテスト）**

  - `test_update_list3_vector`: list3 type `0x02`、チャンネル 2 のベクトル `(1.5f,0,0)` を `ParticleExt(p,2)` に設定し、`lifetimeSec=1.0f` で `ParticleFrameUpdate(&g,p,1.0f/60.0f)` → `pos.x` が `1.5/60` 増える。type `0x05`（rot）・`0x08`（scale）も同様に。
  - `test_update_keyframe_field`: list3 type `0x0F`、チャンネル 3、キーフレーム `{(0,0),(0.5,10),(1,20)}` をカーソルにセットし、`lifetimeSec=2.0f`・`age=1.0f`・`dt=1/60` で更新 → `pos.x`（`P_DW_POS`）が約 10 に近い値へ。type `0x12`（rot.x）は π 係数が掛かること。
  - `test_update_uv_exp`: list3 type `0x27`（`rec+4` が 0.5f、チャンネル何でも）で `P_DW_UV` の U が `dt*0.5` 増える。type `0x2C` でチャンネルベクトルが `rec値^(dt*60)` 倍になること。
  - `test_update_lifetime`: `age += dt`、`P_DW_RATIO == age/lifetimeSec`（1.0 でクランプ）。

- [ ] **Step 2: テストが失敗することを確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL（未定義）

- [ ] **Step 3: `ParticleFrameUpdate` を設計書 §5.6 の表に従って実装する**

  - `0x02/0x05/0x08` → `P_DW_POS`/`P_DW_ROT`/`P_DW_SCALE` に channel ベクトル×`dt` 加算。
  - `0x03/0x06/0x09` → channel ベクトルに rec の値×`dt` 加算。
  - `0x0F–0x21` → `EvalKeyframe(&ParticleExt(p,ch+1)...)` の結果を DWORD フィールド `type + 0x11` に書き込み（`0x12–0x14` は factor π、他は 1.0）。
  - `0x25` → チャンネルの子グループに状態コピー。
  - `0x27`/`0x28` → `P_DW_UV` の U/V に rec+4×`dt` 加算。
  - `0x2C` → channel ベクトルを `rec値^(dt*60)` 倍。
  - `0x35–0x37` → `EvalKeyframe` を `type+2` フィールド（`P_DW_TEXPARAM` の 3 成分）へ。
  - `0x33`/`0x46` → `ParticleExt(p,ch+0)->p` が親の children に含まれる子グループなら `SyncChildTransform`。
  - 上記以外は読み飛ばし（1 回ログ）。更新後に `BuildParticleMatrix(g,p)` を呼ぶ。

- [ ] **Step 4: テスト・ビルド確認**

Run: `cmd.exe /c tests\build_tests.bat` → `ALL PASS`
Run: `cmd.exe /c .\build.bat` → `Build OK: palladium.exe`

- [ ] **Step 5: Commit**

```bash
git add palladium.h effect_runtime.cpp tests/engine_tests.cpp
git commit -m "feat: implement list3 per-frame particle channel updates"
```

---

### Task 6: グループ更新・子グループ寿命・タイムライン

**Files:**
- Modify: `palladium.h`（`GroupUpdate`・タイムライン補助宣言）
- Modify: `effect_channel.h`, `effect_channel.cpp`（タイムライン走査ヘルパ）
- Modify: `effect_runtime.cpp`（`GroupUpdate` 実装、Task 3 の `UpdateEffectFrame` スタブを実体へ置換）
- Modify: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: Task 3 の `EffectGroup`/`CreateChildGroupFromChunk`、Task 4 の `SpawnParticle`、Task 5 の `ParticleFrameUpdate`
- Produces:
  - `effect_channel.h`:
    ```cpp
    BYTE* TimelineNext(BYTE* rec);                  // rec + (signed char)rec[1] * 4
    BYTE* TimelineSkipToAfter(BYTE* rec, int op);   // op を持つレコードの次まで進む
    BYTE* TimelineSkipToEnd(BYTE* rec);             // op==0 まで進む
    ```
  - `void GroupUpdate(EffectGroup* g, float dt);`
  - `BOOL UpdateEffectFrame(Effect* e);`（`dt = 1.0f / 60.0f`、設計書 §5.9）

- [ ] **Step 1: `tests/engine_tests.cpp` にテストを追加する（失敗するテスト）**

  - `test_timeline_skip`: `TimelineNext` の長さ計算（`rec[1]` が符号付きで正なら 4 倍数）、`TimelineSkipToAfter(rec, 0x3E)` が `0x3D` の直後から `0x3E` の次を返すこと、`TimelineSkipToEnd` が op 0 を返すこと。
  - `test_group_spawn_and_lifetime`: 手組み `EffectGroup`（`durationSec=3.0f/60`、`spawnPeriodSec=1/60`、`spawnCount=2`、`lifetimeSec=1.0f/60`、`particleCap=4`、`list2` は終端のみ）で `GroupUpdate(g,1.0f/60)` を 4 回呼ぶ。`frameAccum` が進み、`durationSec` を超えたら `spawnCounter` が増えなくなり `dying==true`、粒子は寿命切れで `particleCount==0` へ減ること（バッファが壊れない）。
  - `test_child_limits`: `parent.depth=8` と `parent.childCount=MAX_EFFECT_CHILDREN` で `CreateChildGroupFromChunk` が `NULL` を返すこと。
  - `test_child_cleanup`: 子グループ（`dying=true`・`particleCount=0`）を `children` に 1 つ持つ親を `GroupUpdate` → `childCount==0` になり、親粒子の `ParticleExt` に残っていた子ポインタが NULL 化されること。

- [ ] **Step 2: テストが失敗することを確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL（未定義）

- [ ] **Step 3: `effect_channel.cpp` にタイムライン走査ヘルパを実装する**

- [ ] **Step 4: `effect_runtime.cpp` に `GroupUpdate` と新しい `UpdateEffectFrame` を実装する**

  - `GroupUpdate`: `frameAccum += dt`。`spawnTimerSec` が 0 以下かつ `frameAccum < durationSec` の間、`spawnCount` 個の `SpawnParticle` を実行し `spawnTimerSec += spawnPeriodSec`。`frameAccum >= durationSec` で `dying = true`。全粒子へ `ParticleFrameUpdate` → 寿命切れ粒子を `memmove` で詰める（`P_DW_AGE >= lifetimeSec`）。子グループを再帰 `GroupUpdate(g->children[i], dt)`、完了（`dying && particleCount==0`）は親粒子のチャンネルから一致ポインタを NULL 化してから解放し一覧から詰める。
  - list1 type `0x11`: `rec+4 != 0` のとき、AltanaView `FUN_0040e580` 相当の変換初期化を行う（REA で確認した式、未確認なら `transform` を identity のまま）。
  - `UpdateEffectFrame`: 設計書 §5.9 の表のうち確定 op を実装する（`0x02` グループ生成、`0x03` サブスケジュール生成（Task 2 の fallback 使用）、音イベントは現行維持、`0x3C` no-op、`0x3D`→`TimelineSkipToAfter(rec, 0x3E)`、`0x69`→`TimelineSkipToEnd(rec)`）。`0x3F`/`0x3B`/`0x57`/`0x05` は Task 8 で実装するためそれまでスキップ（時間加算のみ）。
  - 生成直後の catch-up: `0x02` で作ったグループへ `GroupUpdate(g, (e->frame - eventTimeAtRec) / 60.0f)` を正なら 1 回呼ぶ。サブスケジュール生成では `UpdateEffectFrame(sub)` を 1 回呼ぶ。

- [ ] **Step 5: テスト・ビルド・回帰確認**

Run: `cmd.exe /c tests\build_tests.bat` → `ALL PASS`
Run: `cmd.exe /c .\build.bat` → `Build OK: palladium.exe`
Run: `pwsh -NoProfile -File tools/verify_panel.ps1` → `ALL PASS`

- [ ] **Step 6: Commit**

```bash
git add palladium.h effect_channel.h effect_channel.cpp effect_runtime.cpp tests/engine_tests.cpp
git commit -m "feat: add time-based group update, child lifecycle and timeline ops"
```

---

### Task 7: 描画（`DrawWithParams`・2パス・レンダーステート）

**Files:**
- Modify: `effect_elements.h`, `effect_elements.cpp`
- Modify: `effect_runtime.cpp`（`DrawEffectGroup`、`DrawParticleSprite` 削除済み）
- Modify: `tests/engine_tests.cpp`（`MulColor255` 等の既存テストは Task 1 のもの）

**Interfaces:**
- Consumes: 設計書 §5.8、Task 1 の `PackColorRGBA`/`MulColor255`、Task 5 の `P_DW_MATRIX`/`P_DW_COLOR`/`P_DW_UV`/`P_DW_RATIO`
- Produces:
  - `effect_elements.h`:
    ```cpp
    class EffectElement {
    public:
        virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                    float uvOffU, float uvOffV,
                                    IDirect3DTexture9* overrideTex) = 0;
    };
    ```
    （設計書のシグネチャに `t` を追加する。ElementB の LOD 選択と ElementC の頂点補間に寿命比が必要なため。）
  - `EffectElement::m_color` の既定値を `0xFFFFFFFF` にし、乗算をすべて `MulColor255` に統一（`Draw(float t)` は残して `DrawWithParams(NULL, t, m_color, m_uvU, m_uvV, NULL)` を呼ぶ）。

- [ ] **Step 1: `EffectElementA/B/C` に `DrawWithParams` を実装する**

  - `world != NULL` なら `SetTransform(D3DTS_WORLD, world)`。
  - 頂点色に `MulColor255(v.color, colorMul)`、UV に `uvOffU/uvOffV` を加算。
  - テクスチャ: `overrideTex != NULL` なら自テクスチャの代わりに `overrideTex` を全パスでバインド。ElementA は既存のテクスチャグループ枚数・三角形数の解釈を維持。ElementB は現行の `t` 比例 LOD 選択を維持し、`t` は引数を使う。ElementC は `m_sourceFile` 基準の境界ガードを維持し、`a + (b-a)*t` を引数 `t` で補間する。

- [ ] **Step 2: `DrawEffectGroup` を設計書 §5.8 に従って書き換える（Task 3 のスタブを置換）**

  - グループステート: `blendFlags` があれば `D3DRS_BLENDOP`（bit1 で `ADD`/`REVSUBTRACT`）と `D3DRS_DESTBLEND`（bit2 で `ONE`/`INVSRCALPHA`）、無ければ既定 `BLENDOP_ADD`・`SRCALPHA`/`ONE`。
  - `groupFlags`: bit12 で Z、下位ニブル `0xF == 0xD` でカリング無効（それ以外有効）、bit `0x100000` は `SetTexture(0, NULL)`。
  - 各粒子: `colorMul = PackColorRGBA(p[0x29..0x2C])`、UV オフセット `p[0x2D]/p[0x2E]`、`t = p[0x3C]`、`world` は `p[0x10..0x1F]` から `D3DMATRIX` を作成して `DrawWithParams(&world, t, colorMul, uvU, uvV, NULL)`。`g->element == NULL` の粒子は描画しない。
  - `(groupFlags & 0x01000000) && g->overrideTex` なら、`ALPHABLENDENABLE=1`・`DESTBLEND=ONE`・`ZENABLE=0` にして同じ粒子群を `overrideTex` 付きでもう一度描画する。
  - 描画後は既定ステート（`ZENABLE`・`CULLMODE`・`DESTBLEND`）を次グループの前提へ戻す。

- [ ] **Step 3: テスト・ビルド・統合確認**

Run: `cmd.exe /c tests\build_tests.bat` → `ALL PASS`
Run: `cmd.exe /c .\build.bat` → `Build OK: palladium.exe`
Run: `pwsh -NoProfile -File tools/verify_panel.ps1` → `ALL PASS`
Run: `pwsh -NoProfile -File tools/verify_window.ps1` → `ALIVE=True`

- [ ] **Step 4: Commit**

```bash
git add effect_elements.h effect_elements.cpp effect_runtime.cpp
git commit -m "feat: add DrawWithParams and group render states with two-pass override texture"
```

---

### Task 8: 未解析要素の REA 解析と実装（ring・0x3A・タイムライン特殊 op）

**Files:**
- Modify: `effect_elements.h`, `effect_elements.cpp`（kind `ring` オブジェクト、エレメント仮想メソッド）
- Modify: `effect_data.cpp`（kind `0x24` 生成、list2 `0x3A` 呼び出し）
- Modify: `effect_runtime.cpp`（タイムライン `0x3F`/`0x3B`/`0x57`/`0x05`）
- Modify: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: 設計書 §5.4 の kind 分岐・list2 `0x3A`、§5.9 のタイムライン表、§8 未決事項
- Produces:
  - `EffectElement::ElementCommand(DWORD arg)`（既定は `TRUE`）
  - `class EffectElementRing : public EffectElement`（`Setup`/`DrawWithParams`）
  - Timeline 分岐 `0x3F` / `0x3B` / `0x57` / `0x05` を `UpdateEffectFrame` に追加

- [ ] **Step 1: REA で AltanaView の未解析箇所を調査する**

  `mcp__rea__open_binary` で `D:\tool\AltanaView-unpacked\AltanaView.exe` を開き、以下を解析して呼び出し引数・処理内容を確定する:
  - kind `0x24`（id `'ring'`）専用オブジェクト（vtable `0x451e5c`、生成箇所 `FUN_0040d790`）の Setup/Draw/更新処理
  - list2 `0x3A` が呼ぶエレメント vtable `+4` の実装（ElementA/B/C と `ring` の差分）
  - `FUN_004103d0` の `0x3F` / `0x3B` / `0x57` / `0x05` 分岐と `FUN_0040a830` / `FUN_0040ab60` / `FUN_00410350` の引数意味・生成物

  解析結果が設計書の想定と異なる場合は、実装コードのコメントに根拠（関数アドレス）を残す。解析で挙動が確定しない項目は実装せず、`LogAppend` で 1 回ログしてスキップする。

- [ ] **Step 2: 解析結果に基づくテストを `tests/engine_tests.cpp` に追加する（失敗するテスト）**

  - `test_timeline_0x3f_group`: 合成 DAT に type 5 グループチャンク、合成タイムラインに op `0x3F`（単一 ID）を置き `UpdateEffectFrame` → `e->groupCount` が増えること（単一 ID の挙動は `0x02` と同じになること）。
  - `test_timeline_0x3b_terminates`: タイムラインに `0x3B` の後 `0x02` を置き `UpdateEffectFrame` → 後続の `0x02` が処理されないこと（`e->groupCount` が 1 のまま）。
  - 解析の結果、ring / vtable `+4` / `0x57` / `0x05` に純粋計算部分があれば対応する単体テストを追加する。

- [ ] **Step 3: テストが失敗することを確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL

- [ ] **Step 4: 解析結果に基づいて実装する**

  - `EffectElement` に `virtual BOOL ElementCommand(DWORD arg) { (void)arg; return TRUE; }` を追加し、`EffectElementA/B/C/Ring` の解析結果を実装。`effect_data.cpp` の list2 `0x3A` は `g->element` が非 NULL のとき `ElementCommand(*(DWORD*)(rec+4))` を呼ぶ。
  - kind `0x24` かつ id `'ring'` は `EffectElementRing` を生成して `g->element` に設定。`'ring'` 以外の `0x24` はログのみ。
  - タイムライン `0x3F`（`0x02` 同様に type 5 グループ生成、複数 ID 形式は解析結果に従う）、`0x3B`（サブスケジュール生成後にタイムライン終了）、`0x57`（参照解決後サブスケジュール生成）、`0x05`（特殊アクション）を実装。

- [ ] **Step 5: テスト・ビルド・回帰確認**

Run: `cmd.exe /c tests\build_tests.bat` → `ALL PASS`
Run: `cmd.exe /c .\build.bat` → `Build OK: palladium.exe`
Run: `pwsh -NoProfile -File tools/verify_panel.ps1` → `ALL PASS`

- [ ] **Step 6: Commit**

```bash
git add effect_elements.h effect_elements.cpp effect_data.cpp effect_runtime.cpp tests/engine_tests.cpp
git commit -m "feat: implement ring element, element commands and remaining timeline ops"
```

---

### Task 9: 全体検証・カタログ突合・ドキュメント更新

**Files:**
- Modify: `README.md`（`effect_channel.cpp`・新エンジンの説明）
- Modify: `docs/superpowers/specs/2026-12-24-palladium-channel-engine-design.md` は変更しない（参照のみ）

**Interfaces:**
- Consumes: Task 1〜8 の全成果物
- Produces: 検証結果の記録（実行コマンドと出力）

- [ ] **Step 1: ビルドと単体テスト**

Run: `cmd.exe /c .\build.bat`
Expected: `Build OK: palladium.exe`
Run: `cmd.exe /c tests\build_tests.bat`
Expected: `ALL PASS`

- [ ] **Step 2: 既存の統合検証**

Run: `pwsh -NoProfile -File tools/verify_window.ps1`
Expected: `ALIVE=True`（タイトル・生存・終了に回帰なし）
Run: `pwsh -NoProfile -File tools/verify_panel.ps1`
Expected: `ALL PASS`

- [ ] **Step 3: Shell の目視・画像比較（設計書 §6.3）**

  Palladium と AltanaView で `ROM\10\56.DAT`（シェル）を再生し、1 秒・2 秒・3 秒時点のスクリーンショットを比較する。確認項目: 緑のシェル形状が消えていないこと、`mah3→mah2` の子グループ、`s1pt` 位置オフセット、`kori` の 2 パス、回転（`0x3B`/`0x59`）が AltanaView と遜色ないこと。GREEN ピクセル数は ffxitool5 基準ではなく新しい基準値として記録し、「主要形状が描画されること」で判定する。未達があれば Task 4〜7 の該当分岐を修正して再確認する。

- [ ] **Step 4: カタログ突合とクラッシュ耐性（設計書 §6.4・§6.5）**

  - `List\Effect\*.csv` のユニークキー（3,304 件、DAT 存在 3,226）を走査し、設計書 §5.4〜§5.9 の「AltanaView が個別処理する型」に対応する switch 分岐がすべて実装されていること、未処理型（list2 `0x19`/`0x1D`/`0x32`/`0x56`/`0x82`、list3 `0x0E`/`0x0D`/`0x0B`、タイムライン未処理 op）が読み飛ばされて 1 回ログのみになることを、`effect_data.cpp`/`effect_runtime.cpp` の switch と設計書の一覧を突き合わせて確認する。
  - 代表エフェクト `10/9`（ケアル）、`11/17`（ファイア）、`10/56`（シェル）、`ring`/`0x67`/list4 `0x01`/タイムライン `0x05`・`0x57` を含む効果を各 1 件再生し、クラッシュせず表示されることを確認する。
  - 境界外参照・長さ 0 のレコードを含む合成 DAT は Task 1〜6 の単体テストで継続確認済みであることを記録する。

- [ ] **Step 5: `README.md` を更新する**

  `effect_channel.cpp` をファイル一覧に追加し、エフェクト処理が AltanaView 相当のチャンネルエンジン（所有コピー・list2/list3・子グループ・タイムライン・2パス描画）になったことを 1 段落で追記する。既存の操作説明・検証スクリプト説明は維持する。

- [ ] **Step 6: Commit**

```bash
git add README.md
git commit -m "docs: describe channel effect engine in README"
```
