# Palladium 汎用チャンネルエフェクトエンジン 構造設計書

- 日付: 2026-12-25
- 状態: Draft
- 入力設計書: `superpowers/specs/2026-12-24-palladium-channel-engine-design.md`
- 関連文書: `04-channel-engine-functional-design.md`
- 正参照: `altanaview-effect-structure-design.md`（AltanaView 実装解析）
- 対象: `D:\projects\Palladium`（Win32 / C++ / Direct3D 9）

本書は入力設計書に基づく**目標構造**を記述する。実装状態や未実装箇所の確認は
実装計画・レビュー側で行い、本書には含めない。

---

## 1. アーキテクチャ概要

```
[Win32 メインループ / UI]
  palladium_main.cpp   WinMain, LoadEffect, WndProc, RenderFrame 呼び出し
  panel.cpp            エフェクト・スケジュール選択 UI
            |
            v
[DAT アクセス層]
  ffxi_file.cpp        FFXIFile, FindChunkFallback（現在 DAT → 共有 DAT）
  d3d_gfx.cpp          D3D9 デバイス、テクスチャキャッシュ、RenderFrame
  sound.cpp            SoundElement, WaveBuffer, SpawnSoundElement
            |
            v
[エフェクト・コンパイル層]
  effect_data.cpp      LoadEffectGroup, ParseEffectGroupChunk,
                       CreateEffectGroup, CreateChildGroupFromChunk,
                       EnumerateSchedules, ChooseDefaultSchedule, FreeEffect
            |
            v
[エフェクト実行層]
  effect_runtime.cpp   UpdateEffectFrame -> GroupUpdate -> SpawnParticle /
                       ParticleFrameUpdate / HandleParticleExpiry
                       DrawEffectFrame -> DrawEffectGroup -> BuildParticleMatrix
  effect_channel.cpp   EvalKeyframe, 色乗算・補間ヘルパ
            |
            v
[エレメント描画層]
  effect_elements.cpp  EffectElementA/B/C/Ring::Setup / DrawWithParams
            |
            v
  Direct3D 9（既存のデバイス・テクスチャキャッシュを共有）
```

データは「DAT の読み込みバッファ → グループ所有コピー → 実行時状態 → 描画」の順に流れる。
DAT バッファは読み取り専用で、レコードへのポインタ書き換えはグループの `payloadCopy` 上で行う。

---

## 2. モジュール責務

| モジュール | 責務 | 主要シンボル |
|---|---|---|
| `palladium.h` | 共有型・定数・プロトタイプ | `Effect`, `EffectGroup`, `ChanWord`, `RecType/RecLen/RecChannel`, `ParticleAt/ParticleExt`, `P_*` オフセット定数 |
| `ffxi_file.cpp` | DAT 読み込み、チャンク探索、共有 DAT フォールバック | `FFXIFile`, `InitSharedFile`, `FindChunkFallback` |
| `d3d_gfx.cpp` | D3D9 デバイス、テクスチャキャッシュ、フレーム描画 | `InitD3D`, `RegisterTextureChunk`, `CreatTex`, `RenderFrame` |
| `sound.cpp` | 音声バッファ、サウンド要素の生成・再生 | `SoundElement`, `ParseSoundElement`, `SpawnSoundElement`, `LoadSe`, `ImgLoad` |
| `effect_data.cpp` | エフェクト／グループのロードと参照解決、子グループ生成、スケジュール列挙 | `LoadEffect`, `LoadEffectGroup`, `ParseEffectGroupChunk`, `CreateEffectGroup`, `CreateChildGroupFromChunk`, `EnumerateSchedules`, `ChooseDefaultSchedule`, `FreeEffect` |
| `effect_runtime.cpp` | タイムライン、グループ／粒子更新、行列構築、期限切れ処理、グループ描画 | `UpdateEffectFrame`, `GroupUpdate`, `SpawnParticle`, `ParticleFrameUpdate`, `BuildParticleMatrix`, `HandleParticleExpiry`, `DrawEffectGroup`, `DrawEffectFrame` |
| `effect_channel.cpp/.h` | キーフレーム補間、色乗算・補間の共有ヘルパ | `EvalKeyframe`, `MulColor255` |
| `effect_elements.cpp/.h` | エレメント Setup／DrawWithParams、リング頂点生成 | `EffectElement`, `EffectElementA/B/C/Ring`, `MulColor128`, `BuildRingVertices` |
| `palladium_main.cpp` | エントリ、メインループ、キー入力、エフェクト切替 | `WinMain`, `LoadEffect`, `WndProc` |
| `panel.cpp` | エフェクトパネルの UI と選択適用 | `ApplyPanelEffect`, `PanelWndProc`, `PopulatePanelList` |
| `tests/engine_tests.cpp` | エンジン単体テスト | `TestEvalKeyframe`, `TestFindChunkFallback`, 各ロード／生成／更新テスト |

---

## 3. データ構造

### 3.1 Effect

`Effect` は 1 エフェクト分のルート構造である。

| フィールド | 役割 |
|---|---|
| `mainChunk`, `timeline` | type 1 `main` チャンクと type 7 タイムライン |
| `table04`, `table0c` | main チャンク内の補助テーブル |
| `eventTime`, `mainValue` | タイムライン基準時刻・メイン値 |
| `targetScheduleEnabled` (`+0x15`) | ターゲットスケジュール有効フラグ。タイムライン op `0x3C` の条件 |
| `remainingTime` (`+0x1c`) | 次のレコード処理までの残り時間（負値で期限超過を表す） |
| `done` (`+0x20`) | タイムライン終了フラグ（`0x3B`/`0x69` 等で立つ） |
| `file`, `worldContext` | 現在 DAT とワールド／文脈オブジェクト（AltanaView `Effect+0x08` 相当） |
| `fileContext` | 現在のファイル文脈（AltanaView `Effect+0x0c` 相当） |
| `transformRoot` | 変換文脈チェーンのルート（AltanaView `Effect+0x10` 相当。§3.8）。`Effect` 自身が `EffectGroup::runContext`（`group+0x08`）の参照先になる |
| `groups[]`, `groupCount` | 実行中の type 5 グループ |
| `subEffects[]`, `subCount` | タイムライン op `0x03` 等で生成されたサブスケジュール |
| `sounds[]`, `soundCount` | 音イベント要素 |
| `frame` | フレームカウンタ |

所有関係: `Effect` は `groups`・`subEffects`・`sounds` を所有し、
`FreeEffect` で解放する。

### 3.2 EffectGroup

`EffectGroup` は 1 つの type 5 グループの「コンパイル済みデータ」と「実行状態」を併せ持つ。

**静的（コンパイル済み）部分:**

| フィールド | 説明 |
|---|---|
| `chunk` | DAT 内の元 type 5 チャンク（読み取り専用） |
| `payloadCopy`, `payloadSize` | `chunk+0x90..end` の所有コピー |
| `list[4]` | list1〜list4 の先頭ポインタ（`payloadCopy` 内） |
| `runContext` | AltanaView `group+0x08` 相当。生成元の `Effect`（タイムラインオブジェクト）への参照。変換テーブルと `0x72` は `runContext+0x10` 以降の文脈チェーン（§3.8）から参照する |
| `file` | 参照 DAT（共有 DAT 由来の要素は個別に元ファイルを保持） |
| `id`, `depth` | グループ ID、子の再帰深さ |
| `headerFlags` | type 5 ヘッダ `chunk+0x10` の DWORD。bit0-1 で変換テーブル index シフト、bit3 で変換リセット抑止および `f8b0` の粒子先頭変換乗算条件 |
| `durationSec` | 生成時に呼び出し元から渡される持続時間 |
| `spawnPeriodSec`, `spawnCount`, `flag79` | type 5 ヘッダ由来のスポーン設定 |
| `extraBytes`, `particleStride`, `lifetimeSec` | type 1 レコード由来の粒子レイアウト |
| `element` | ElementA/B/C/Ring または NULL |
| `pointTable` | `0x4F` 用 type `0x3E` 点テーブル |
| `overrideTex` | `0x55` 用 type `0x20` テクスチャ |
| `childChunk[256]` | `0x3C/0x44/0x53/0x6A` および list4 `0x01` の解決結果 |
| `followTarget` | 追従対象ポインタ（AltanaView `group+0x1a0`）。スタンドアロンでは NULL |
| `followPosOffset[3]` | `0x45` 用オフセット（AltanaView `group+0x120..0x128`） |
| `followRotAdd[3]` | `0x47` 用回転加算値（AltanaView `group+0x12c..0x134`） |
| `followScaleMul[3]` | `0x49` 用スケール乗算値（AltanaView `group+0x138..0x140`） |

**実行状態:**

| フィールド | 説明 |
|---|---|
| `groupFlags`, `blendFlags` | type 1 / `0x1E` の描画・追従フラグ |
| `anchor[3]` | type 1 の基準位置。行列構築時に `pos` へ加算 |
| `groundValue` | `0x30` / `0x72` により設定される ground 補正値 |
| `transform[16]` | group+0x60 相当のグループ変換 |
| `frameAccum`, `spawnCounter` | 時間・スポーン管理（`+0x50/+0x58` タイマーは §5.2） |
| `dying` | Palladium 側の終了管理用 |
| `noAutoEnd` | AltanaView `+0x5c`。自動終了を抑止（`flag79` / 休眠子） |
| `persistParticles` | AltanaView `+0x5e`。list4 `0x05` による粒子再利用 |
| `transformFromParent` | AltanaView `+0x5d`。list1 `0x11` 初期化をスキップ |
| `particles`, `particleBytes`, `particleCap`, `particleCount`, `spawnBatchCount` | 連続パーティクルバッファと管理情報 |
| `particleState[0x108]`, `hasParticleState` | `0x44`/`0x3C`/`0x25`/list4 `0x01` が子へ渡す親粒子固定部のコピー |
| `children[256]`, `childCount` | 親所有の子グループ |

所有関係: `EffectGroup` は `payloadCopy`、粒子バッファ、エレメント、子グループを所有する。
`FreeGroupData` は子を再帰的に解放する。`chunk` と `pointTable` は DAT バッファへの
非所有参照、`overrideTex` はテクスチャキャッシュへの非所有参照である。

`groupFlags` のビット対応（AltanaView 解析で確定）:

