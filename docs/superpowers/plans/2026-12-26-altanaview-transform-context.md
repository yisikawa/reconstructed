# AltanaView 準拠変換文脈チェーン実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Palladium の変換テーブル・スロット・`0x72` 外部値を、AltanaView の実際の文脈チェーンと既定 `'tar '`（type `0x29`）データで動作させる。

**Architecture:** `EffectGroup::runContext` を Effect（タイムライン）への参照にし、`Effect::transformRoot` 以下の AltanaView 準拠チェーンを辿って変換テーブル・スロット列・外部値へアクセスする。既存の `RuntimeContext` / `FileContext` はチャンク解決専用として残す。

**Tech Stack:** MSVC 2022 / Win32 x86 / C++ / Direct3D 9 / D3DX9。既存の `build.bat` と `tests\build_tests.bat` を使用する。

**Spec:**
- `docs/04-channel-engine-functional-design.md`
- `docs/05-channel-engine-structure-design.md`
- `docs/altanaview-effect-structure-design.md`

## Global Constraints

- MSVC 2022 / Win32 x86 / Direct3D 9 / DirectSound 8。ビルドスクリプトと `.vcxproj` は変更しない。
- パーティクル上限 1024/グループ、子 256/親、再帰深さ 8。
- 新しい外部ライブラリ・デバッグ専用依存を持ち込まない。
- DAT バッファは読み取り専用。書き換えは `payloadCopy` 上のみ。
- type `0x2B`（WorldAnimation）は Palladium エンジン対象外。op `0x05` は時刻送りのみ。
- 既定コンテキスト値: 変換テーブル 128 エントリ × `0x1a`、スロット 93 × `0xa8`、外部値 `-1.04f`。entry 21 は `slotIndex=0, translation=(0,-0.65,0)`。
- 実運用では identity・外部値 0 にフォールバックしない。文脈未接続時の防御はテスト用のみ。
- ユーザーから明示的に指示されるまで `git commit` しない。

## Review Focus

1. **既定コンテキストの実値**: `SetupMainChunk` 後の `Effect` で entry 21 が `(0,-0.65,0)`、slot 0 が既知の回転行列、`GetAltanaExternalValue` が `-1.04f` になること。
2. **既存の合成テスト文脈**: テスト用の合成チェーンが新構造に更新され、`0x72` の外部値計算（`rec+4 + external * 0.25`）が引き続き成立すること。
3. **子グループ・サブスケジュールの継承**: 子グループが親の `runContext`（Effect）を、サブスケジュールが親の `transformRoot` を継承すること。
4. **文脈欠落時の防御**: `runContext` / `transformRoot` / `transformContext` / `owner` / `entries` / `slotsBase` のいずれかが NULL でもクラッシュせず、従来の防御（identity / 外部値 0）に落ちること。
5. **既存機能の回帰**: カメラ、粒子行列、タイムライン、ElementC、RenderList の既存テストがすべて通ること。

---

### Task 1: AltanaView 準拠の文脈構造・既定データ・変換初期化

**Files:**
- Modify: `palladium.h`
- Create: `effect_altana_default_context.h`
- Modify: `effect_data.cpp`
- Modify: `effect_runtime.cpp`
- Test: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: `GroupTransformEntry`（`palladium.h`）
- Produces:
  - `struct AltanaTransformTableOwner { int reserved[6]; const GroupTransformEntry* entries; const float* externalValue; };`
  - `struct AltanaTransformContext { int reserved[2]; AltanaTransformTableOwner* owner; BYTE* slotsBase; int slotCount; };`
  - `struct AltanaTransformRoot { int reserved[3]; AltanaTransformContext* transformContext; };`
  - `Effect::transformRoot` (`AltanaTransformRoot*`)
  - `EffectGroup::runContext` (`Effect*`)
  - `void InitAltanaDefaultContext(Effect* e);`
  - `const GroupTransformEntry* GetAltanaTransformEntry(EffectGroup* g, int index);`
  - `const D3DXMATRIX* GetAltanaSlotMatrix(EffectGroup* g, BYTE slotIndex);`
  - `float GetAltanaExternalValue(EffectGroup* g);`
  - 既定データ: `g_altanaDefaultTransformTable[0xD00]`、`g_altanaDefaultSlots[93 * 0xA8]`、`g_altanaDefaultExternalValue = -1.04f`、slotCount = 93

- [ ] **Step 1: 既定データのヘッダを生成する**

`C:\Users\yisik\AppData\Local\Temp\alt_default_table.bin`（3328 バイト）と
`C:\Users\yisik\AppData\Local\Temp\alt_default_slots.bin`（15624 バイト）を
読み込み、`effect_altana_default_context.h` に次の配列を C の `static const` として出力する。

