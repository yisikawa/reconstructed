# Palladium チャンネルエフェクトエンジン 目標設計実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `04-channel-engine-functional-design.md` と `05-channel-engine-structure-design.md` の目標設計に、既存の Palladium エフェクトエンジン実装を一致させる。

**Architecture:** 既存の単一スレッド Win32/D3D9 構成（`palladium.h`、`effect_data.cpp`、`effect_runtime.cpp`、`effect_elements.cpp`、`d3d_gfx.cpp`）を維持し、RuntimeContext/変換テーブル、AltanaView 互換のカメラと行列構築、CPU world 変換による固定機能 3D 描画、RenderList 深度ソート、負の残り時間によるタイムライン catch-up、ElementC の重み付き頂点合成を追加する。

**Tech Stack:** MSVC 2022 / Win32 x86 / C++ / Direct3D 9 / D3DX9 / DirectSound 8。`build.bat` と `tests\build_tests.bat` を維持する。

**Spec:**
- `docs/04-channel-engine-functional-design.md`
- `docs/05-channel-engine-structure-design.md`
- 補助解析資料: `docs/altanaview-effect-structure-design.md`

## Global Constraints

- MSVC 2022 / Win32 x86 / Direct3D 9 / DirectSound 8。`build.bat` と `.vcxproj` を変更・置換しない。
- メインループは 33ms 周期で `UpdateEffectFrame` を 2 回呼ぶ。1 回の更新は 1/60 秒として扱う。
- 上限はパーティクル 1024/グループ、子グループ 256/親、再帰深さ 8。超過時は追加をスキップし 1 回だけログを出す。
- 乱数は既存の `rand()` / `Rand01()` を使う。新しい外部ライブラリ・デバッグ専用依存を持ち込まない。
- DAT の読み込みバッファは読み取り専用。レコード参照の書き換えは `payloadCopy` 上のみで行う。
- type `0x2B`（WorldAnimation）は Palladium エンジン対象外（`D:\projects\ModelTest` 側）。op `0x05` は時刻送りのみ。
- `0x72` の外部項はスタンドアロンでは 0 として `rec+4` のみ採用する。
- AltanaView 互換カメラ:
  - projection は RH 透視射影。`fovY = 1.0f`、`aspect = 1.21875f`、`near = 0.125f`、`far = 64.0f`。
  - view は RH ビュー。eye `(2.252995f, -1.49013f, 0.678575f)`、forward `(-0.938802f, 0.20173f, -0.279194f)`。
  - カメラ基底 `B` は `B * V_rot = diag(1,-1,-1)`、すなわち `B = diag(1,-1,-1) * V_rot^T`。
- `TransformCoord` は w=1 の位置変換（平行移動を含む）、`TransformNormal` は w=0 の方向変換（平行移動を含まない）。混同しない。

## Review Focus

1. **D3D デバイスなしの単体テスト環境**: カメラ・基底・`BuildParticleMatrix` ヘルパは `g_pD3DDevice == NULL` でもクラッシュせず、AltanaView 既定カメラの固定値で計算できること。Task 2 の `TestAltanaCamera` / `TestCameraBasis` で確認する。
2. **RuntimeContext / 変換テーブル欠落**: `runContext`、`chain10`、`transform`、`tableBase`、`slotsBase` が NULL または index が不正でもクラッシュせず、変換は identity、`0x72` 外部値は 0 になること。Task 1 の `TestTransformTableInit` / `TestRuntimeExternal72` で確認する。
3. **タイムラインの負の残り時間と終了**: `remainingTime` が大きく負のとき複数レコードを処理し、生成直後の catch-up に `-remainingTime` を渡し、`0x3B`/`0x69` の `done` 後は再処理しないこと。Task 3 の `TestTimelineRemainingTime` / `TestTimelineDone` で確認する。
4. **ElementC の重み境界**: weightCount が 0/5 以上、重み合計が 0、粒子の重みが欠ける場合は描画をスキップまたは安全にフォールバックし、有効時は正規化した重みで複数頂点位置を合成すること。Task 4 の `TestElementCWeights` / `TestElementCSetup` で確認する。
5. **RenderList の可視条件・同値深度・容量拡張**: 不可視粒子を登録せず、深度降順で同値は安定、5 個以上の登録で容量が 4→8 に拡張されること。Task 6 の `TestRenderListSort` / `TestRenderListCapacity` で確認する。

## File Structure

| ファイル | 責務 |
|---|---|
| `palladium.h` | 共有構造体・定数・プロトタイプ。RuntimeContext/FileContext、Effect/EffectGroup 追加フィールド、RenderList、カメラ/行列ヘルパの宣言 |
| `effect_data.cpp` | グループロード時の `headerFlags`/`runContext`/`0x72` 外部項、デフォルト文脈、`ResolveRuntimeChunk`、`CreateSubSchedule` の文脈設定 |
| `effect_runtime.cpp` | `GetGroupTransformEntry` / `InitGroupTransform`、`GetCameraBasisAndEye`、`BuildParticleMatrix`、`ParticleFrameUpdate` のグループ変換コピー、タイムライン、`RenderList`、`DrawEffectGroup` の深度順描画 |
| `effect_elements.h/.cpp` | `DrawWithParams` の weight 引数、ElementA/B/C/Ring の CPU world 変換、ElementA 2 パス目法線行列、ElementC 重み付き頂点合成 |
| `d3d_gfx.cpp` | `BuildAltanaCamera` / `GetEffectViewMatrix`、RenderFrame のカメラ設定、HUD/描画ステートの整合 |
| `tests/engine_tests.cpp` | 既存テストの目標仕様への更新と、各 Task の回帰テスト追加 |
| `tests/build_tests.bat` / `build.bat` | 既存のまま使用。変更しない |