| ビット | 機能 |
|---|---|
| `0x00000001` | `e300` から `f8b0` へ `arg3=1` として渡される（カメラ基底） |
| `0x00000002` | `f8b0` のスケール順を `R*S`（0 なら `S*R`） |
| `0x00000200` | `f8b0` のオイラー式を別式へ |
| `0x000000c0` | `0xc0`: カメラ方向との直交基底、`0x40`: 前フレーム差分による基底、`0x80` 等: 単位行列相当 |
| `0x00001000` | bit12: `ZWRITEENABLE` 有効／無効 |
| `0x00004000` | `f8b0` で `0x45d694` の成分 1,4,6,9 を 0、成分 5 を 1.0 に置換して乗算 |
| `0x00020000` | グループ変換初期化で `0x45d694` を前乗算 |
| `0x00800000` | `f4b0` の粒子先頭 `0x00..0x0F` 更新コピーを抑止（`e650` の生成時コピーには適用されない） |
| `0x01000000` | `0x55` override テクスチャによる 2 パス描画 |
| `0x00100000` | 共有デフォルトテクスチャへ差し替え |
| `0x00200000` | `f8b0` の ground 補正を無効化 |
| 下位ニブル `0xF` | `0xD`: 更新時の `(16,-16,-16)` 分岐、`f8b0` の `group+0x60` 乗算、描画で `ZENABLE` 無効 |

### 3.3 パーティクルレイアウト

パーティクル固定部は 0x108 バイト（`PARTICLE_BASE_BYTES`）、
拡張部は `extraBytes` バイト、1 粒子のストライドは `particleStride = 0x108 + extraBytes`。
任意の粒子は `ParticleAt(group, i)` で、拡張部のチャンネルは
`ParticleExt(particle, ch)` でアクセスする。

| DWORD オフセット | 内容 |
|---|---|
| `0x00..0x0F` | グループ変換コピー。生成時は追従対象 NULL なら複製し、毎フレーム更新時は追従対象 NULL かつ `groupFlags & 0x00800000 == 0` のとき更新する（詳細は §3.8） |
| `0x10..0x1F` | 描画用 4×4 パーティクル行列（描画準備 `FUN_0040e300` 相当の `BuildRenderList` が `BuildParticleMatrix` で構築。`ParticleFrameUpdate` では構築しない） |
| `0x20..0x22` | position（相対座標。生成時は 0、anchor は行列構築時に加算） |
| `0x23..0x25` | rotation XYZ |
| `0x26..0x28` | scale XYZ（既定 1.0） |
| `0x29..0x2C` | color RGBA（float 0..1） |
| `0x2D..0x2E` | UV オフセット U,V |
| `0x2F..0x32` | ElementC 用の重み配列（float[4]）。`EffectElementC` の頂点合成に使う |
| `0x33..0x36` | `0x55` テクスチャ色（RGBA float） |
| `0x37..0x39` | `0x55` テクスチャパラメータ（3 float） |
| `0x3A` | 深度ソート用キー（`FUN_0040e300` が書き込む） |
| `0x3B` | 経過秒（age） |
| `0x3C` | 寿命比（ratio 0..1） |
| `0x3D..0x3F` | 前フレーム位置差分（`dtEff != 0` のとき更新。`BuildParticleMatrix` の `0x40` 分岐でも使用） |
| `0x40` | 所属グループポインタ |
| `0x41` | `group+0x10` の DWORD（元チャンク参照） |
| `0x42..` | 拡張領域（チャンネルベクトル／キーフレームカーソル） |

`PARTICLE_BASE_BYTES` と `P_DW_*` 定数は `palladium.h` で定義する。

### 3.4 チャンネル

```cpp
union ChanWord { DWORD u; float f; const void* p; };
inline ChanWord* ParticleExt(BYTE* particle, int ch)
{
    return ((ChanWord*)particle) + 0x42 + ch;
}
```

- `RecChannel(rec) = (*(DWORD*)rec) >> 13` は DWORD オフセットであり、
  スロット番号ではない。
- ベクトルチャンネルは `ext[ch..ch+2]` の 3 float。
- キーフレームチャンネルは `ext[ch+1]` にキーフレームカーソル（チャンク `+0x10`）を保持する。
- x86 前提で `ChanWord` は 4 バイト。

### 3.5 レコードヘッダ

```cpp
inline int RecType(const BYTE* rec)    { return rec[0]; }
inline int RecLen(const BYTE* rec)     { return (rec[1] & 0x1f) * 4; }
inline int RecChannel(const BYTE* rec) { return (int)(*(const DWORD*)rec >> 13); }
```

- `type == 0` でリスト終端。
- レコード長は DWORD 単位の `rec[1] & 0x1f` に 4 を掛けたバイト数。
- 不正長・範囲外は走査側でスキップしてログを残す。

### 3.6 エレメントクラス階層

```
EffectElement (抽象基底)
 ├─ EffectElementA     textured mesh + indexed vertex groups（2 パス目対応）
 ├─ EffectElementB     LOD mesh
 ├─ EffectElementC     重み付き頂点合成メッシュ
 └─ EffectElementRing  同心リング（kind 0x24）
```

vtable レイアウト（AltanaView のエレメントオブジェクトに対応）:

| vtable オフセット | 役割 | Palladium の対応 |
|---|---|---|
| `+0x00` | デストラクタ | 各クラスのデストラクタ |
| `+0x04` | `ElementCommand(arg)`（list2 `0x3A`） | `EffectElement::ElementCommand` |
| `+0x08` | 1 パス目 Draw | `DrawWithParams` |
| `+0x0c` | 2 パス目 override Draw | ElementA のみ実処理、B/C/Ring は no-op |

共通インターフェース:

```cpp
virtual BOOL Setup(BYTE* chunk) = 0;
virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                            float uvOffU, float uvOffV,
                            IDirect3DTexture9* overrideTex,
                            const float* texColor, const float* texParam) = 0;
virtual BOOL Draw(float t);              // DrawWithParams(NULL, t, m_color, ...)
virtual BOOL ElementCommand(DWORD arg);  // list2 0x3A
virtual BOOL ReleaseChild();
```

- `m_sourceFile` はチャンクを読み込んだ元 DAT を保持し、
  境界チェックを `g_effectFile` 固定参照にしない。
- `EffectElement::m_color` の既定値は `0x80808080`。
- 2 パス目 override 描画は ElementA のみが対応する（ElementB/C/Ring は no-op）。

#### ElementA (`0x1F`) の追加仕様

- テクスチャグループ単位で描画し、頂点色は `FUN_00401f70(粒子色, 頂点色)`、
  UV は `vertex.uv + particle[0x2D/0x2E]`、頂点送りは `cnt * 3`。
- 2 パス目（`DrawOverride` 相当）:
  - FVF `0x152`（`D3DTEXVERTEX`、36 バイト、ストライド 0x24）の動的頂点バッファ。
  - 頂点数は `element+8` の値×`particleCount`×3。
  - `P_DW_TEXPARAM`（`particle[0x37..0x39]`）の 3 float から回転行列を生成する。
  - 基本色は `P_DW_TEXCOLOR`（`particle[0x33..0x36]`）の RGBA から作り、
    アルファは `texA * particleColorA` を 2 倍して `FUN_0044c55c` でバイト化する。
  - 頂点アルファは `min(255, (baseAlpha * vertexAlpha) >> 7)` で飽和する
    （16bit 積が `0x7f80` 以上で `0xFF`）。
  - 回転後の法線を正規化し `+0.5` して UV を生成する。

#### ElementB (`0x21`)

- LOD は `(int)(lodCount * particle[0x3C])` で選択する。
- `count * 6` 頂点 / `count * 2` 三角形で描画する。

#### ElementC (`0x25`)

- FVF `0x142`（24 バイト）の動的頂点バッファを使用する。
- 頂点数は `triangleCount * 3 * particleCount`。
- パーティクルごとに DWORD `0x2F..0x32` の重みを正規化し、
  エレメントの複数頂点位置を重み付き合成する。
- 各頂点はパーティクル行列で `TransformCoord`、色は
  `FUN_00401f70(パーティクル色, 頂点色)`、UV は粒子 UV オフセットを加算する。

#### Ring (`0x24`, `'ring'`)

- `ElementCommand` のペイロード配置:
  - `rec+4..+0xc`: radius 3 float（inner/middle/outer）
  - `rec+0x14..+0x1c`: ringColor 3 DWORD（R/B バイト入れ替え）
  - `rec+0x24`: sides（byte、既定値 8）
- `BuildRingVertices` で FVF `0x42`（XYZ|DIFFUSE、16 バイト）の
  `4*sides + 6` 頂点を三角形ストリップとして生成する。
- パーティクル色は ARGB 化し、アルファを 2 倍して飽和する。
- 3 つの ringColor は `FUN_00401f70(粒子色, ringColor[i])` で乗算される。

### 3.7 グローバル状態

| グローバル | 役割 |
|---|---|
| `g_effectFile`, `g_sharedFile`, `g_sharedReady` | 現在 DAT と共有 DAT |
| `g_pEffect` | 現在のエフェクト |
| `g_schedules`, `g_scheduleCount`, `g_selectedSchedule` | スケジュール一覧と選択中スケジュール |
| `g_texCache`, `g_texCount` | テクスチャキャッシュ |
| `g_pD3DDevice`, `g_bD3DReady` | D3D9 デバイス |

### 3.8 AltanaView 準拠の文脈チェーンと変換テーブル

AltanaView の EffectGroup は `group+0x08` に Effect（タイムライン）オブジェクトへの
参照を持ち、そこから変換テーブル・外部値へアクセスする。Palladium の独自簡略
文脈（`FileContext::chain10` / `chain0c` 等）は変換テーブル参照から廃止し、
AltanaView と同じチェーン関係の構造に置き換える。チャンク解決用の
`RuntimeContext` / `FileContext` は変換テーブル参照には使用しない。

#### 文脈チェーン

| 役割 | AltanaView | Palladium の型／フィールド |
|---|---|---|
| Effect（タイムライン）ルート | `group+0x08` → Effect オブジェクト | `EffectGroup::runContext` → `Effect*` |
| 変換文脈チェーンルート | `Effect+0x10` | `Effect::transformRoot` → `AltanaTransformRoot*` |
| 変換コンテキスト | `transformRoot+0x0c` | `AltanaTransformRoot::transformContext` → `AltanaTransformContext*` |
| テーブル所有者 | `transformContext+0x08` | `AltanaTransformContext::owner` → `AltanaTransformTableOwner*` |
| 変換テーブル | `owner+0x18` | `AltanaTransformTableOwner::entries` (`GroupTransformEntry*`) |
| 外部値ポインタ | `owner+0x1c` | `AltanaTransformTableOwner::externalValue` (`const float*`) |
| スロット行列列 | `transformContext+0x0c` | `AltanaTransformContext::slotsBase` (`BYTE*`) |

参照式:

- 変換テーブル: `entry = entries + index * 0x1a`
- 変換スロット: `slot = (D3DXMATRIX*)(slotsBase + 0x28 + entry.byte0 * 0xa8)`
- `0x72` の外部値: `*externalValue`、`groundValue = rec+4 + (*externalValue) * 0.25`

#### 変換テーブルの供給元（type 0x29 `'tar '` チャンク）

AltanaView の `AltanaTransformRoot`（`Effect+0x10`、vtable `0x451ecc`）は
`FUN_0040a670` が生成し、次の経路で変換テーブルを解決する。

1. `FUN_00408c50` → `FUN_00405950` が対象文脈のロード済みチャンクリストから
   type `0x29` チャンクを検索する（`BL=0x29`）。