- `g_altanaDefaultTransformTable[0xD00]`（16 進 byte 配列）
- `g_altanaDefaultSlots[93 * 0xA8]`（16 進 byte 配列）
- `static const float g_altanaDefaultExternalValue = -1.04f;`
- `static const int g_altanaDefaultSlotCount = 93;`

生成後、entry 21 のオフセット（`21 * 0x1a + 0x12`）に `66 66 26 bf`（`-0.65f`）があり、
スロット 0 の `+0x28` が `[0,0,1,0; 0,1,0,0; -1,0,0,0; 0,0,0,1]` であることを確認する。

- [ ] **Step 2: 失敗するテストを追加・更新する**

1. `TestAltanaDefaultContext` を追加し、`main()` のテスト一覧へ登録する。

```cpp
static bool TestAltanaDefaultContext()
{
    BYTE mainChunk[0x100];
    ZeroMemory(mainChunk, sizeof(mainChunk));
    Effect e;
    ZeroMemory(&e, sizeof(e));
    if (!SetupMainChunk(&e, mainChunk)) return false;
    if (!e.transformRoot) return false;

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.runContext = &e;
    g.headerFlags = 0x08005552u; // &3==2, index=(>>10)&0x3f=21, bit3=0
    InitGroupTransform(&g);

    bool pass = true;
    if (!Approx(g.transform[0], 1.0f) || !Approx(g.transform[5], 1.0f) ||
        !Approx(g.transform[10], 1.0f)) pass = false;
    if (!Approx(g.transform[12], 0.0f) ||
        !Approx(g.transform[13], -0.65f) ||
        !Approx(g.transform[14], 0.0f)) pass = false;

    const GroupTransformEntry* ent = GetAltanaTransformEntry(&g, 21);
    if (!ent || ent->slotIndex != 0 || !Approx(ent->tx, 0.0f) ||
        !Approx(ent->ty, -0.65f) || !Approx(ent->tz, 0.0f)) pass = false;

    const D3DXMATRIX* slot = GetAltanaSlotMatrix(&g, 0);
    if (!slot || !Approx(slot->_11, 0.0f) || !Approx(slot->_13, 1.0f) ||
        !Approx(slot->_22, 1.0f) || !Approx(slot->_31, -1.0f)) pass = false;

    if (!Approx(GetAltanaExternalValue(&g), -1.04f)) pass = false;
    return pass;
}
```

2. 既存 `TestTransformTableInit` を新しいチェーンに書き換える。
   `g.runContext = &e; e.transformRoot = &root; root.transformContext = &tc; tc.owner = &owner;`
   とし、合成テーブル 8 エントリ、slots `0x28 + 0xa8`、`tc.slotCount = 1` を設定する。
   index 7 / `headerFlags=0x71` / `0x79` の期待値と、`runContext=NULL` の防御ケースは維持する。
3. 既存 `TestRuntimeExternal72` を新チェーンに書き換える。
   `e.transformRoot = &root` の外部値 `4.0f` で `groundValue == 2.0f`、
   `runContext=NULL` で `groundValue == 1.0f` を維持する。

- [ ] **Step 3: テストが失敗することを確認する**

Run: `cmd /c "tests\build_tests.bat"`
Expected: 未定義シンボルによるコンパイルエラー、または新テスト FAIL。

- [ ] **Step 4: `palladium.h` の文脈構造体を置き換える**

- 旧 `TransformTableOwner` / `TransformContext` / `FileSubContext` を削除する。
- `FileContext` は `ChunkList* chunkList;` のみ残す（`chain10` を削除）。
- `RuntimeContext` はチャンク解決用としてそのまま残す。
- `GroupTransformEntry` を前方宣言するか、新構造体の前に移動する。
- Interfaces の 3 構造体を追加する。
- `Effect` に `AltanaTransformRoot* transformRoot;` を追加する。
- `EffectGroup::runContext` の型を `Effect*` に変更する。
- 旧 `GetGroupTransformEntry` / `GetRuntimeExternalValue` の宣言を削除し、
  新アクセサと `InitAltanaDefaultContext` の宣言を追加する。

- [ ] **Step 5: `effect_data.cpp` に既定コンテキストを実装する**

- `effect_altana_default_context.h` を include する。
- 静的既定インスタンスを用意し、`entries = (const GroupTransformEntry*)g_altanaDefaultTransformTable`、
  `externalValue = &g_altanaDefaultExternalValue`、
  `slotsBase = (BYTE*)g_altanaDefaultSlots`、`slotCount = g_altanaDefaultSlotCount` を設定する。