---

### Task 1: RuntimeContext・変換テーブル・`0x72` 外部項

**Files:**
- Modify: `palladium.h`
- Modify: `effect_data.cpp`
- Modify: `effect_runtime.cpp`
- Test: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: `EffectGroup`、`LoadEffectGroup`、`ParseEffectGroupChunk`、`CreateEffectGroup`、`CreateChildGroupFromChunk`、`ResolveList2Record`。
- Produces:
  ```cpp
  struct ChunkList { BYTE** chunks; int count; };
  struct TransformTableOwner { const BYTE* tableBase; float* externalValue; };
  struct TransformContext { TransformTableOwner* owner; BYTE* slotsBase; };
  struct FileSubContext { TransformContext* transform; };
  struct FileContext { ChunkList* chunkList; FileSubContext* chain10; };
  struct RuntimeContext { FileContext* contexts[256]; int contextCount; };

  #pragma pack(push, 1)
  struct GroupTransformEntry {
      BYTE slotIndex;          // +0x00
      BYTE reserved[0x0d];     // +0x01..+0x0d
      float tx, ty, tz;        // +0x0e, +0x12, +0x16
  };
  #pragma pack(pop)

  // EffectGroup 追加フィールド
  FileContext* runContext;
  DWORD headerFlags;
  void* followTarget;
  float followPosOffset[3];
  float followRotAdd[3];
  float followScaleMul[3];

  // Effect 追加フィールド
  RuntimeContext* worldContext;
  FileContext* fileContext;
  bool targetScheduleEnabled;
  float remainingTime;
  bool done;

  GroupTransformEntry* GetGroupTransformEntry(EffectGroup* g, int index);
  void BuildGroupTransform(EffectGroup* g, const GroupTransformEntry* entry,
                           const D3DXMATRIX* slot, D3DXMATRIX* out);
  void InitGroupTransform(EffectGroup* g);
  float GetRuntimeExternalValue(const EffectGroup* g);
  ```

- [ ] **Step 1: 失敗するテストを追加する**

`tests/engine_tests.cpp` に `TestTransformTableInit` と `TestRuntimeExternal72` を追加し、`main()` に登録する。

`TestTransformTableInit` の最低条件:
```cpp
// entry table: index 7 = table + 7 * 0x1a
// headerFlags = 0x71 (flags&3 == 1, index = (flags >> 4) & 0x3f == 7)
// entry: byte0 = 0, tx = 1, ty = 2, tz = 3
// slotsBase + 0x28 + 0*0xa8 に slot = diag(2,2,2) を置く
InitGroupTransform(&g);
// headerFlags & 8 != 0 のとき:
//   g.transform は T * slot（linear diag(2,2,2), translation (2,4,6)）
// headerFlags & 8 == 0 のとき:
//   linear は identity、translation は (2,4,6)
// runContext/chain10/transform/owner/tableBase のいずれかが NULL のとき:
//   g.transform は identity
```
`TestRuntimeExternal72` は list2 `0x72` を持つ合成チャンクを `LoadEffectGroup`/`ParseEffectGroupChunk` で読み、`externalValue = 4.0f` のとき `groundValue = rec+4 + 4.0f * 0.25f`、文脈なしでは `rec+4` になることを確認する。

- [ ] **Step 2: テストを実行して失敗を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: 未定義の構造体/関数でコンパイル失敗、または追加テストが FAIL。

- [ ] **Step 3: 実装する**

- `palladium.h` に上記構造体・フィールド・プロトタイプを追加する。
- `ParseEffectGroupChunk` で `g->headerFlags = *(DWORD*)(chunk + 0x10)` を設定する。
- `CreateEffectGroup` で `g->runContext = e->fileContext`、`CreateChildGroupFromChunk` で `child->runContext = parent->runContext` を設定する。
- `effect_data.cpp` にゼロ初期化のデフォルト `RuntimeContext` / `FileContext` を置き、`SetupMainChunk` で未設定の `worldContext`/`fileContext` に割り当てる。外部文脈が NULL でも安全にする。
- `ResolveList2Record` の `0x72` を `groundValue = rec+4 + GetRuntimeExternalValue(g) * 0.25f` にする。`GetRuntimeExternalValue` は `owner->externalValue` が NULL なら 0 を返す。
- `GetGroupTransformEntry` は `runContext → chain10 → transform → owner → tableBase` を辿り、`tableBase + index * 0x1a` を返す。テーブルが NULL なら NULL。
- `BuildGroupTransform` は `T = Translation(entry->tx, ty, tz)` と `slot` を `D3DXMatrixMultiply(out, &T, slot)` で合成し、`(headerFlags & 8) == 0` なら線形部 12 float を 0 にして対角を 1.0 に戻す。`groupFlags & 0x20000` の前乗算は Task 2 で追加する。
- `InitGroupTransform` は `transformFromParent != 0` または `followTarget != NULL` なら何もしない。list1 に type `0x11` があり `rec+4 == 0` なら既存 transform を保持する。type `0x11` の `rec+4 != 0` または transform が全ゼロなら、変換テーブルが利用可能なら `BuildGroupTransform`、不可能なら identity を設定する。
- `ParseEffectGroupChunk` の末尾で `InitGroupTransform(g)` を呼ぶ。`CreateChildGroupFromChunk` では `dormant` のときロード前に `child->transformFromParent = true` を設定し、休眠子の変換初期化をスキップする。