2. 見つかった場合: `FUN_00408c00` がそのチャンクをラップし、
   `FUN_00408d60` / `FUN_00408ed0` がスロット列を構築する。
3. 見つからない場合: `FUN_00408b60` のゼロ初期化既定テーブルになる
   （テーブル内容は identity 相当）。

既定対象文脈の実行時メモリで確認した type `0x29` チャンクは
ID `'tar '`、flags `0xe7a9`、`+0x12` の u16 = 93 だった。

| チャンク内オフセット | 内容 |
|---|---|
| `+0x12` | u16 count（観測値 93） |
| `+0x14` | count × 0x1e バイトのエントリ列（スロット初期化用） |
| `+0x18 + count * 0x1e` | 変換テーブル 128 エントリ × 0x1a バイト |
| 変換テーブル + 0xd00 | 外部値 float（観測値 `-1.04f`） |

DAT 依存性:

- 代表的なエフェクト DAT（`10/9`、`10/56`、`11/17`、`10/23`、`11/50`、
  `15/100`、`119/89`）および共有 `ROM\0\0.DAT` には type `0x29` チャンクが
  **存在しない**。
- したがって変換テーブル・スロット・`0x72` 外部値はエフェクト DAT ではなく、
  AltanaView の対象／モデル文脈（`'tar '` チャンク）から供給される。
  同じ対象文脈では全エフェクト DAT が同じテーブル・スロット・外部値を使う。
- カバー範囲: テーブル 128 エントリ（index 0..127）はカタログ上の参照 index
  0..49 を包含し、`'tar '` の count 93 は確認した最大 slotIndex 82 を包含する。

#### 既定コンテキストの初期化

Palladium はゲーム側の人物／対象モデル文脈を持たないため、AltanaView スタンドアロン
実行時の既定対象文脈（`'tar '` チャンク）と同等のデータを組み込み既定コンテキスト
として持つ。

- `LoadEffect` / `SetupMainChunk` で、未設定の `Effect::transformRoot` に
  組み込み `AltanaTransformRoot` / `AltanaTransformContext` /
  `AltanaTransformTableOwner` を接続する。サブスケジュールと子グループは
  親の `transformRoot`（および `worldContext` / `fileContext`）と
  `runContext` を継承する。
- 組み込み変換テーブル: 既定対象文脈の `'tar '` チャンクから取得した 128 エントリ
  （各 0x1a バイト）。Shell が参照する index 21 は
  `slotIndex=0, translation=(0, -0.65, 0)`。
- 組み込みスロット列: `'tar '` チャンクの count 個分（0xa8 バイト刻み）を
  `FUN_00408d60` / `FUN_00408ed0` 相当で構築したもの。index 21 の slotIndex 0 は
  `[0,0,1,0; 0,1,0,0; -1,0,0,0; 0,0,0,1]`（行ベクトル規約）。
- 組み込み外部値: `-1.04f`（`'tar '` チャンクの変換テーブル + 0xd00 の値）。
  Shell の `0x72`（`rec+4=-1.0`）では
  `groundValue = -1.0 + (-1.04) * 0.25 = -1.26` になる。
- 実アプリでは identity・外部値 0 へのフォールバックを行わない。文脈未接続は
  テスト用の防御動作に限り、通常動作では必ず組み込み既定コンテキストを接続する。
- この既定コンテキストは Shell 専用ではなく、同じ AltanaView 対象文脈を使う
  すべてのエフェクト DAT に共通に適用する。

#### チャンク解決用文脈（変換チェーンとは分離）

`ResolveRuntimeChunk` が使う `RuntimeContext` / `FileContext` は、AltanaView
`FUN_0040a830` のワールド文脈配列・ロード済みチャンクリスト専用とし、変換テーブル
参照には使わない。

| フィールド | 説明 |
|---|---|
| `contexts[256]`, `contextCount` | ワールドが保持するファイル文脈配列と件数（AltanaView `world+0x20/+0x24`） |
| `fileContext.chunkList` | ファイル文脈 `+0x0c` が指すチャンクロード済みリスト |
| `chunkList.chunks[]`, `chunkList.count` | チャンク配列（`+0x18`）と件数（`+0x1c`） |

#### 変換テーブルエントリ（`GroupTransformEntry`、0x1a バイト）

| オフセット | 内容 |
|---|---|
| `+0x00` | byte slotIndex（変換スロット index） |
| `+0x0e` | float tx |
| `+0x12` | float ty |
| `+0x16` | float tz |

- index は `group->headerFlags`（type 5 ヘッダ `chunk+0x10`）から求める。
  - `(flags & 3) == 1` なら `(flags >> 4) & 0x3f`
  - それ以外は `(flags >> 10) & 0x3f`
- 合成順（`FUN_0040d790`、`FUN_00408d10` で確認）:
  - `T = D3DXMatrixTranslation(entry+0x0e, entry+0x12, entry+0x16)`
  - `group->transform = D3DXMatrixMultiply(group->transform, T, slot)`（`T * slot`）
  - `(flags & 8) == 0` なら `group->transform` の線形部 12 DWORD
    （`+0x60..+0x8f`）を 0 にし、対角 `+0x60/+0x74/+0x88` を 1.0 に戻す。
    平行移動行 `+0x90..+0x9c` は保持される。
  - `groupFlags & 0x20000` なら
    `group->transform = D3DXMatrixMultiply(group->transform, 0x45d694, group->transform)`
    （`0x45d694 * group->transform` の前乗算）。
- `group+0x5d != 0` または `followTarget != NULL` のときはこの初期化を行わない。

実 DAT での `headerFlags` 分布（`List\Effect\*.csv` のキーから解決した 2,846 ファイル、
type 5 チャンク 53,314 個を走査）:

- `flags & 3`: `2` が 23,009、`1` が 22,473、`0` が 7,365、`3` が 467
- `(flags & 8) != 0`: 1,617 件
- 変換テーブル index（`&3==1` は `>>4 & 0x3f`、それ以外は `>>10 & 0x3f`）は 0..49 に分布。
  上位は index 0（15,587 件）、21（11,345 件）、43（8,992 件）、49（2,513 件）、
  48（2,093 件）。
- Shell `ROM\10\56.DAT` の type 5 チャンク 14 個はすべて
  `flags & 3 == 2`、`flags & 8 == 0`、index = 21。

#### ワールドアニメーション（timeline op `0x05`、type `0x2B`）— Palladium エンジン対象外

> **Palladium のチャンネルエフェクトエンジンでは type `0x2B` を実装・表示しない。**
> type `0x2B` は `D:\projects\ModelTest` 側で扱う。以下は AltanaView 側の参考構造であり、
> Palladium エンジンの op `0x05` は時刻送りのみとする。

AltanaView は type `0x2B` の 3 文字 ID チャンクからワールドアニメーションを生成し、
ワールドの 10 スロットへ登録する。

| 構造体 | フィールド |
|---|---|
| `WorldAnimation` | `+0x08 fileContext`、`+0x0c u16(chunk+0x12)`、`+0x10 u16(chunk+0x14)`（件数）、`+0x14 DWORD(chunk+0x16)`、`+0x18 chunk+0x1a`、`+0x1c = (count < 3) ? 0 : ((count-1)/field14) * 0.033333335` |
| `WorldActionSlot`（0x10 バイト） | `object`、`reserved`、`duration`（`param4` または object+0x1c）、`param5` |
| `WorldContext` | `+0x2c` に 10 スロット、`+0xd5` / `+0xd9` の状態セレクタ、`+0xe0` アクティブフラグ |

vtable `0x451f04` の主なエントリ:

- `+0x00/0x04/0x08/0x1c/0x20/0x34`: デストラクタ
- `+0x0c/0x14/0x28/0x2c/0x38/0x3c`: `return 0`
- `+0x10/0x24`: `return 1`
- `+0x18`: `0x408960`（リソース解放系、`FUN_004085d0` 呼び出し）
- `+0x30`: `0x407f20`（描画／レンダーステート操作）
  - `this+0x2c == 0` なら即 return。
  - `this+0x24`（無ければグローバル `0x45d510`）の vtable `+0x14` を呼ぶ。
  - `CreateStateBlock` で状態を保存し、`D3DTS_VIEW = 0x45d614`、
    `D3DTS_PROJECTION = 0x45d594`、`SetLight(0, 0x45d710)` を設定して復元する。
  - `this+0x20/+0x24/+0x2c` の厳密な型と type `0x2B` データ解釈は未解析だが、
    Palladium エンジンでは対象外。

登録手順（AltanaView `FUN_0040ab60` / `FUN_0040afe0` / `FUN_00409060` 相当）:

1. type `0x2B` チャンクの 3 文字 ID が一致するものを現在文脈／追加文脈から探す。
2. チャンク 4 バイト目（`'0'`〜`'9'`）をスロット番号（0..9）とし、未使用なら
   `WorldAnimation` を生成して `world+0x2c + slot*0x10` に格納する。
3. `world+0xd5` / `world+0xd9` に応じて追加スロットへ登録し、
   `FUN_0040aec0` 相当の適用処理を行う。
4. `world+0x2c` の 10 スロットを走査して不要スロットを解放し、
   `world+0xe0` にアクティブ有無を設定する。

### 3.9 追従対象（FollowTarget）

AltanaView の `group+0x1a0` は追従対象ポインタであり、非 NULL のときだけ
list2 `0x45/0x47/0x49` が実行される。Palladium ではスタンドアロン時に NULL 固定とする。

| 構造体 | フィールド |
|---|---|
| `FollowTarget` | `pos[3]`（AltanaView `target+0x1ac..0x1b4`） |
| `EffectGroup` 側 | `followTarget`、`followPosOffset[3]`（`+0x120..0x128`）、`followRotAdd[3]`（`+0x12c..0x134`）、`followScaleMul[3]`（`+0x138..0x140`） |

`0x45`/`0x47`/`0x49` の詳細式は §5.3 を参照。

### 3.10 描画用 RenderList

AltanaView `FUN_0040e300` が構築する描画順リスト。Palladium でも同等の構造を用意する。

| フィールド | 説明 |
|---|---|
| `particles` (`+0x00`) | 粒子ポインタ配列 |
| `count` (`+0x04`) | 登録件数 |
| `capacity` (`+0x08`) | 配列容量。不足時は最低 4、その後 2 倍に拡張 |

- `group->element` が NULL なら何もしない（`FUN_0040e300`）。
- 可視条件（alpha > 0、scale のいずれかの成分が非 0、ratio < 1）を満たす粒子だけを登録する。
- 深度キーは `depth = dot(particleMatrix.translation, cameraForward)`。
  `cameraForward` は AltanaView `0x45d6ec..0x45d6f4`。
- キーは `particle[0x3A]` に保存し、`RenderList` へ**降順**で二分探索挿入する。
  挿入時は配列の後方を `memmove` でずらす。
- `DrawEffectGroup` は `RenderList` の順に描画する。