- `void InitAltanaDefaultContext(Effect* e)`:
  - `e == NULL` なら何もしない。
  - `e->transformRoot != NULL` なら上書きしない。
  - `e->transformRoot = &g_defaultAltanaTransformRoot;` を設定する。
- `SetupMainChunk` の末尾で `InitAltanaDefaultContext(e);` を呼ぶ。
- `CreateSubSchedule` で `sub->transformRoot = world->transformRoot;` を
  `SetupMainChunk(sub, chunk);` の前にコピーする。
- `ResolveList2Record` の `0x72` を `GetAltanaExternalValue(g)` 呼び出しに変更する。
- `CreateEffectGroup` の `g->runContext = e->fileContext;` を `g->runContext = e;` に変更する
  （`runContext` の型変更に伴う）。`CreateChildGroupFromChunk` の継承は型変更のみ。

- [ ] **Step 6: `effect_runtime.cpp` にアクセサと変換初期化を実装する**

- `GetAltanaTransformEntry`:
  `g->runContext`（Effect）→ `transformRoot` → `transformContext` → `owner` → `entries` を
  NULL ガードし、`index < 0 || index >= 128` なら NULL、それ以外は `entries + index` を返す。
- `GetAltanaSlotMatrix`:
  `runContext` → `transformRoot` → `transformContext` の NULL と `slotsBase`、
  `slotIndex >= slotCount` をガードし、
  `(const D3DXMATRIX*)(slotsBase + 0x28 + slotIndex * 0xa8)` を返す。
- `GetAltanaExternalValue`:
  `owner->externalValue` を NULL ガードし、値または `0.0f` を返す。
- `InitGroupTransform`:
  index 計算は既存どおり（`&3==1` は `>>4 & 0x3f`、それ以外は `>>10 & 0x3f`）とし、
  `GetAltanaTransformEntry` と `GetAltanaSlotMatrix` を使う。
  どちらかが NULL の場合は identity を維持し、`groupFlags & 0x20000` の処理は維持する。
- `BuildGroupTransform` のシグネチャは変更しない。

- [ ] **Step 7: テストを実行する**

Run: `cmd /c "tests\build_tests.bat"`
Expected: `ALL PASS`

---

### Task 2: 文脈継承・全体回帰・ビルド検証

**Files:**
- Modify: `effect_data.cpp`（必要な場合のみ）
- Test: `tests/engine_tests.cpp`

**Interfaces:**
- Consumes: Task 1 の `Effect* runContext`、`Effect::transformRoot`
- Produces: 子グループが親の Effect ルートを、サブスケジュールが親の transformRoot を継承すること

- [ ] **Step 1: 失敗する継承テストを追加する**

- `TestSpawnChild44_6A` で `Effect e; g.runContext = &e;` を設定し、
  `0x44` / `0x6A` で生成した `child->runContext == &e` を検証する。
- `TestTimelineCatchUp` で `e.transformRoot` に合成ルートを設定し、
  生成された `sub->transformRoot == e.transformRoot` を検証する。

- [ ] **Step 2: 継承実装を確認・修正する**

- `CreateEffectGroup`: `g->runContext = e;`
- `CreateChildGroupFromChunk`: `child->runContext = parent->runContext;`
- `CreateSubSchedule`: `sub->transformRoot = world->transformRoot;`
- 旧型・旧フィールドの残存を検索する。

Run: `Select-String -Path *.cpp,*.h -Pattern "chain10|TransformTableOwner|GetRuntimeExternalValue|GetGroupTransformEntry|FileContext\* runContext"`

Expected: 何も一致しない。

- [ ] **Step 3: 全テストとビルドを実行する**

Run: `cmd /c "tests\build_tests.bat"`
Expected: `ALL PASS`

Run: `cmd /c ".\build.bat"`
Expected: `Build OK: palladium.exe`

- [ ] **Step 4: 変更確認**

Run: `git diff --stat`
Expected: 対象コードとテストのみ変更され、ビルド生成物・無関係ファイルが追加されていないこと。

---

## Self-Review

- **Spec coverage:** 05 §3.8 の文脈チェーン、`'tar '` データ、既定コンテキスト初期化、`0x72` 外部値、アクセサ、子/サブ継承を Task 1〜2 で網羅。
- **Step scan:** 各 Step は単一の編集または検証コマンド。
- **Type consistency:** `EffectGroup::runContext` は全タスクで `Effect*`、チェーンは `AltanaTransformRoot*` → `AltanaTransformContext*` → `AltanaTransformTableOwner*` で統一。
- **Review Focus:** 5 項目すべてに対応するテストまたは検証ステップあり。
- **Proportion:** 既存構造の置換とテスト更新に限定。