- [ ] **Step 4: テストを実行して成功を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: `Build OK: engine_tests.exe`、追加テストと既存テストが `PASS`、最後に `ALL PASS`。

- [ ] **Step 5: コミットする**

```bash
git add palladium.h effect_data.cpp effect_runtime.cpp tests/engine_tests.cpp
git commit -m "feat: add runtime context and transform table initialization"
```

---

### Task 2: AltanaView カメラ・カメラ基底・`BuildParticleMatrix`

**Files:**
- Modify: `palladium.h`
- Modify: `d3d_gfx.cpp`
- Modify: `effect_runtime.cpp`
- Test: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: Task 1 の `EffectGroup::runContext/headerFlags/followTarget/followPosOffset/followRotAdd/followScaleMul`、`GroupTransformEntry`、`InitGroupTransform`。
- Produces:
  ```cpp
  bool BuildAltanaCamera(D3DXMATRIX* outView, D3DXMATRIX* outProj);
  bool GetEffectViewMatrix(D3DXMATRIX* outView);
  void GetDefaultCameraForward(float out[3]);
  void GetCameraBasisAndEye(D3DXMATRIX* basis, float eye[3]);
  void BuildParticleMatrix(EffectGroup* g, BYTE* p, bool arg3, bool arg4);
  ```

- [ ] **Step 1: 失敗するテストを追加する**

`TestAltanaCamera`:
- `BuildAltanaCamera(&view, &proj)` を D3D デバイスなしで呼ぶ。
- `proj` は `D3DXMatrixPerspectiveFovRH(fovY=1.0f, aspect=1.21875f, znear=0.125f, zfar=64.0f)` と一致（`_11 ≈ 1.501938f`、`_22 ≈ 1.830488f`、`_33 ≈ -1.001957f`、`_34 == -1.0f`、`_43 ≈ -0.125245f`）。
- `view` は eye / forward / up `(-0.193363f, -0.979449f, -0.057504f)` から作る `D3DXMatrixLookAtRH` と一致（`_41 ≈ -0.008192f`、`_42 ≈ -0.984841f`、`_43 ≈ -2.605192f`）。
- `GetCameraBasisAndEye(&basis, eye)` は `basis * V_rot = diag(1,-1,-1)`、`eye ≈ (2.252995f, -1.49013f, 0.678575f)`。

`TestBuildParticleMatrix`:
```cpp
// 1) P_world: anchor=(1,2,3), pos=(4,5,6), particle[0..0x0F]=translation(10,0,0)
//    flags=0, arg3=false, arg4=false
//    -> out.translation == (15,7,9)（anchor+pos ではなく TransformCoord の結果）
// 2) low nibble 0xD:
//    groupFlags=0xD, group->transform=translation(2,0,0), arg4=true
//    -> out = R*S に T=anchor+pos を設定したもの * group->transform
//       ground/camera は適用されない
// 3) headerFlags & 8:
//    groupFlags=0, arg3=false, particle matrix=diag(2,2,2)+translation(10,0,0)
//    -> out.linear に particle matrix の線形部が掛かり、out.translation == P_world
// 4) 0x40:
//    particle[0x3D..0x3F]=(0,1,0), particle matrix=identity
//    -> TransformNormal で変換され、ground/translation に影響しない
// 5) ground:
//    groundValue=g, len=|eye-P_world|, arg4=true, groupFlags=0
//    -> factor=(len+g)/len、translation -= g * normalize(eye-P_world)
```
`TestFrameUpdateGroupCopy`:
- `groupFlags=0` で `ParticleFrameUpdate` 後、`particle[0..0x0F]` が `g->transform` と一致する。
- `groupFlags & 0x00800000 != 0` なら更新前の `particle[0..0x0F]` を保持する。
- `followTarget != NULL` ならコピーしない。

`InitGroupTransform` の `groupFlags & 0x20000` 前乗算（`B * transform`）もここでテストする。

- [ ] **Step 2: テストを実行して失敗を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL / コンパイル失敗。

- [ ] **Step 3: 実装する**