---

## 4. 主要関数インターフェース

| 関数 | シグネチャ | 責務 |
|---|---|---|
| `FindChunkFallback` | `DATHEAD* FindChunkFallback(FFXIFile* primary, DWORD id, int type, FFXIFile** usedFile)` | 現在 DAT → 共有 DAT の順でチャンクを探し、使用ファイルを返す |
| `ResolveRuntimeChunk` | `bool ResolveRuntimeChunk(RuntimeContext* w, DWORD id, int type, FileContext** outCtx, BYTE** outChunk)` | ロード済みファイル文脈とチャンク一覧から ID・種別一致を検索する（`0x40a830` 相当） |
| `InitGroupTransform` | `void InitGroupTransform(EffectGroup* g)` | list1 `0x11` と AltanaView 準拠文脈チェーンの変換テーブルから `group+0x60` を初期化する |
| `GetAltanaTransformEntry` | `GroupTransformEntry* GetAltanaTransformEntry(EffectGroup* g, int index)` | `runContext`（Effect）→ `transformRoot` → `transformContext` → `owner` → `entries` から `index * 0x1a` のエントリを返す |
| `GetAltanaSlotMatrix` | `const D3DXMATRIX* GetAltanaSlotMatrix(EffectGroup* g, BYTE slotIndex)` | `transformContext->slotsBase + 0x28 + slotIndex * 0xa8` の変換スロット行列を返す |
| `GetAltanaExternalValue` | `float GetAltanaExternalValue(EffectGroup* g)` | `owner->externalValue` が指す float を返す（`0x72` 用。既定 `-1.04f`） |
| `InitAltanaDefaultContext` | `void InitAltanaDefaultContext(Effect* e)` | AltanaView 既定の変換テーブル・スロット列・外部値を `Effect::transformRoot` に接続する |
| `LoadEffectGroup` | `BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id)` | type 5 チャンクをロードし、所有コピー・ヘッダ・参照・エレメントを構築する |
| `ParseEffectGroupChunk` | `BOOL ParseEffectGroupChunk(EffectGroup* g, BYTE* chunk)` | グループチャンクの解析と参照解決 |
| `CreateEffectGroup` | `void CreateEffectGroup(Effect* e, int duration, int id)` | タイムライン op `0x02` から type 5 グループを生成し `e->groups` へ追加する |
| `CreateChildGroupFromChunk` | `EffectGroup* CreateChildGroupFromChunk(EffectGroup* parent, BYTE* chunk, float durationOverride, bool dormant)` | 子グループを parent 所有で生成する。`dormant` で `noAutoEnd` と `transformFromParent` を設定する |
| `ChooseDefaultSchedule` | `void ChooseDefaultSchedule(void)` | `main` 優先で既定スケジュールを決める |
| `EvalKeyframe` | `void EvalKeyframe(ChanWord* cursor, float* dest, float oldRatio, float newRatio, float factor)` | AltanaView `FUN_0040f820` 相当のキーフレーム評価 |
| `SpawnParticle` | `void SpawnParticle(EffectGroup* g)` | list2 を走査して 1 粒子を生成し、生成末尾で `ParticleFrameUpdate` 相当の初回更新を行う |
| `ParticleFrameUpdate` | `BOOL ParticleFrameUpdate(EffectGroup* g, BYTE* p, float dt)` | 寿命処理と list3 を適用し、生存フラグを返す |
| `BuildParticleMatrix` | `void BuildParticleMatrix(EffectGroup* g, BYTE* p, bool arg3, bool arg4)` | 粒子の描画用 4×4 行列を構築する |
| `HandleParticleExpiry` | `void HandleParticleExpiry(EffectGroup* g, BYTE* p, float overrunDt)` | list4 `0x01` 子の起動と list4 `0x05` の粒子リセットを行う |
| `SyncChildTransform` | `void SyncChildTransform(EffectGroup* child, const float parentTransform[16])` | 子変換を親粒子行列から設定する |
| `GroupUpdate` | `void GroupUpdate(EffectGroup* g, float dt)` | グループ更新（既存粒子→期限切れ→スポーン→子） |
| `UpdateEffectFrame` | `BOOL UpdateEffectFrame(Effect* e)` | type 7 タイムラインのレコード処理と時間管理 |
| `ApplyWorldAction` | `void ApplyWorldAction(Effect* e, int param, const char name[3], int param3, float param4, float param5)` | 参考: AltanaView op `0x05` のワールドアニメーション登録・適用（`0x40ab60` 相当）。Palladium エンジンでは対象外（時刻送りのみ） |
| `RegisterWorldAnimation` | `bool RegisterWorldAnimation(FileContext* ctx, const char name[3], int param3, float param4, float param5, WorldActionSlot slotMap[10])` | 参考: type `0x2B` チャンク検索・スロット登録（`0x40afe0` 相当）。Palladium エンジンでは実装しない |
| `CreateWorldAnimation` | `WorldAnimation* CreateWorldAnimation(FileContext* ctx, BYTE* chunk)` | 参考: `WorldAnimation` 生成（`0x409060` 相当）。Palladium エンジンでは実装しない（ModelTest 側） |
| `DrawEffectGroup` | `BOOL DrawEffectGroup(EffectGroup* g)` | 描画ステート設定、粒子ループ、2パス描画 |
| `DrawEffectFrame` | `BOOL DrawEffectFrame(Effect* e)` | エフェクトの全グループ／サブエフェクトを描画する |
| `EffectElement::DrawWithParams` | `BOOL (const D3DMATRIX*, float, DWORD, float, float, IDirect3DTexture9*, const float*, const float*)` | 粒子単位の行列・色・UV・上書きテクスチャで描画する |

補助:

- `MulColor255`: パーティクル色乗算 `min(255, (a*b)>>7)`。
- `MulColor128`: `EffectElementRing` 用の色乗算。
- `BuildRingVertices`: リング要素の頂点列生成。
- `CopyParticleStateToGroup`: 親粒子固定部 0x42 DWORD を子の `particleState` へコピーする。
  AltanaView の `0x25` は子 transform を変更しないため、transform ミラーの要否を分離する。
- `SpawnChildBatch`: 子グループへ `spawnBatchCount` 個を生成し、`FUN_0040e600` 相当で起動する。
- `DrawGroupParticles`: 各粒子の行列・色・UV を読んで `DrawWithParams` を呼ぶ。
- `GetCameraBasisAndEye`: 実行時ビュー行列からカメラ基底と eye を取得する（§6.2）。
- `BuildGroupTransform`: 変換テーブルエントリ（`D3DXMatrixTranslation`）と
  `transformContext->slotsBase` のスロット行列、`groupFlags & 0x20000` の固定行列を合成する。
- `InitAltanaDefaultContext`: 組み込み既定テーブル（128 エントリ）、スロット列
  （先頭 0x28 バイト + 0xa8 バイト刻み）、外部値 `-1.04f` を接続する。

---

## 5. 制御フロー

### 5.1 エフェクトのロード

```
LoadEffect
  ├─ 現在 DAT を開く
  ├─ EnumerateSchedules（type 7 タイムライン列挙）
  ├─ ChooseDefaultSchedule（main 優先）
  ├─ テクスチャチャンク（type 0x20）登録
  ├─ FindMainChunk / SetupMainChunk
  ├─ InitAltanaDefaultContext（Effect::transformRoot に既定変換文脈を接続）
  └─ メインループから UpdateEffectFrame を実行
       ├─ op 0x02 → CreateEffectGroup → LoadEffectGroup
       │                              ├─ payloadCopy 作成
       │                              ├─ list1〜4 参照解決
       │                              └─ エレメント / 子グループ生成
       └─ op 0x03 → サブスケジュール生成
```

スケジュール選択:

- `k`/`m` のエフェクト切替とパネル選択時は `g_selectedSchedule[0]` をクリアし、
  新しいエフェクトで `ChooseDefaultSchedule`（`main` 優先）を実行する。
- AltanaView.ini の `Schedule=0`（`main`）に対応する。

グループコンパイル時の主な処理（AltanaView `FUN_0040d790` 相当）:

- list2 type 1: `groupFlags`、`anchor`、`extraBytes`、`particleStride`、`lifetimeSec`、
  エレメント生成（kind `0x0B/0x0E/0x1D/0x3D/0x24`）
- list2 `0x1E`: `blendFlags`
- キーフレームバインド: type `0x19` の `chunk+0x10` を `rec+8` に格納
- `0x3A`: エレメントの `ElementCommand` を呼ぶ（AltanaView は `(*(element->vtable+4))(rec+4)` を NULL チェックなしで呼ぶ。Palladium は防御のため NULL 時はスキップ）
- `0x4F`: type `0x3E` 点テーブル解決（現在 DAT → 共有 DAT）
- `0x55`: type `0x20` テクスチャ登録
- `0x30` / `0x72`: `groundValue` 設定（`0x72` は `owner->externalValue` の float×0.25 を加算。
  既定コンテキストでは `-1.0 + (-1.04)×0.25 = -1.26`）
- `0x3C`: 休眠子グループ生成（`+0x58=-4.0`, `+0x5c=1`, `+0x5d=1`）
- `0x44` / `0x53` / `0x6A`: 子チャンクポインタ解決
- list4 `0x01`: 休眠子グループ生成（`+0x58=-4.0`, `+0x5c=1`, `+0x5d=1`）、
  list4 `0x05`: `persistParticles = true`
- 末尾（`group+0x5d == 0 && followTarget == NULL` のときだけ）:
  `runContext`（Effect）→ `transformRoot` → `transformContext` → `owner` の
  文脈チェーン（§3.8）から `entry = entries + index * 0x1a` と
  `slot = (D3DXMATRIX*)(slotsBase + 0x28 + entry.byte0 * 0xa8)` を取り、
  `T = Translation(entry+0x0e/+0x12/+0x16)`、`group->transform = T * slot` とする。
  `(headerFlags & 8)==0` なら線形部を消して平行移動だけ残す。
  `groupFlags & 0x20000` なら `0x45d694 * group->transform` を前乗算する。
  既定コンテキスト（`InitAltanaDefaultContext`）では Shell の index 21 が
  `T=(0,-0.65,0)`、slot 0 は既知の回転行列、bit3=0 のため線形部は消去され
  `group->transform` は `(0,-0.65,0)` の平行移動になる。

### 5.2 グループ更新（`GroupUpdate`）

```
GroupUpdate(g, dt)
  ├─ list1 0x11 (rec+4 != 0) なら変換初期化
  │    (groupFlags & 0xF == 0xD のときは
  │     group->transform = Scaling(16,-16,-16) * 0x45d654 の専用分岐)
  ├─ 既存粒子 i = 0..particleCount-1:
  │    alive = ParticleFrameUpdate(g, p, dt)
  │    if !alive:
  │       HandleParticleExpiry(g, p, overrun)
  │       if !g->persistParticles: 削除予定に追加
  ├─ 削除予定をまとめて 1 回 memmove で詰める
  ├─ g->spawnTimer (+0x50) -= dt
  ├─ while 0 <= +0x58 && +0x50 < +0x58:
  │    spawnDt = +0x58 - +0x50
  │    spawnBatchCount 回 SpawnParticle(g)（末尾で初回更新）
  │    if (+0x5c == 0 || +0x54 <= +0x58) +0x58 -= +0x54
  │    else +0x50 = +0x54 + +0x50
  ├─ 終了条件: !noAutoEnd && particleCount == 0 && +0x50 < 0
  └─ 子グループへ GroupUpdate(child, dt) を再帰実行
```

### 5.3 パーティクル生成（`SpawnParticle`）

```
SpawnParticle(g)
  ├─ 粒子バッファをゼロ初期化、scale = 1.0
  ├─ 追従対象 NULL なら particle[0x00..0x0F] = group->transform
  │    （生成時コピーは 0x800000 で抑止されない。0x800000 は f4b0 の
  │      毎フレーム更新コピーのみ抑止する）
  ├─ particle[0x40] = g, particle[0x41] = g+0x10 の DWORD（元チャンク参照）
  ├─ list2 を RecType/RecLen で走査し、型ごとの初期化を適用
  │    0x06: 球面配置（radius/yaw/pitch）
  │    0x07: rad=rec+8+Rand01()*rec+4、yaw/pitch、R=Rz(rec+0x18)*Ry(rec+0x1c)、
  │           v=(cos(pitch)cos(yaw)*rec+0xc, sin(pitch)*rec+0x10,
  │              cos(pitch)sin(yaw)*rec+0x14)*rad、pos += TransformNormal(v,R)
  │    0x1F: 螺旋配置。angle = rec+0x2c==0 ? Rand01()*2π :
  │           spawnCounter*2π/(rec+0x2c+1)、range = rec+0x20 + uniform(-rec+0x24,+rec+0x24)、
  │           rec+0x28==1 && (groupFlags & 0xc)!=0xc なら R *= 0x45d694
  │    0x3C: 子へ粒子固定部をコピーし FUN_0040e600(child, spawnDt)
  │    0x31: ext[ch..ch+2] += Rand01() * rec+4
  │    0x32: AltanaView も処理しない（読み飛ばす）
  │    0x44: 子を生成し f8b0 は呼ばない。子+0x5d は 0 のまま、子+0x5c = parent+0x5e、
  │          粒子固定部 0x42 DWORD を子+0xa0 へコピー。
  │          子+0x60 は子のロード時の変換テーブル結果のまま
  │    0x53/0x6A: 子を生成し +0x5d=1、f8b0(parent, child+0x60,
  │              arg3=(type==0x6A), arg4=0)、子 +0x5c = parent+0x5e
  │              （0x53 は arg3=0、0x6A は arg3=1 でカメラ基底を掛ける）
  │    0x45/0x47/0x49: followTarget != NULL のときだけ実行
  │              0x45: pos = group+0x120..128 + target+0x1ac..1b4
  │                    （0xD は直接代入、他は変換結果を D3DXMatrixTranslation で
  │                      particle[0x00..0x0F] へ）
  │              0x47: rot += group+0x12c..134
  │              0x49: scale *= group+0x138..140
  │    0x4F: 点テーブルから (spawnCounter % count + 2)*0x10 の XYZ を pos に加算
  │    0x55: TEXPARAM(0x37..0x39)=rec+4/+8/+0xc、
  │           TEXCOLOR(0x33..0x36)=rec+0x20..+0x23 の各バイト/255
  │    0x67: pos = -ext[ch] * lifetimeSec * 60
  │    キーフレームバインド（0x21–0x2F/0x33–0x36/0x59–0x5B）は
  │      ext[ch+1] を順に上書きするため、同一チャンネルは後勝ち
  ├─ spawnCounter++
  └─ ParticleFrameUpdate(g, particle, spawnDt) で初回更新
```

### 5.4 パーティクル毎フレーム更新（`ParticleFrameUpdate`）

```
ParticleFrameUpdate(g, p, dt)
  ├─ followTarget == NULL && !(groupFlags & 0x00800000) なら
  │    p[0x00..0x0F] = group->transform を再コピー
  ├─ oldAge = p[0x3B], newAge = oldAge + dt
  ├─ lifetime == 0 または newAge < lifetime:
  │    alive = 1, ratio = (lifetime == 0) ? 0 : newAge / lifetime, dtEff = dt
  │  それ以外:
  │    alive = 0, ratio = 1.0,
  │    dtEff = (lifetime <= oldAge) ? 0 : lifetime - oldAge
  ├─ dtEff != 0 なら oldPos を p[0x3D..0x3F] に退避
  ├─ fdt = dtEff * 60.0f
  ├─ list3 を走査:
  │    0x02/05/08: チャンネル×fdt を pos/rot/scale へ加算
  │    0x03/06/09: チャンネルへ値×fdt を加算
  │    0x0F–0x21: EvalKeyframe で p[type+0x11] へ（回転 0x12–0x14 は factor π）
  │    0x25: 親固定部を子の状態へコピー（子 transform は変更しない）
  │    0x27/28: UV += 値×fdt
  │    0x2C: チャンネル *= 値^fdt
  │    0x35–0x37: EvalKeyframe で p[type+2]（0x37–0x39）、factor 1
  │    0x33/0x46: 子の変換を BuildParticleMatrix で更新
  │                （0x33 は arg3=0、0x46 は arg3=1、arg4=0。結果は child+0x60。
  │                 子ポインタ NULL なら何もしない）
  ├─ dtEff != 0 なら p[0x3D..0x3F] = pos - oldPos
  ├─ p[0x3B] = newAge, p[0x3C] = ratio
  └─ return alive
```

`ParticleFrameUpdate` は粒子自身の描画行列を構築しない。`BuildParticleMatrix` を
呼ぶのは `0x33/0x46` の子変換更新のみである。粒子自身の行列は §5.6 の
RenderList 構築（`FUN_0040e300` 相当）で
`BuildParticleMatrix(g, p, arg3=groupFlags&1, arg4=1)` により `particle+0x40` に
構築される。AltanaView `FUN_0040f4b0` も粒子自身の描画行列は作らない。

### 5.5 期限切れフロー

```
HandleParticleExpiry(g, p, overrun)
  ├─ overrun = p[0x3B] - g->lifetimeSec
  ├─ list4 0x01 子がある:
  │    子の +0xa0 へ粒子固定部 0x42 DWORD をコピー
  │    SpawnChildBatch(child, overrun)（AltanaView FUN_0040e600）
  ├─ g->persistParticles:
  │    p[0x3C] = 0, p[0x3B] = 0
  │    回転 0x23..0x25 -= 整数部(rot/2π) * 2π（整数部は FUN_0044c55c で取得）
  │    UV 0x2D/0x2E -= 整数部
  │    list2 のキーフレームバインド（0x21–0x2F/0x33–0x36/0x59–0x5B）を走査し
  │      ext[ch+1] に rec+8 のキーフレーム先頭を再設定
  │    ParticleFrameUpdate(g, p, overrun)
  └─ 呼び出し元 GroupUpdate が persistParticles でない粒子を削除
```

### 5.6 描画フロー

```
DrawEffectGroup(g)
  ├─ blendFlags に応じたブレンドステート:
  │    bit1: BLENDOP = ADD / REVSUBTRACT
  │    bit2: DESTBLEND = ONE / INVSRCALPHA
  │    既定: SRCALPHA / ONE
  ├─ groupFlags に応じた描画ステート:
  │    bit12 (0x1000): ZWRITEENABLE 有効／無効
  │    下位ニブル 0xD: ZENABLE 無効。それ以外は ZENABLE 有効
  │    CULLMODE は変更しない
  │    0x100000: 共有デフォルトテクスチャへ差し替え
  ├─ RenderList 構築（FUN_0040e300 相当、描画前に 1 回）:
  │    group->element == NULL なら何もしない
  │    可視粒子（alpha > 0、scale のいずれかの成分が非 0、ratio < 1）について
  │      BuildParticleMatrix(g, p, arg3 = groupFlags & 1, arg4 = 1)
  │      depth = dot(M[3][0..2], cameraForward 0x45d6ec..0x45d6f4)
  │      particle[0x3A] = depth
  │      RenderList へ depth 降順で挿入（二分探索、配列は 2 倍拡張）
  ├─ カメラ設定:
  │    D3DTS_VIEW / D3DTS_PROJECTION は AltanaView 互換の RH 行列（§6.3）
  │    D3DTS_WORLD は単位行列のまま
  └─ RenderList の順に各粒子を描画:
       粒子行列 particle+0x40 は e300 で構築済みのものを使用
       色・UV オフセットはキーフレーム更新済みの粒子フィールドから計算
       エレメントは頂点位置を CPU で TransformCoord(vertex, particleMatrix)
       して world 座標に変換してから提出する
       element->DrawWithParams(&particleMatrix, ratio, colorMul, uvU, uvV, NULL, NULL, NULL)
       if (groupFlags & 0x01000000) && overrideTex && element が ElementA:
         ALPHABLENDENABLE=1, DESTBLEND=ONE, ZWRITEENABLE=FALSE, ZENABLE=FALSE で
         DrawWithParams(..., overrideTex, texColor, texParam)
  └─ 描画後: レンダーステート・状態を復元
```

### 5.7 タイムライン（`UpdateEffectFrame`）