- `d3d_gfx.cpp` に `BuildAltanaCamera` と `GetEffectViewMatrix` を実装する。`BuildAltanaCamera` は上記固定値で `D3DXMatrixLookAtRH` と `D3DXMatrixPerspectiveFovRH` を呼ぶ。`GetEffectViewMatrix` はデバイスがあれば `GetTransform(D3DTS_VIEW)`、なければ `BuildAltanaCamera` の view を返す。
- `GetCameraBasisAndEye` は `GetEffectViewMatrix` の回転部から `B` を作る:
  ```cpp
  // row0 =  V column0
  // row1 = -V column1
  // row2 = -V column2
  basis->_11 = view._11; basis->_12 = view._21; basis->_13 = view._31;
  basis->_21 = -view._12; basis->_22 = -view._22; basis->_23 = -view._32;
  basis->_31 = -view._13; basis->_32 = -view._23; basis->_33 = -view._33;
  ```
  `eye` は view の逆行列の平行移動成分。逆行列に失敗したら固定 eye を使う。
- `BuildParticleMatrix` を §6.1 の順序に書き換える:
  1. `R` と `S` を作り `flags & 2` で `R*S` / `S*R`。
  2. `T = anchor + pos`。
  3. `flags & 0xF == 0xD` なら `out.translation = T`、`out = out * group->transform` を書いて return。
  4. `P_world = TransformCoord(T, particleMatrix)`、`V = normalize(eye - P_world)`、`len` を計算。
  5. `0x4000`: カメラ基底をコピーし成分 1,4,6,9 を 0、成分 5 を 1.0 にして乗算。
  6. `0xc0 == 0`: `arg3 != 0` なら `local * B`、`arg3 == 0 && (headerFlags & 8)` なら `local * particleMatrix`。
  7. `0xc0 == 0xc0`: `V` と定数 Y 軸 `(0,1,0)` から外積・正規化で基底を作り乗算。
  8. `0xc0 == 0x40`: `delta = particle[0x3D..0x3F]` を `TransformNormal(delta, particleMatrix)`・正規化し、`flags & 1` なら `V`、そうでなければ `(0,1,0)` との外積で基底を作り乗算。
  9. その他（`0x80` 等）は identity を乗算。
  10. `out.translation = P_world`。
  11. `arg4 != 0 && !(flags & 0x200000)` なら `factor=(len+ground)/len`、`out = out * Scaling(factor)`、`out.translation -= ground * V`。
- `ParticleFrameUpdate` の先頭に、`!g->followTarget && !(g->groupFlags & 0x00800000)` のとき `particle[0..0x0F] = g->transform` のコピーを追加する。`SpawnParticle` の生成時コピーは `!g->followTarget` のとき行う（`0x800000` では抑止しない）。
- `GroupUpdate` で `(g->groupFlags & 0xF) == 0xD` のとき、`GetEffectViewMatrix` の逆行列と `Scaling(16,-16,-16)` から `g->transform = Scaling * view^{-1}` を設定する。
- `InitGroupTransform` に `groupFlags & 0x20000` の `B * transform` 前乗算を追加する。
- 既存テスト `TestUpdateMatrixInherit` / `TestUpdateChildLinks` の期待値を目標仕様（`P_world` と particle matrix コピー）に合わせて更新する。

- [ ] **Step 4: テストを実行して成功を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: `ALL PASS`。

- [ ] **Step 5: コミットする**

```bash
git add palladium.h d3d_gfx.cpp effect_runtime.cpp tests/engine_tests.cpp
git commit -m "feat: align particle matrix and camera basis with AltanaView"
```

---

### Task 3: タイムライン state model・catch-up・サブスケジュール

**Files:**
- Modify: `palladium.h`
- Modify: `effect_data.cpp`
- Modify: `effect_runtime.cpp`
- Test: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: Task 1 の `RuntimeContext` / `FileContext` / `Effect::remainingTime` / `done` / `targetScheduleEnabled`。
- Produces:
  ```cpp
  BOOL UpdateEffectFrame(Effect* e); // 公開 API は 1/60 秒更新
  // 内部実装:
  static BOOL UpdateEffectWithDt(Effect* e, float dt);
  static Effect* CreateSubSchedule(Effect* world, BYTE* chunk,
                                   Effect* parentTimeline);
  bool ResolveRuntimeChunk(RuntimeContext* w, DWORD id, int type,
                           FileContext** outCtx, BYTE** outChunk);
  ```

- [ ] **Step 1: 失敗するテストを追加・更新する**

追加:
- `TestTimelineRemainingTime`: `e.remainingTime=0`、`r0=0x02(delta=0,duration=60)`、`r1=0x69(delta=5)` のタイムラインで `UpdateEffectFrame(&e)` を 1 回呼ぶ。
  - `e.groupCount == 1`
  - `e.remainingTime ≈ 4.0f/60.0f`（開始 `-1/60`、`+0x69` の delta 5/60）
  - `e.done == true`
  - `e.eventTime == 5`、`e.frame == 1`
  - 生成グループの `frameAccum ≈ 2.0f/60.0f`（catch-up `1/60` + 末尾の `GroupUpdate(1/60)`）
- `TestTimelineDone`: 上記の後、`e.timeline`/`e.remainingTime` を巻き戻しても `done == true` のためレコードを再処理せず、グループ数も増えない。
- `TestTimelineCatchUp`: `e.remainingTime = -9.0f/60.0f` から `r0=0x02(delta=0)` → `r1=0x3B(type7)` → terminator を実行し、`r0` のグループが `10/60` の catch-up を受け、`r1` のサブスケジュールが `parentTimeline == &e` で `done == true` になることを確認する。
- `TestResolveRuntimeChunk`: `RuntimeContext.contexts` に 2 つの `FileContext`/`ChunkList` を置き、4CC ID と種別一致で正しい文脈・チャンクが返ることを確認する。
- `TestTargetSchedule0x3C`: `targetScheduleEnabled == false` のとき `0x3C` は no-op、true のとき `parent=this` のサブスケジュール生成後に `done == true` になることを確認する。

既存テスト `TestUpdateEffectFrameTimeline` / `TestTimeline0x3fGroup` / `TestTimeline0x3bTerminates` / `TestTimeline0x57And0x05` は、`eventTime`/`frame` 比較だけでなく `remainingTime`/`done` の期待値に更新する。`TestTimeline0x3fGroup` などで全レコードを一度に処理させる場合は、初期 `remainingTime` を十分な負値（例: `-1.0f`）にするか複数回呼び出す。

- [ ] **Step 2: テストを実行して失敗を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: 追加テスト FAIL。

- [ ] **Step 3: 実装する**

- `SetupMainChunk` で `remainingTime = 0.0f`、`done = false`、`targetScheduleEnabled = false` を初期化する（`worldContext` / `fileContext` は Task 1 のデフォルト文脈）。
- `UpdateEffectFrame(e)` は `UpdateEffectWithDt(e, 1.0f/60.0f)` を呼ぶ。
- `UpdateEffectWithDt`:
  1. `!e || !e->mainChunk` なら `FALSE`、`e->done` なら `TRUE`。
  2. `e->remainingTime -= dt`。
  3. `while (e->remainingTime < 0.0f)` でレコードを処理する。`rec = e->timeline`、`*rec == 0` なら中断。
  4. `catchupDt = -e->remainingTime` を記録してから op を処理する。
  5. `0x02/0x3F`: グループ生成後 `GroupUpdate(g, catchupDt)`。
  6. `0x03/0x57`: `CreateSubSchedule` 後 `UpdateEffectWithDt(sub, catchupDt)`。`0x57` は `worldContext` があれば `ResolveRuntimeChunk`、なければ既存の `FindChunkFallback` を使う。
  7. `0x3B`: `CreateSubSchedule(world, chunk, parent=this)`、catch-up 後 `remainingTime = 0`、`done = true`、`stop = true`。
  8. `0x3C`: `e->targetScheduleEnabled` が false なら no-op。true なら `parent=this` のサブスケジュール生成、`remainingTime=0`、`done=true`、`stop=true`。
  9. `0x69`: `TimelineSkipToEnd`、`done=true`、`stop=true`。
  10. 共通処理: `timeline` を次レコードへ、`eventTime += deltaFrames`、`remainingTime += deltaFrames / 60.0f`。`stop` なら loop 終了。
  11. 末尾で既存どおり全グループ `GroupUpdate(1/60)`、全サブエフェクト `UpdateEffectFrame`、サウンドタイマー更新、`frame++`。
- `CreateSubSchedule(world, chunk, parentTimeline)` は `Effect` を確保して `parentTimeline` / `startTimeSec` を設定し、`SetupMainChunk` 後に `subEffects` へ登録する。`parentTimeline` が NULL なら `0x03/0x57` の独立サブスケジュール。
- `ResolveRuntimeChunk` は `w->contexts[0..contextCount-1]` の `chunkList->chunks[0..count-1]` を走査し、`*(DWORD*)chunk == id` かつ `(chunk[4] & 0x7f) == type` のものを `outCtx/outChunk` に返す。
- `0x05` は従来どおり時刻送りのみ（ログは 1 回）。

- [ ] **Step 4: テストを実行して成功を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: `ALL PASS`。

- [ ] **Step 5: コミットする**

```bash
git add palladium.h effect_data.cpp effect_runtime.cpp tests/engine_tests.cpp
git commit -m "feat: align timeline catch-up and sub-schedule state"
```

---

### Task 4: ElementC の重み付き頂点合成

**Files:**
- Modify: `palladium.h`
- Modify: `effect_elements.h`
- Modify: `effect_elements.cpp`
- Test: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: パーティクル固定部 `P_DW_WEIGHTS = 0x2F` の float[4]、ElementC チャンク。
- Produces:
  ```cpp
  #define P_DW_WEIGHTS 0x2F

  // DrawWithParams の末尾に重み引数を追加（既定 NULL で旧 Draw() 経路を維持）
  virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                              float uvOffU, float uvOffV,
                              IDirect3DTexture9* overrideTex,
                              const float* texColor, const float* texParam,
                              const float* particleWeights) = 0;

  void NormalizeElementCWeights(const float* weights, int count, float out[4]);
  void BlendElementCPosition(const float* const base[4], int count,
                             const float normWeights[4], int vertexIndex,
                             float out[3]);
  ```

- [ ] **Step 1: 失敗するテストを追加する**