```
UpdateEffectFrame(e)
  ├─ 終了フラグ(e+0x20) != 0 なら即 return
  ├─ 残り時間(e+0x1c) -= dt
  ├─ 残り時間 < 0 の間、レコードを読み:
  │    rec = cursor(e+0x18); op = rec[0]; op == 0 なら return
  │    lenBytes = (rec[1] & 0x1f) * 4
  │    delta = u16(rec+4) / 60
  │    durationArg = u16(rec+6) / 60
  │    op 処理:
  │      0x02: 現在の文脈キーから type 5 を解決
  │            SpawnGroup(world, chunk, durationArg)
  │            → ワールドのグループリストへ登録
  │            → group vtable+4(ロード)
  │            → group vtable+0xc(-残り時間) で catch-up
  │      0x3F: rec+0x10 の DWORD を type 5 ID として現在の文脈から解決
  │            → 以降は 0x02 と同じ
  │      0x03: type 7 を現在文脈→共有文脈の順で解決
  │            CreateSubSchedule(world, chunk, parent=0)
  │            → 登録・vtable+4・vtable+0xc(-残り時間)
  │      0x3B: rec+8 の DWORD を type 7 ID として共有文脈から解決
  │            CreateSubSchedule(world, chunk, parent=this)
  │            → 登録・vtable+4・vtable+0xc(-残り時間)
  │            → e+0x1c = 0, e+0x20 = 1（現在のタイムライン終了）
  │      0x57: rec+8 の DWORD を type 7 ID として
  │            ResolveRuntimeChunk(id, 7, &fileCtx, &chunk) で
  │            ワールド全体の文脈から解決
  │            → 見つかれば CreateSubSchedule(world, chunk, parent=0)
  │              （現在のタイムラインは終了しない）
  │      0x3C: targetScheduleEnabled(world+0x15) が非 0 のときだけ
  │            parent=this のサブスケジュール生成後に現在を終了
  │      0x05: 特殊アクション。type 0x2B は Palladium エンジン対象外
  │            （ModelTest 側で扱う）なので時刻送りのみ
  │      0x3D: 後続の 0x3E まで読み飛ばし（0x3E 自体に個別処理はない）
  │      0x69: type 0 まで読み飛ばして終了
  │      音イベント 0x0A/0x0B/0x4A/0x53/0x60
  │      その他: 個別処理なし
  │    残り時間 += delta
  │    cursor += lenBytes
  │    （残り時間 < 0 の間、次のレコードへ）
  └─ 生成直後: 残り時間の負値（-残り時間）を dt として
       グループ／サブスケジュールを 1 回 catch-up 更新

CreateSubSchedule(world, chunk, parentTimeline)
  ├─ 0x24 バイトのサブスケジュールオブジェクトを確保
  ├─ vtable 0x451e2c を設定
  ├─ 親タイムライン／ワールド文脈／チャンク参照を保持
  ├─ 親タイムラインの +0x2c から開始時刻（frames/60）を計算
  ├─ 親タイムラインの +0x24 からレコードカーソルを設定
  ├─ remaining = 0, finished = 0
  ├─ ワールドのサブスケジュールリストへ登録
  └─ vtable+4（初期化）→ vtable+0xc(-残り時間) で catch-up
```

### 5.8 キーフレーム（`EvalKeyframe`）

```
EvalKeyframe(cursor, dest, oldRatio, newRatio, factor)
  if cursor == NULL || cursor->p == NULL || dest == NULL ||
     oldRatio == newRatio: return
  curVal = *dest
  prevTime = oldRatio
  nextTime = pair1.time
  nextVal = factor * pair1.value
  while newRatio > nextTime:
      curVal = nextVal
      prevTime = nextTime
      次のキーへ進む（cursor += 8 バイト）
      nextTime = 次キー time
      nextVal = factor * 次キー value
  if nextTime == prevTime: *dest = nextVal
  else: *dest = (newRatio - prevTime) * (nextVal - curVal)
                 / (nextTime - prevTime) + curVal
```

#### キーフレームから粒子行列・エレメントへの対応

AltanaView では、キーフレーム補間 `FUN_0040f820` 自体は行列を作らず、
`FUN_0040f4b0` の list3 処理で粒子スカラーフィールドへ書き込む。
その値が `FUN_0040e300` の描画準備で `FUN_0040f8b0` に渡され、
`D3DXMATRIX` に変換されてエフェクトモデルへ適用される。

| キーフレーム更新型 | 書き込み先 (DWORD) | 粒子フィールド | 変換後の用途 |
|---|---|---|---|
| `0x0F/0x10/0x11` | `0x20/0x21/0x22` | `pos.x/y/z` | `anchor+pos` → `P_world` |
| `0x12/0x13/0x14` | `0x23/0x24/0x25` | `rot.x/y/z`（factor π） | `R = Rz*Ry*Rx` |
| `0x15/0x16/0x17` | `0x26/0x27/0x28` | `scale.x/y/z` | `S = Scaling` → `S*R` / `R*S` |
| `0x18/0x19/0x1A/0x1B` | `0x29/0x2A/0x2B/0x2C` | `color.r/g/b/a` | 描画色・可視判定 |
| `0x1C/0x1D` | `0x2D/0x2E` | `uv.u/v` | 頂点 UV オフセット |
| `0x1E–0x21` | `0x2F–0x32` | ElementC 重み | 頂点位置の重み付き合成 |
| `0x35/0x36/0x37` | `0x37/0x38/0x39` | `texParam` | ElementA 2 パス目の回転行列 |

処理順序:

1. `FUN_0040f4b0` が list3 のキーフレーム更新（`0x0F–0x21`、`0x35–0x37`）を実行し、
   `particle[type+0x11]`（または `0x35–0x37` は `particle[type+2]`）へ補間値を書く。
   `FUN_0040f4b0` 内の `FUN_0040f8b0` 呼び出しは `0x33/0x46` の子グループ行列更新だけで、
   粒子自身の描画行列はここでは作らない。
2. `FUN_0040e300` が可視粒子ごとに
   `FUN_0040f8b0(group, particle, particle+0x40, arg3=groupFlags&1, arg4=1)`
   を呼び、キーフレーム更新後の `pos/rot/scale` から `D3DXMATRIX` を構築する。
   `R = Rz(rot.z) * Ry(rot.y) * Rx(rot.x)`、`S = Scaling(scale)`、
   `local = (groupFlags & 2) ? R*S : S*R`。
   `P_world = TransformCoord(anchor+pos, particle[0x00..0x0F])` を計算し、
   カメラ基底・ground 補正を適用して `particle+0x40` に書き込む。
3. `FUN_0040e460` のグループ描画が、粒子行列 `particle+0x40` を使って
   エレメントの vtable+8（ElementA/B/C/Ring の Draw）を呼ぶ。
   各エレメントは頂点位置を
   `D3DXVec3TransformCoord(vertex, particle+0x40)` で CPU 変換し、
   `D3DTS_WORLD` は単位行列のまま固定機能の view/projection へ渡す。
4. キーフレーム値から行列への変換は `FUN_0040f8b0`（§6.1）が担当するため、
   `EvalKeyframe` の補間結果を直接 `D3DXMATRIX` として扱ってはならない。
   粒子行列は「キーフレームで更新されたスカラーフィールド」を入力として
   `e300 → f8b0 → element draw` の順で生成・適用される。

Shell でキーフレームが駆動する主な行列要素（AltanaView 構造設計書 §3.5）:

- `m3rz` → `0x14` → `rot.z`（回転行列 `Rz`）
- `m3sx`/`m2sx`/`p3sx` → `0x15/0x16` → `scale.x/y`（スケール行列 `S`）
- `s0rx` → `0x35` → `texParam`（ElementA 2 パス目の `particleMatrix*view*RotationYawPitchRoll`）
- `m1ca`/`m0ca`/`h0ca`/`b1ca`/`b0ca`/`s0ca`/`p3ca`/`t1ca`/`y0ca` → アルファ（可視判定・描画色）
- `b0sv` → `0x1D` → `uv.v`（UV オフセット）
- `m0cr`/`m0cg`/`y0cr` → 色成分（描画色）

---

## 6. 行列・座標設計

### 6.1 AltanaView の行列構築（目標仕様）

呼び出し元: `FUN_0040e300` は可視粒子ごとに
`FUN_0040f8b0(group, particle, particle+0x40, arg3=groupFlags&1, arg4=1)` を呼ぶ。
`FUN_0040f4b0` は `0x33/0x46` の子グループ変換更新でのみ `FUN_0040f8b0` を呼び、
粒子自身の描画行列は構築しない。入力は §5.8 のキーフレームで更新された
粒子スカラーフィールド（`pos/rot/scale`）である。

`FUN_0040f8b0(particle, group, out, arg3, arg4)`:

使用フィールド:

- particle: `pos` (byte `+0x80..0x88` = DWORD `0x20..0x22`)、
  `rot` (`+0x8c..0x94` = DWORD `0x23..0x25`)、
  `scale` (`+0x98..0xa0` = DWORD `0x26..0x28`)、
  グループ変換コピー (`+0x00..0x3f` = DWORD `0x00..0x0F`)、
  前フレーム位置差分 (`+0xf4..0xfc` = DWORD `0x3D..0x3F`)
- group: `groupFlags` (`+0x1a8`)、`anchor` (`+0x1ac..0x1b4`)、
  `groundValue` (`+0x1d0`)、`headerFlags` (`+0x48` の bit3)、`transform` (`+0x60`)

処理:

1. 回転 `R`:
   - `groupFlags & 0x200 == 0`: `Rz(rot.z) * Ry(rot.y) * Rx(rot.x)`。
   - `groupFlags & 0x200 != 0`: 別のオイラー式（`z` 回転行列と `y` 回転行列を
     先に組み、スケールとの積算順を `groupFlags & 2` で選ぶ）。
2. スケール `S` を作り、`groupFlags & 2` なら `R * S`、それ以外は `S * R`。
3. `T = anchor + pos`。
4. `groupFlags & 0xF == 0xD`:
   `out.translation = T` を設定し、`out = out * group+0x60` を実行して
   そのまま return する（カメラ基底・ground 補正を通らない）。
5. `T = anchor + pos` を点として
   `P_world = TransformCoord(T, particle[0x00..0x0F])` を計算する。
   `TransformCoord` は w=1 の点変換なので粒子行列の平行移動成分も含み、
   `P_world = T * M_linear + M_translation` となる。
   `V = normalize(cameraEye - P_world)`、`len = |cameraEye - P_world|` とする。
6. カメラ／ビルボード分岐:
   - `groupFlags & 0x4000`:
     `0x45d694` をローカル行列へコピーし、成分 1,4,6,9 を 0、成分 5 を 1.0 に
     置換して乗算する。他の `0xc0` 分岐は通らない。
   - `groupFlags & 0xc0 == 0`:
     - `arg3 != 0`: `0x45d694` を乗算。
     - `arg3 == 0 && (headerFlags & 8) != 0`: 粒子先頭
       `particle[0x00..0x0F]` を乗算。
     - それ以外: 何もしない。
   - `groupFlags & 0xc0 == 0xc0`:
     `V` と定数 0 軸（`0x4518bc = 0.0f`）から外積・正規化で正規直交基底を構成する。
   - `groupFlags & 0xc0 == 0x40`:
     前フレーム位置差分 `particle[0x3D..0x3F]` は方向ベクトルとして
     `TransformNormal(delta, particle[0x00..0x0F])` で変換し正規化する。
     `TransformNormal` は w=0 なので平行移動成分を無視し線形部だけを適用する。
     `groupFlags & 1` が立っていれば `V` との外積、
     立っていなければ定数 0 軸との外積で正規直交基底を構成する。
   - その他（`0x80` 等）: 単位行列相当を乗算する。
7. `out.translation = P_world` を設定する（`anchor + pos` ではない）。
8. ground 補正（`arg4 != 0 && !(groupFlags & 0x200000)`）:
   - `g = group+0x1d0`、`factor = (len + g) / len`。
   - `out = D3DXMatrixScaling(factor, factor, factor) * out` を左から乗算する
     （`D3DXMatrixMultiply(out, scale, out)`。平行移動行は `P_world` のまま）。
   - `out.translation -= g * (cameraEye - P_world) / len`。

`TransformCoord` と `TransformNormal` の使い分け:
- `TransformCoord(out, v, M)`: 位置ベクトル `(v,1)` を変換する。
  `v * M_linear + M_translation`（必要なら w で除算）。平行移動を含む。
  `anchor+pos`、追従対象の点、`0x45` の変換結果、ElementC 頂点など。
- `TransformNormal(out, v, M)`: 方向ベクトル `(v,0)` を変換する。
  `v * M_linear` のみで平行移動を含まない。
  list2 `0x07`/`0x1F` のオフセットベクトル、`0x40` の前フレーム位置差分など。

実行時のカメラ定数は `0x45d694`（正規化回転行列）、
`0x45d6e0 = (2.253, -1.490, 0.679)`、`0x45d6ec = (-0.9388, 0.2017, -0.2792)`。

### 6.2 Palladium への写像

- AltanaView は D3D9 固定機能パイプラインを使い、`0x45d594` を
  `D3DTS_PROJECTION`、`0x45d614` を `D3DTS_VIEW` に設定する。
  取得した実行時行列は RH（右辺系）の透視射影・ビュー行列で、以下の値を持つ
  （AltanaView 構造設計書 §2.6）。
  - projection: `fovY = 1.0 rad`、`aspect = 1.21875`、`near = 0.125`、`far = 64`、
    `_34 = -1`、`_33 = -1.001957`、`_43 = -0.125245`
  - view: eye `(2.252995, -1.49013, 0.678575)`、
    forward `(-0.938802, 0.20173, -0.279194)`。
- カメラ基底 `0x45d694` は実行時行列で `B * V = diag(1,-1,-1)`、すなわち
  **`B = diag(1,-1,-1) * V^T`** である。単純な転置ではなく Y/Z の符号反転を含む。
  Palladium のビルボード基底はこの符号反転を含めて AltanaView と一致させる。
- `0x45d654` は view の逆行列（camera-to-world）である。
  `0xD` 分岐の `Scaling(16,-16,-16) * 0x45d654` は GPU の view と相殺され、
  カメラ位置・回転に依存しない **view 空間（画面空間）描画**になる。
- ground 補正のカメラ位置は view の逆行列の平行移動成分（eye）を使う。
- 目標とする Palladium のカメラは、AltanaView と同じ RH の view / projection
  （または数学的に等価な行列）を `D3DTS_VIEW` / `D3DTS_PROJECTION` に設定し、
  FOV・aspect・near/far・eye/forward を一致させる。
  固定の LH カメラや 4:3 固定 aspect のままでは画面位置・大きさ・奥行きが一致しない。
- `BuildParticleMatrix(g, p, arg3, arg4)` が上記の回転・スケール・
  `P_world = TransformCoord(anchor+pos, particleMatrix)`・カメラ基底・ground 補正を実装する。
  - 入力は §5.8 のキーフレームで更新された `pos/rot/scale` フィールドで、
    描画準備 `FUN_0040e300` から `arg3 = groupFlags & 1`、`arg4 = 1` で呼ばれる。
    `ParticleFrameUpdate` は粒子自身の描画行列を構築しない。
  - 位置・頂点は `D3DXVec3TransformCoord`（w=1、平行移動を含む）。
  - 方向ベクトル（`0x40` の前フレーム差分など）は `D3DXVec3TransformNormal`
    （w=0、線形部のみ）を使う。
  - `out.translation` には `anchor+pos` ではなく `P_world` を設定する。
- グループ変換 `group+0x60` の合成:
  - ロード（`0x40d790`）と list1 `0x11`（`0x40e580` / `0x408d10`）:
    `group->transform = Translation(entry) * TransformSlot(entry.byte0)`。
    `(headerFlags & 8)==0` なら線形部を消して平行移動だけ残す。
    `groupFlags & 0x20000` なら `0x45d694 * group->transform` を前乗算。
  - 更新（`0x40e0b0`）の下位ニブル `0xD`:
    `group->transform = Scaling(16,-16,-16) * 0x45d654`。
  - `BuildParticleMatrix` の `0x4000` / `arg3` / `headerFlags & 8` / 下位ニブル `0xD`
    分岐は §6.1 の順序で適用する。
- 子グループ変換:
  - `0x53`/`0x6A` は生成時、`0x33`/`0x46` は更新時に
    `BuildParticleMatrix(parent, child+0x60, arg3=(type==0x6A or 0x46), arg4=0)` を
    実行して子の `transform` を親粒子から作り直す。`arg3=0` はカメラ基底なし、
    `arg3=1` は `0x45d694` を乗算する。
  - `0x44` は `BuildParticleMatrix` を呼ばない。子はロード時の変換テーブル結果を
    `child+0x60` に持ち、`child+0x5d=0`、`child+0x5c = parent+0x5e`、
    `child+0xa0` に親粒子固定部 0x108 バイトを保持する。
  - カメラ基底の二重適用はない。`BuildParticleMatrix` の線形部は
    「粒子行列を掛ける分岐」と「カメラ基底を掛ける分岐」が排他であり、
    親行列は `P_world = TransformCoord(anchor+pos, particleMatrix)` で
    1 回だけ座標に適用される。

### 6.3 DX9 3D 描画パイプライン（AltanaView 準拠・目標設計）

Palladium を「3D 描画」にするため、AltanaView と同じ D3D9 固定機能
パイプラインを採用する。座標変換・深度・描画順を GPU 任せの 2D 合成にせず、
以下の 3D パイプラインを明示的に構成する。

#### 1. デバイスと頂点形式

- Direct3D 9 固定機能 T&L（シェーダ不使用）。
- 頂点は FVF 付き動的 VB または `DrawPrimitiveUP` で提出する。
  - ElementA: FVF `0x152`（`XYZ | NORMAL | DIFFUSE | TEX1`、36 バイト）。
  - ElementC: 24 バイトの `SimpleVertex`（`XYZ | DIFFUSE | TEX1`）。
  - Ring: FVF `0x42`（`XYZ | DIFFUSE`、16 バイト）の三角形ストリップ。
- 描画前後で `CreateStateBlock` によりデバイス状態を保存・復元する。
- AltanaView は固定機能ライト `0x45d710`（`D3DLIGHT9`）を `SetLight(0, ...)` で設定し、
  `D3DTS_VIEW` / `D3DTS_PROJECTION` と併せて描画後に復元する。Palladium も同等に
  固定機能 T&L のライトを設定する。

#### 2. カメラ（view / projection / viewport）

- `D3DTS_VIEW` と `D3DTS_PROJECTION` に AltanaView 互換の行列を設定する。
  - projection は RH 透視射影: `fovY = 1.0 rad`、`aspect = 1.21875`（取得時）、
    `near = 0.125`、`far = 64`、`_34 = -1`。
  - view は RH ビュー: eye `(2.252995, -1.49013, 0.678575)`、
    forward `(-0.938802, 0.20173, -0.279194)`。
  - aspect は AltanaView の取得値または同じ画面比率を使う。
- `D3DTS_WORLD` は粒子ごとに設定しない（単位行列のまま）。
- 影・深度用のカメラ前方向は view から取得した `forward` を使う。

#### 3. 頂点変換（CPU world → GPU view/projection）

- 粒子の world 変換は CPU で行う。
  各頂点位置に `D3DXVec3TransformCoord(vertex, particleMatrix)` を適用し、
  world 座標を得てから固定機能パイプラインへ渡す。
- GPU は `world = identity` のまま `view` → `projection` を適用する。
  これにより AltanaView と同じ変換順序・同じ depth 値になる。
- 方向ベクトル（法線・`0x40` の前フレーム差分）は
  `D3DXVec3TransformNormal`（平行移動を含めない）を使う。
- ElementA 2 パス目は
  `particleMatrix * view(0x45d614) * RotationYawPitchRoll(TEXPARAM)` を
  合成した行列で法線を view 空間へ変換し、正規化して `+0.5` を加えた UV を作る。

#### 4. エレメント別の頂点生成

- **ElementA**: 1 パス目は頂点位置を `TransformCoord`、法線 0、色は
  `粒子色 × 頂点色`、UV は `頂点UV + 粒子UVオフセット`。
  2 パス目は上記の view を含む法線行列で UV を生成する。
- **ElementB**: LOD `(int)(lodCount * ratio)` を選び、位置を `TransformCoord`。
- **ElementC**: `particle[0x2F..0x32]` の重みを正規化して複数頂点位置を
  重み付き合成し、`TransformCoord` で world 座標へ変換する（A/B の寿命比補間ではない）。
- **Ring**: `sides` / `radius[3]` / `ringColor[3]` からリング頂点を作り、
  `TransformCoord` で world 座標へ変換する。

#### 5. 深度ソート・描画ステート

- 描画前に `FUN_0040e300` 相当で RenderList を構築する（`element == NULL` なら何もしない）。
  - 可視条件: `alpha > 0`、scale のいずれかの成分が非 0、ratio `< 1`。
  - 深度キー: `dot(particleMatrix.M[3][0..2], cameraForward)`。
  - 深度キー降順で RenderList に挿入し、その順で描画する。
- グループごとに AltanaView と同じ描画ステートを設定する。
  - `ZENABLE = (groupFlags & 0xF) != 0xD`
  - `ZWRITEENABLE = (groupFlags & 0x1000) != 0`
  - `blendFlags`: `BLENDOP` を bit1 で `ADD`/`REVSUBTRACT`、
    `DESTBLEND` を bit2 で `ONE`/`INVSRCALPHA`、`SRCBLEND = SRCALPHA`
  - カリング、テクスチャステージ、フィルタ設定。
- 2 パス目（`groupFlags & 0x01000000` かつ override テクスチャ）は
  `ALPHABLENDENABLE = TRUE`、`DESTBLEND = ONE`、`ZWRITEENABLE = FALSE`、
  `ZENABLE = FALSE` で再描画する（ElementA のみ実処理、B/C/Ring は no-op）。

#### 6. 座標系の帰結

- ビルボード: 粒子行列に `B = diag(1,-1,-1) * V^T` を右乗算すると、
  GPU の view 適用後に `local * B * V = local * diag(1,-1,-1)` となり、
  カメラ回転が相殺されたカメラ空間ビルボードになる。
- 下位ニブル `0xD`: `Scaling(16,-16,-16) * view^{-1}` を使うため、
  view 適用後に画面空間へ落ちる。深度・カメラ位置に依存しない描画になる。

### 6.4 現行 Palladium 実装との差分（要修正）

設計（本節）と現行コードの差分は以下であり、コード変更は別途実施する。