`TestElementCWeights`:
- `NormalizeElementCWeights({1,1,0,0}, 2, out)` → `out[0]≈0.5f, out[1]≈0.5f`。
- `{0,0,0,0}` → 全 0（描画はスキップ可能）。
- count 0 または 5 以上 → 全 0 / 無効扱い。
- `BlendElementCPosition` で base[0]=(1,2,3)、base[1]=(5,6,7)、vertexIndex=0、重み `(0.25,0.75)` → `(4,5,6)`。

`TestElementCSetup`:
- AltanaView の ElementC レイアウト（`chunk[0x12]` = weightCount 1..4、`u16(chunk+0x14)==u16(chunk+0x16)`、`u16(chunk+0x1a)` = triCount、各 weight の base 位置ブロックは `chunk+0x30` から、基底間ストライドは `(w2e + 3*w2c) * 4` バイト、全ブロック後に colors/UV/indices）で最小チャンクを作る。
- `Setup` が weightCount、triCount、base ポインタ、色/UV/インデックスを正しく設定し、不正 weightCount（0/5 以上）や不一致で `FALSE` を返すことを確認する。

- [ ] **Step 2: テストを実行して失敗を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL / コンパイル失敗。

- [ ] **Step 3: 実装する**

- `palladium.h` に `P_DW_WEIGHTS 0x2F` を追加する。
- `EffectElementC` の Setup を AltanaView レイアウトに更新する（`m_weightCount`, `m_vertexCount`, `m_triCount`, `m_posBase[4]`, `m_colors`, `m_uvs`, `m_indices`）。既存の A/B 補間用 `m_posA`/`m_posB` は削除または未使用にする。
- `NormalizeElementCWeights` は count を 1..4 に制限し、合計 `sum` が 0 以下なら全 0、そうでなければ `out[i] = weights[i] / sum` を返す。
- `BlendElementCPosition` は `out = Σ base[k][vertexIndex*3..+2] * normWeights[k]` を計算する。範囲外・NULL は 0 で埋める。
- `EffectElementC::DrawWithParams` は `particleWeights` を受け取り、`m_weightCount` 個を正規化して各頂点位置を合成する。重みが無効なら描画しない。色は既存の `MulColor255`、UV は `m_uvs + uvOffU/V`、インデックスで `m_posBase` を参照し、位置を後述の CPU world 変換（Task 5 の `world` 行列）で変換する。`D3DTS_WORLD` は identity にする。
- すべての `EffectElementA/B/Ring` の `DrawWithParams` シグネチャに `const float* particleWeights` を追加し、未使用引数は `(void)particleWeights` で抑制する。`DrawGroupParticles` は `PF(p, P_DW_WEIGHTS)` を渡す（Task 6 で呼び出し側を更新）。

- [ ] **Step 4: テストを実行して成功を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: `ALL PASS`。

- [ ] **Step 5: コミットする**

```bash
git add palladium.h effect_elements.h effect_elements.cpp tests/engine_tests.cpp
git commit -m "feat: implement ElementC weighted vertex blending"
```

---

### Task 5: 全エレメントの CPU world 変換と ElementA 2 パス目

**Files:**
- Modify: `effect_elements.h`
- Modify: `effect_elements.cpp`
- Modify: `d3d_gfx.cpp`（`GetEffectViewMatrix` は Task 2 のものを使用）
- Test: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: Task 2 の `GetEffectViewMatrix`、Task 4 の `DrawWithParams(..., particleWeights)`。
- Produces:
  ```cpp
  void TransformElementPosition(const D3DMATRIX* matrix,
                                float x, float y, float z, float out[3]);
  void BuildElementANormalMatrix(const D3DMATRIX* particleMatrix,
                                 const D3DMATRIX* viewMatrix,
                                 const float texParam[3],
                                 D3DXMATRIX* outMatrix);
  ```

- [ ] **Step 1: 失敗するテストを追加する**

`TestElementTransformHelpers`:
- `TransformElementPosition` に translation `(10,20,30)` の行列を渡すと平行移動が加算される（`TransformCoord` の w=1）。
- `BuildElementANormalMatrix` に `particle = Translation(1,2,3)`、`view = BuildAltanaCamera().view`、`texParam = {0,0,0}` を渡すと、結果が `particle * view` に一致する。`texParam` が非 0 なら `RotationYawPitchRoll(yaw=texParam[1], pitch=texParam[0], roll=texParam[2])` を右から掛けた結果に一致する。
- `D3DXVec3TransformNormal` と `TransformElementPosition` の違いも確認する（法線に translation が入らない）。

- [ ] **Step 2: テストを実行して失敗を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL / コンパイル失敗。

- [ ] **Step 3: 実装する**

- `effect_elements.cpp` に `TransformElementPosition`（`D3DXVec3TransformCoord`）と `BuildElementANormalMatrix` を実装する。
- **ElementA 1 パス目**: 一時頂点配列の位置を `TransformElementPosition(temp[i].x/y/z, world)` で world 座標へ変換し、法線を 0 にし、`D3DTS_WORLD` を identity に設定して描画する。色 `MulColor255` と UV オフセットは維持する。
- **ElementA 2 パス目**: `GetEffectViewMatrix` で view を取得し、`BuildElementANormalMatrix(world, view, texParam, &normalMat)` で法線を変換、正規化して `OverrideUvFromNormal` に渡す。位置は同様に CPU 変換し、`D3DTS_WORLD` は identity。override 色の式は既存の `PackOverrideColorRGBA` / `ApplyOverrideColor` を維持する。
- **ElementB**: 位置を `TransformElementPosition(..., world)` で変換し、`D3DTS_WORLD` を identity にする。色・UV・LOD 選択は維持する。
- **ElementC**: Task 4 の合成位置を `TransformElementPosition(..., world)` で変換し、`D3DTS_WORLD` を identity にする。
- **Ring**: 既に `BuildRingVertices` が CPU 変換しているため、`D3DTS_WORLD` identity を維持する。
- `world == NULL` の旧 `Draw(t)` 経路は identity 変換になるようガードする。

- [ ] **Step 4: テストを実行して成功を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: `ALL PASS`。

- [ ] **Step 5: コミットする**

```bash
git add effect_elements.h effect_elements.cpp tests/engine_tests.cpp
git commit -m "feat: transform element vertices on CPU and update ElementA second pass"
```

---

### Task 6: RenderList の深度ソートと描画順

**Files:**
- Modify: `palladium.h`
- Modify: `effect_runtime.cpp`
- Test: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: Task 2 の `BuildParticleMatrix` / `GetDefaultCameraForward`、Task 4/5 の `DrawWithParams`。
- Produces:
  ```cpp
  #define P_DW_DEPTH 0x3A

  struct RenderList {
      BYTE** particles;  // +0x00
      int count;         // +0x04
      int capacity;      // +0x08
  };

  void BuildRenderList(EffectGroup* g, RenderList* list,
                       const float cameraForward[3]);
  void FreeRenderList(RenderList* list);
  ```

- [ ] **Step 1: 失敗するテストを追加する**

`TestRenderListSort`:
- 1 グループに粒子 3 個を作り、`groupFlags = 0x00200000`（ground 無効）、`anchor=0`、`scale=1`、`alpha=1`、`ratio=0.5`、position z を 1,3,2 にする。
- `BuildRenderList(&g, &list, (const float[3]){0,0,1})` を呼ぶ。
- `list.count == 3`、順序が z=3,2,1、各粒子の `PF(p,P_DW_DEPTH)` が対応する depth と一致する。
- alpha=0 / scale=(0,0,0) / ratio>=1 の粒子は登録されない。
- 同値 depth の場合は登録順を維持する。

`TestRenderListCapacity`:
- 可視粒子 5 個で `BuildRenderList` を呼び、`list.capacity >= 8`（初回 4、5 個目で 8 に拡張）、`list.count == 5`、`FreeRenderList` 後に `particles == NULL` を確認する。

- [ ] **Step 2: テストを実行して失敗を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: FAIL / コンパイル失敗。

- [ ] **Step 3: 実装する**

- `palladium.h` に `P_DW_DEPTH`、`RenderList`、プロトタイプを追加する。
- `BuildRenderList`:
  1. `list` をクリア（配列は保持しない）。
  2. `g->element` または `g->particles` が NULL なら空で返す。
  3. 可視条件（`PF(p,P_DW_COLOR)[3] > 0`、scale いずれか非 0、ratio < 1）を満たす粒子だけを対象にする。
  4. `BuildParticleMatrix(g, p, (g->groupFlags & 1) != 0, true)` を呼ぶ。
  5. `depth = M[12]*forward[0] + M[13]*forward[1] + M[14]*forward[2]`、`PF(p,P_DW_DEPTH)[0] = depth`。
  6. 降順二分探索で挿入。capacity 0 なら 4、不足なら 2 倍。同値は既存要素の後ろに挿入する。
- `FreeRenderList` は配列を解放してフィールドを 0 にする。
- `DrawEffectGroup` の描画前に `BuildRenderList` を 1 回呼び、`DrawGroupParticles` を `RenderList` の順に描くよう変更する。pass 2 も同じ RenderList を使い、描画後に `FreeRenderList` する。
- `cameraForward` が NULL なら `GetDefaultCameraForward` を使う。

- [ ] **Step 4: テストを実行して成功を確認する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: `ALL PASS`。

- [ ] **Step 5: コミットする**

```bash
git add palladium.h effect_runtime.cpp tests/engine_tests.cpp
git commit -m "feat: add depth-sorted RenderList for group drawing"
```

---

### Task 7: D3D9 カメラ・描画ステート・状態保存の統合

**Files:**
- Modify: `d3d_gfx.cpp`
- Modify: `effect_runtime.cpp`
- Test: `tests/engine_tests.cpp`（既存の `TestAltanaCamera` を回帰として使用）

**Interfaces:**
- Consumes: Task 2 の `BuildAltanaCamera`、Task 6 の `RenderList` / `DrawGroupParticles`。
- Produces: `RenderFrame` と `DrawEffectGroup` の最終的な D3D9 3D 描画経路。