| 項目 | 現行 Palladium の状態 | 目標 |
|---|---|---|
| カメラ | `d3d_gfx.cpp` で LH の `LookAtLH` / `PerspectiveFovLH`、固定 FOV 45°・aspect 4:3・near 1・far 20・eye `(0,0.05,-5)` | AltanaView の RH view/projection と同等の行列、FOV 1.0 rad、aspect 1.21875、near 0.125、far 64、eye/forward を一致 |
| カメラ基底 | view 回転の単純コピー（Y/Z 符号反転なし） | `B = diag(1,-1,-1) * V^T` |
| world 変換 | ElementA/B/C は `D3DTS_WORLD` に粒子行列を設定、Ring は CPU 変換＋identity と混在 | 全エレメントで CPU `TransformCoord` → GPU view/projection、`D3DTS_WORLD` は identity |
| 粒子行列 | `g->transform * local` を左合成し、`anchor+pos` をそのまま translation に使用 | `P_world = TransformCoord(anchor+pos, particleMatrix)`、`out.translation = P_world`、分岐順は §6.1 |
| ElementC | A/B の寿命比補間 | `particle[0x2F..0x32]` の重み付き合成＋CPU world 変換 |
| 深度順 | グループ順に描画、RenderList なし | `FUN_0040e300` 相当の深度降順 RenderList |
| Z ステート | `RenderFrame` で `ZENABLE = FALSE` 固定 | グループの `groupFlags` に従う `ZENABLE` / `ZWRITEENABLE` |
| ElementA 2 パス | view 行列を含まない法線変換 | `particleMatrix * view * RotationYawPitchRoll(TEXPARAM)` |

### 6.5 未確定点

- 行列合成・カメラ基底の写像・子変換の構造は §6.1〜§6.3 で確定した。
  残るのは実行時の表示一致確認（§9 の検証手順）のみ。

---

## 7. 所有権・ライフサイクル

| オブジェクト | 所有元 | 解放タイミング |
|---|---|---|
| `FFXIFile` (`pdat`) | `g_effectFile` / `g_sharedFile` | 再読み込み・終了時 |
| `EffectGroup::payloadCopy` | グループ自身 | `FreeGroupData` |
| 粒子バッファ | グループ自身 | `FreeGroupData` |
| エレメント | グループ自身 | `FreeGroupData` |
| 子グループ | 親グループ | `FreeGroupData` の再帰解放 |
| `Effect::groups` / `subEffects` / `sounds` | `Effect` | `FreeEffect` |
| テクスチャ | `g_texCache` | キャッシュ管理・終了時 |

- 子グループは親の `GroupUpdate` から同じ `dt` で再帰更新する。
- スケジュール終了後はグループを即解放せず保持し、エフェクト再読み込み時に解放する。
- 子の完了時解放は AltanaView の `+0x5e`／`noAutoEnd` の扱いに従う。
- 上限: パーティクル 1024/グループ、子 256/親、再帰深さ 8。
  超過時は追加をスキップし 1 回ログを出す。
- 単一スレッド（Win32 メッセージループ）で更新・描画するため、
  グループ／粒子バッファへの並行アクセスはない。

---

## 8. エラー処理・防御

- レコード走査は `RecLen` が 0、またはチャンク範囲を超える場合に中断／スキップし、
  `DebugPrintf` / `LogAppend` で記録する。
- 参照チャンク未解決（キーフレーム、点テーブル、テクスチャ、子グループ）は
  NULL のまま保持し、使用時にスキップする。
- list2 type 1 の未知 kind、list2/list3 の未知 type は 1 回だけログを出して読み飛ばす。
- `EvalKeyframe` は区間幅 0 を `nextVal` 採用で防御する。
- `EvalKeyframe` と `ParticleFrameUpdate` は NULL ポインタをガードする。
- テクスチャチャンクは既存キャッシュ経由で読み込み、元 DAT の境界チェックには
  `m_sourceFile` の `pdat`/`dwSize` を使う。
- `persistParticles` / `noAutoEnd` / `transformFromParent` により、
  AltanaView と同等の「自動終了しない」「粒子を再利用する」「変換初期化をスキップする」
  挙動を表現する。

---

## 9. テスト構成

| テスト群 | 対象 |
|---|---|
| キーフレーム | pair0 ベース、初回補間、ループ、回転 π 倍、NULL・同値ガード |
| チャンク解決 | 現在 DAT 優先、共有 DAT フォールバック |
| ロード | `LoadEffectGroup`、list1〜4 解決、`0x3C`/`0x44`/`0x53`/`0x6A`、list4 `0x01`/`0x05`、`0x3A`、壊れたレコード |
| 生成 | `SpawnParticle` の各 list2 型、`0x06`、`0x1F`、`0x4F`、`0x55`、`0x67`、子生成、`0x800000` 継承 |
| 更新 | `ParticleFrameUpdate` の list3 と寿命、キーフレーム、UV、指数スケール、位置差分、子変換 |
| 行列 | `BuildParticleMatrix` の回転順、alt Euler、スケール順、anchor+pos、グループ変換合成、ground 補正 |
| グループ | `GroupUpdate` の更新順・タイマー・スポーン・子更新・終了条件 |
| 子グループ | `0x3C`/list4 `0x01` 子の起動、list4 `0x05` 再利用、子変換、上限・解放 |

外部検証:

- `tools\verify_window.ps1` — 起動・タイトル・生存・終了
- `tools\verify_panel.ps1` — パネル操作
- `.superpowers/sdd/.../capture/capture.ps1` — AltanaView の撮影
- `.superpowers/sdd/.../capture/capture_palladium_sync.ps1` — Palladium の同刻撮影

---

## 10. 未解決課題の分類

AltanaView の解析状況と Palladium の実装状況を分離して記録する。
「AltanaView の構造が未解析」と「Palladium の実装・検証が未完了」を混在させない。

### 10.1 AltanaView 解析上の未確定

- 構造上の未確定はなし。
  - 汎用チャンネルエフェクトエンジンに必要な AltanaView 側の構造・条件・式は
    §2〜§6 で確定済み。
  - type `0x2B`（WorldAnimation）は Palladium エンジン対象外
    （`D:\projects\ModelTest` 側で扱う）。
  - カタログ件数（`0x55` 324 件、op `0x03` 13,103 件）は入力データ照合の残数であり、
    コード分岐の未解析ではない。
  - AltanaView 既定文脈の変換テーブル（entry 21: `(0,-0.65,0)`）、スロット、
    `0x72` 外部値（`-1.04f`）は実行時メモリで確認済み。供給元は対象文脈の
    type `0x29` `'tar '` チャンクで、代表的なエフェクト DAT と共有 `0.DAT` には
    type `0x29` が無いことを確認済み（§3.8）。
  - 残るのは `0xc0`/`0x40` 基底の表示上の軸符号、Shell 同刻画像など
    表示上の確認のみ（AltanaView 構造設計書 §7.1）。

### 10.2 Palladium 実装待ち（設計は確定済み）

1. **フラグ分岐の実装**: `groupFlags & 0xc0`、下位ニブル `0xD`、`0x4000`、
   `headerFlags & 8` の各分岐（AltanaView 側の条件は解析済み）。
2. **タイムライン catch-up**: `Effect+0x1c` の負の残り時間を渡す実装。
3. **ElementC 補間**: `particle[0x2F..0x32]` の重みによる重み付き頂点合成への置き換え。
4. **AltanaView 準拠文脈チェーンの接続**: `EffectGroup::runContext` → `Effect` →
   `transformRoot`（`+0x10`）→ `transformContext`（`+0x0c`）→ `owner`（`+0x08`）→
   `entries`（`+0x18`）/`externalValue`（`+0x1c`）、`slotsBase`（`+0x0c`）を接続し、
   `FUN_0040d790` / `FUN_00408d10` の `T * TransformSlot`、`headerFlags` bit3、
   `groupFlags & 0x20000` 前乗算、`0x72` 外部値を実行する。既定値は §3.8。
5. **`0x07` の spawn 配置**: AltanaView の式は解析済みだが、Shell 未使用のため
   Palladium での実装・実機比較が未実施。
6. **DX9 3D 描画パイプライン**: 目標設計は §6.3、現行コードとの差分は §6.4。
   カメラ行列（RH view/projection）、CPU world 変換、固定機能頂点提出、
   深度ソート、Z ステートの実装が未完了。

### 10.3 Palladium 設計判断（実装前に決める）

1. **`0x72` 外部項**: AltanaView 既定文脈の `owner->externalValue`（既定 `-1.04f`）を
   使用する。`groundValue = rec+4 + (*externalValue) * 0.25`。
2. **`FollowTarget` 非 NULL 時の挙動**: `0x45/0x47/0x49` の式は解析済みだが、
   スタンドアロンでは追従対象が存在しない。NULL 固定／no-op でよいか。
3. **AltanaView 準拠文脈の所有権**: 組み込み既定 `AltanaTransformRoot` /
   `AltanaTransformContext` / `AltanaTransformTableOwner` と組み込みデータは
   プロセス寿命の静的データとして保持し、`Effect` は参照のみ持つ。
   サブスケジュール／子グループは `Effect::transformRoot` / `EffectGroup::runContext`
   を継承する。旧 `RuntimeContext` / `FileContext` はチャンク解決専用に分離する。

### 10.4 実機検証待ち（設計上の未解決ではない）

1. **Shell 画像比較**: UI 遅延・スケジュール既定値修正後の手順で再撮影し、
   ベースラインを更新する。
2. **`0xc0`/`0x40` 基底の表示上の軸符号**: コード上の外積・列順は確定済み。
   AltanaView 実機画像で最終確認する。
3. **ring の実機比較**: AltanaView との画像比較が必要。

### 10.5 旧 §10 から整理済み

- **`0x3C`/list4 `0x01` 子の追従**: List 構造＋`particleState` で表現し、
  起動タイミングは F-09 と §5.3〜§5.5 で定義済み。
- **タイムライン op 詳細**: `0x3F/0x3B/0x57` は §5.7 と AltanaView 構造設計書 §4.1 で確定。
- **WorldAnimation / op `0x05`**: type `0x2B` は Palladium エンジン対象外。
- **Shell `mah2` のキーフレームチャンネル**: list2 `0x2B` は ch3（`m0cg`）、
  `0x2D` は ch0（`m0ca`）で同一チャンネル重複は存在しない
  （AltanaView 構造設計書 §7.2・56.DAT 実データ確認）。

---

## 11. 設計書トレーサビリティ

| 元設計書 | 機能設計書 | 構造設計書 |
|---|---|---|
| §5.1 全体像 | §1 | §1, §2 |
| §5.2 レコード共通ヘルパ | F-03, F-04, F-05 | §3.5 |
| §5.3 データ構造 | F-04, F-05, F-08 | §3.1–3.4, §7 |
| §5.4 ロード／コンパイル | F-02, F-03, F-09 | §5.1, §4, §7 |
| §5.5 パーティクル生成 | F-04 | §5.3 |
| §5.6 毎フレーム更新 | F-05–F-07, F-13 | §5.4, §5.5, §5.8, §6 |
| §5.7 グループ更新 | F-08, F-09 | §5.2, §7 |
| §5.8 描画 | F-10, F-11, F-14 | §5.6, §3.6, §4, §6.3–§6.4 |
| §5.9 タイムライン | F-01, F-12 | §5.7, §3.7 |
| §5.10 ファイル別変更点 | — | §2, §4 |
| §6 検証 | §7 | §9 |
| §8 未決事項 | §8 | §10 |