- [ ] **Step 1: 検証用の回帰テストを実行する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: Task 2 の `TestAltanaCamera` / `TestCameraBasis` が PASS。状態保存・D3D デバイス依存部分は単体テスト対象外のため、ビルドと既存テストで回帰を確認する。

- [ ] **Step 2: 実装する**

- `d3d_gfx.cpp::RenderFrame` の旧 LH カメラ（`LookAtLH` / `PerspectiveFovLH`、eye `(0,0.05,-5)`、FOV 45°、aspect 4:3、near 1、far 20）を削除し、`BuildAltanaCamera(&view, &proj)` の結果を `D3DTS_VIEW` / `D3DTS_PROJECTION` に設定する。
- `D3DTS_WORLD` は identity を設定する。`RenderFrame` で固定の `D3DRS_ZENABLE = FALSE` を置かず、グループ描画側で `groupFlags` に従って設定されるようにする。`Clear` の ZBUFFER は維持する。
- `DrawEffectGroup` の冒頭で `CreateStateBlock(D3DSBT_ALL, &stateBlock)` と `Capture()` を行い、描画後に `Apply()` と `Release()` で復元する。`CreateStateBlock` 失敗時は既存の `ResetEffectRenderStates` にフォールバックする。
- 描画ステートは F-10 に合わせる:
  - `ZENABLE = (groupFlags & 0xF) != 0xD`
  - `ZWRITEENABLE = (groupFlags & 0x1000) != 0`
  - `SRCBLEND = SRCALPHA`、`BLENDOP = (blendFlags & 2) ? REVSUBTRACT : ADD`、`DESTBLEND = (blendFlags & 4) ? INVSRCALPHA : ONE`
  - `CULLMODE` は変更しない。
  - `0x100000` は `SetTexture(0, NULL)`（共有デフォルトテクスチャ未使用）。
  - 2 パス目は `DESTBLEND = ONE`、`ZWRITEENABLE = FALSE`、`ZENABLE` は 1 パス目のまま。
- `DrawGroupParticles` から古い `D3DTS_WORLD` 設定を除去し、ElementA/B/C/Ring が設定する identity に委ねる。
- `ResetEffectRenderStates` はフォールバック用に残し、`D3DTS_WORLD` identity / `CULLMODE = D3DCULL_NONE` 等を既存方針どおり復元する。

- [ ] **Step 3: ビルド・テストを実行する**

```bash
cmd.exe /c tests\build_tests.bat
cmd.exe /c build.bat
```
Expected: `tests`: `Build OK: engine_tests.exe` と `ALL PASS`。`build.bat`: `Build OK: palladium.exe`。

- [ ] **Step 4: 外部検証を実行する**

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify_window.ps1
powershell -ExecutionPolicy Bypass -File tools\verify_panel.ps1
```
Expected: 両スクリプト成功、Palladium が起動・終了し、パネル操作が動作する。

- [ ] **Step 5: コミットする**

```bash
git add d3d_gfx.cpp effect_runtime.cpp
git commit -m "feat: integrate AltanaView camera and render state pipeline"
```

---

### Task 8: 回帰テスト・検証・最終確認

**Files:**
- Modify: `tests/engine_tests.cpp`
- 必要に応じて Task 1〜7 の修正漏れを修正
- Verify: `build.bat`, `tests/build_tests.bat`, `tools/verify_window.ps1`, `tools/verify_panel.ps1`

**Interfaces:**
- Consumes: Task 1〜7 の全実装。
- Produces: 目標仕様を覆う回帰テストとビルド可能な Palladium。

- [ ] **Step 1: `0x07` spawn の回帰テストを追加する**

`TestSpawn0x07` を追加する:
- list2 `0x07` レコード（`rec+4=0`、`rec+8=1`、`rec+0x0c/+0x10/+0x14=(1,1,1)`、`rec+0x18=0`、`rec+0x1c=0`）を `SpawnParticle` で適用する。
- `pos` の長さが `1.0f` であること（sphere 上の単位長）、`ext[ch..ch+2]` が変化しないこと（チャンネル未変更）を確認する。
- 既存の `TestSpawnAnchorDirection` / `TestSpawnChannelInit` と併せて実行する。

- [ ] **Step 2: テストを実行する**

Run: `cmd.exe /c tests\build_tests.bat`
Expected: 追加テストを含め `ALL PASS`。

- [ ] **Step 3: リリースビルドと外部検証を実行する**

```powershell
cmd.exe /c build.bat
powershell -ExecutionPolicy Bypass -File tools\verify_window.ps1
powershell -ExecutionPolicy Bypass -File tools\verify_panel.ps1
```
Expected: `Build OK: palladium.exe`、両検証スクリプト成功。

- [ ] **Step 4: 変更差分を確認する**

```bash
git status --short
git diff --stat
```
- `tests/engine_tests.exe` などのビルド成果物をコミット対象に含めない。
- コード変更が Task 1〜8 の範囲に収まっていることを確認する。

- [ ] **Step 5: コミットする**

```bash
git add palladium.h d3d_gfx.cpp effect_data.cpp effect_runtime.cpp effect_elements.h effect_elements.cpp tests/engine_tests.cpp
git commit -m "test: add target-design conformance regression coverage"
```
