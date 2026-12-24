# Palladium 汎用チャンネルエフェクトエンジン設計（B案）

- 日付: 2026-12-24
- 対象: `D:\projects\Palladium`（Win32 / C++ / Direct3D 9）
- 参考: `AltanaView.exe`（UPX展開版で解析。元ファイルは未変更）
  - 展開版: `D:\tool\AltanaView-unpacked\AltanaView.exe`（SHA-256 `b5494a7c…`）
  - 展開ツール: `D:\tool\rea-tools\upx\upx-5.3.1-win64\upx.exe`
- 検証データ: `ROM\10\56.DAT`（ホワイトマジック「シェル」、`WhiteMagic.csv` の `10/56,Shell`）
- 全リスト走査（2026-12-24 追加）: `List\Effect\*.csv` 26本・ユニークキー 3,304 件
  （DAT 存在 3,226 / 欠損 78）、type 5 グループ 53,314 個、type 7 タイムライン 23,519 個。
  設計の対応型だけで全レコードが収まるグループは 60.5%
  （Palladium の `effect_renew.txt` 663 キーでは 78.7%）。

## 1. 意図

Palladium は ffxitool5 互換の固定マッピング方式でエフェクトを描画しており、
Shell(10/56) の主要部分は描けるが、AltanaView と比較すると取りこぼしがある。

AltanaView は FFXI エフェクト DAT の type 5 グループを

- list2: パーティクル生成時のパラメータ設定・キーフレームバインディング
- list3: 毎フレームの属性更新コマンド（チャンネル評価）
- list4: 初期化時の子グループ関連付け（`0x01`）と終了フラグ（`0x05`）

という汎用プログラムとして解釈している。本設計はこの方式（B案）を Palladium に導入し、
特定エフェクト向けの場当たり対応ではなく、DAT の記述どおりに動作するエンジンへ置き換える。

対応範囲は **AltanaView と同等** とする。AltanaView が初期化・粒子生成・毎フレーム更新・
タイムラインで個別処理するレコード型はすべて実装し、AltanaView が個別処理しない型は
同じく無視する（1 回だけログ）。

## 2. 目標 / 非目標 / 反目標

### 目標
1. Shell(10/56) で AltanaView と遜色ない見た目になること。
   - 特に `mah3 → mah2` の子グループ生成(list2 `0x6A`)
   - `s1pt` 点テーブルによる位置オフセット(list2 `0x4F`)
   - `kori` テクスチャによる2パス描画(list2 `0x55` + type1フラグ `0x01000000`)
   - `0x3B` 回転、`0x59`+list3 `0x35` 回転キーフレーム
   - list3 のキーフレーム補間・指数減衰・ランダム加算など
   - `0x72` の基準値、`0x45` 系の追従（追従対象なしのスタンドアロンではスキップ）
2. キーフレーム曲線（type 0x19）とパーティクル属性のバインドを、
   レコード種別の固定表ではなく「チャンネル」経由の汎用機構として扱う。
3. チャンク解決に共有 DAT（`ROM\0\0.DAT` 相当）のフォールバックを復活させる。
4. 既存の UI・パネル・スケジュール選択・サウンド・テクスチャキャッシュは維持する。
5. AltanaView が個別処理する全レコード型（list1〜list4・タイムライン op・エレメント kind）を
   実装対象とする（AltanaView 同等スコープ）。

### 非目標
- エフェクトパネル等の UI 変更。
- AltanaView が個別処理しないレコード型（新しめの FFXI データに多い）の独自解釈による実装。
- ffxitool5 のバグ挙動・クラッシュ再現。
- 音声エンジン（ADPCM/DirectSound）の再設計。
- `effect_renew.txt` / `effect.txt` の読み込み方式の変更。
- 他タブ（PC/NPC/モーション等）への波及。

### 反目標（これをやったら失敗）
- 既存の `tools/verify_window.ps1` / `tools/verify_panel.ps1` が通らなくなる
  （タイトル・起動・終了・パネル動作のリグレッション）。
- 読み込んだ DAT バッファを直接書き換えて破壊する
  （AltanaView はグループチャンクをコピーしてからレコードを書き換える）。
- 新しい外部ライブラリやデバッグ専用依存を持ち込む。
- Shell の既存の描画（緑のシェル）自体が消える。

## 3. 制約

- MSVC 2022 / Win32 x86 / Direct3D 9 / DirectSound 8。`build.bat` と `.vcxproj` の構成を維持。
- 描画ループは 33ms 周期で `UpdateEffectFrame` を 2 回呼ぶ現行方式を維持。
- パーティクルは最大 1024/グループ（現行 `MAX_GROUP_PARTICLES`）。連続バッファのまま扱う。
- レコードは DAT 内の 16 バイト境界チャンクを指す生ポインタではなく、
  グループごとの所有コピー（またはオフセット）で管理し、寿命と再ロード安全性を保つ。
- 乱数は既存の `rand()` / `Rand01()` をそのまま使う（分布は AltanaView と同等を目標、
  乱数消費順の完全一致は保証しない）。

## 4. 検討した方式

### A案: 固定マッピングのまま不足レコード種別を個別追加（却下）
- 長所: 変更が小さく、既存の検証済み挙動を壊しにくい。
- 短所: list2/list3 の汎用性を活かせず、Shell 以外の DAT で再び漏れが出る。
  list3 の意味論（チャンネル参照・補間・子生成）を再現できない。

### B案: 汎用チャンネル方式へ移行（**採用**）
- 長所: AltanaView と同じ解釈になり、任意の DAT・list3 の組み合わせに対応できる。
  Shell の未実装要素も同時に解消する。
- 短所: `effect_data.cpp` / `effect_runtime.cpp` / `effect_elements.cpp` に
  まとまった変更が必要。乱数順や描画詳細の差分検証に手間がかかる。

### C案: AltanaView のエフェクト・サブシステムをそのまま移植（却下）
- 長所: 挙動一致の近道に見える。
- 短所: AltanaView のオブジェクトモデルは UI・D3D ラッパ・独自アロケータと密結合で、
  Palladium の既存パネル・サウンド・D3D9 構成と二重化する。保守性が悪い。

## 5. 設計

### 5.1 全体像

```
[palladium_main.cpp]
  LoadEffect -> EnumerateSchedules -> FindMainChunk(Effect)
                   |
[effect_data.cpp]  v
  Effect / EffectGroup のロード・コンパイル（参照解決・子グループ生成）
                   |
[effect_runtime.cpp] v
  UpdateEffectFrame -> GroupUpdate -> SpawnParticles / ParticleFrameUpdate
  DrawEffectFrame   -> GroupDraw    -> 各パーティクルの描画
                   |
[effect_elements.cpp] v
  EffectElementA/B/C: パーティクル行列・色・UV・テクスチャ上書きで描画
```

AltanaView の対応関数（解析用リファレンス）:
- グループ生成・初期化: `FUN_0040d5a0` (0x40d5a0), `FUN_0040d790` (0x40d790)
- グループ更新: `FUN_0040e0b0` (0x40e0b0)
- パーティクル生成時初期化: `FUN_0040e650` (0x40e650)
- 毎フレームの list3 評価: `FUN_0040f4b0` (0x40f4b0)
- キーフレーム補間: `FUN_0040f820` (0x40f820)
- グループ描画/レンダーステート: `FUN_0040e460` (0x40e460)
- エレメント描画: type 0x1F = `FUN_0040bb80`, type 0x21 = `FUN_0040c4e0`
- タイムライン更新: `FUN_004103d0` (0x4103d0)

### 5.2 レコード共通ヘルパ

list1〜list4 のレコードは先頭 32bit が次の形式（AltanaView 実測と一致）:

```
bits  0..7 : type
bits  8..12: このレコードの長さ（DWORD 単位、`rec[1] & 0x1f`）
bits 13..31: チャンネルオフセット（パーティクル拡張領域の先頭からの DWORD オフセット）
```

- `RecLen(rec) = (rec[1] & 0x1f) * 4` バイト。`type == 0` でリスト終端。
- `RecChannel(rec) = (*(uint32_t*)rec) >> 13`（DWORD オフセット。スロット番号ではない）
- 長さ 0 やファイル範囲外を指すレコードは読み飛ばしてログに残す（クラッシュさせない）。

### 5.3 データ構造

#### EffectGroup（`palladium.h`）

```cpp
struct EffectGroup {
    // チャンク本体（DAT 内、読み取り専用）
    BYTE* chunk;            // type 5 チャンク先頭
    // レコード列を安全に書き換えるための所有コピー（chunk+0x90..end）
    BYTE* payloadCopy;
    DWORD payloadSize;
    BYTE* list[4];          // list1..list4（payloadCopy 内のポインタ）
    // グループヘッダ由来
    float durationSec;      // タイムライン short arg / 60
    float spawnPeriodSec;   // (u16(chunk+0x76)+1) / 60
    int   spawnCount;       // chunk[0x78] + 1
    bool  flag79;           // chunk[0x79] == 0x10
    // パーティクル状態レイアウト
    int   extraBytes;       // list2 type1 rec[0x20] & 0xff
    int   particleStride;   // 0x108 + extraBytes
    float lifetimeSec;      // u16(rec+0x22) / 60
    // 解決済み参照
    EffectElement* element; // kind 0x0B/0x0E/0x1D
    void*  pointTable;      // type 0x3E (0x4F 用)
    void*  overrideTex;     // type 0x20 (0x55 用)
    BYTE*  childChunk[256]; // 0x3C/0x44/0x53/0x6A 解決結果の補助
    // 実行状態
    DWORD  groupFlags;      // type1 rec+4（描画ステート・追従フラグ）
    DWORD  blendFlags;      // 0x1E rec+4
    float  anchor[3];       // type1 rec+0x14..0x1C
    float  groundValue;     // 0x30 / 0x72 の結果（group+0x1d0）
    float  transform[16];   // group+0x60 相当（4x4）
    float  frameAccum;      // タイマー類（現行 curFrame から移行）
    int    spawnCounter;    // group+0x1c4 相当
    bool   dying;           // group+0x5e 相当
    // パーティクル（連続バッファ）
    BYTE*  particles;       // particleCount * particleStride
    int    particleBytes;
    int    particleCap;
    int    spawnBatchCount; // 1回のスポーンで作る数（group+0x4c）
    // 子グループ
    EffectGroup* children[MAX_EFFECT_CHILDREN];
    int childCount;
};
```

パーティクルの固定部は AltanaView と同一の DWORD 配置を採用する:
- 0x10..0x1F: パーティクル変換行列（4x4）
- 0x20..0x22: position (float xyz)
- 0x23..0x25: rotation (float xyz)
- 0x26..0x28: scale (float xyz、既定 1.0)
- 0x29..0x2C: color R,G,B,A (float 0..1)
- 0x2D..0x2E: UV オフセット U,V
- 0x33..0x36: 0x55 テクスチャ色パラメータ
- 0x37..0x39: 0x55 テクスチャパラメータ
- 0x3B: 経過秒、0x3C: 寿命比 0..1
- 0x40: group ポインタ、0x41: グループ ID
- 0x42..: 拡張領域。`RecChannel` が示す DWORD オフセットでアクセスする。
  - ベクトルチャンネル: 連続 3 float（`ext[ch..ch+2]`）
  - キーフレームチャンネル: `ext[ch+1]` にキーフレームカーソル（現在位置ポインタ）
    ※ AltanaView は 32bit ポインタをそのまま格納する。Palladium では
      `union ChanWord { uint32_t u; float f; const void* p; }` を用意し、
      x86 前提で 4 バイトに収める（型安全のためポインタはこの union 経由）。

### 5.4 グループのロード／コンパイル（`effect_data.cpp`）

`LoadEffectGroup` を「チャンク取得 → 所有コピー作成 → 参照解決」の3段に変更。

1. `FindChunk(id, 5)` で type 5 チャンクを取得。無ければ失敗。
2. `payloadCopy = chunk + 0x90 .. chunk + chunkSize` をコピーし、
   `list[0..3]` を `chunk+0x80..0x8C` のオフセットから `payloadCopy` 基準に読み替えて設定する
   （AltanaView `FUN_0040d5a0` と同じく 0x90 を引いて再配置）。
3. list2 と list4 を走査し、参照IDを解決してコピー側の `rec+8` 等へポインタを書き込む:
   - type 1: エレメント生成用レコード（AltanaView `FUN_0040d790`）。
     - `groupFlags = *(DWORD*)(rec+4)`、`anchor = rec+0x14..0x1C`、
       `extraBytes = rec[0x20] & 0xff`、`particleStride = 0x108 + extraBytes`、
       `lifetimeSec = u16(rec+0x22)/60` を保存。
     - `id = *(DWORD*)(rec+0x0C)`、`kind = rec[0x21]` で分岐:
       - `0x0B` → type 0x1F（ElementA）
       - `0x0E` → type 0x21（ElementB）
       - `0x1D` → type 0x25（ElementC）
       - `0x3D` → サウンド（type 0x3D、既存 `SpawnSoundElement` 相当）
       - `id == 'dist'` かつ `0x22` → エレメント無し（AltanaView もオブジェクトを作らない）
       - `id == 'ring'` かつ `0x24` → AltanaView は専用オブジェクト（0x24 バイト、
         vtable `0x451e5c`）を生成する。挙動は未解析のため実装時に解析して対応する
         （カタログで 269 件）。
       - それ以外の kind（`0x57` nulp、`0x01`、`0x23`、`0x2C`、`0x39`、`0x47`、`0x5A`、
         `0x5C` など）→ エレメント無し（AltanaView も要素オブジェクトを作らない）。
         1 回だけログを出して継続する。
     - エレメントチャンクは現在 DAT → 共有 DAT の順で探索。
   - type 0x1E: `blendFlags = *(DWORD*)(rec+4)`（描画のブレンド設定）。
   - キーフレームバインド: `0x21..0x2F`, `0x33..0x36`, `0x59..0x5B`（`0x20` は含まない）。
     `id = *(DWORD*)(rec+8)` の type 0x19 チャンクを現在 DAT から探索し、
     `chunk+0x10`（キーフレーム先頭）をコピー側 `rec+8` に格納。
   - 0x4F: `id = *(DWORD*)(rec+8)` の type 0x3E チャンク（点テーブル）を
     現在 DAT → 共有 DAT で探索し、チャンク先頭を `rec+8` に格納。
   - 0x55: `id = *(DWORD*)(rec+0x10)` の type 0x20 テクスチャチャンクを
     現在 DAT → 共有 DAT で探索し、テクスチャオブジェクト（既存キャッシュ）を生成して保持。
   - 0x44 / 0x53 / 0x6A: `id = *(DWORD*)(rec+8)` の type 5 チャンクを探索し、
     チャンク先頭を `rec+8` に格納（パーティクル生成時に子グループを作る）。
   - 0x3C: `id = *(DWORD*)(rec+8)` の type 5 チャンクをロードし、初期化時に子グループを作成して
     `children` へ追加（AltanaView と同じく `FUN_0040d730` 相当で生成・状態フラグを設定し、
     `rec+8` にポインタを格納する）。
   - 0x3A: エレメント（`+0x1b8`）の仮想メソッド +4 を `rec+4` を引数に呼ぶ。
     エレメントが無い場合は何もしない（AltanaView は無条件呼び出しだが Palladium では NULL チェック）。
     エレメント種別ごとの実処理は実装時に解析する（カタログ 269 件）。
   - **list4**（AltanaView `FUN_0040d790` の第 4 リスト走査）:
     - `0x01`: `rec+8` の type 5 チャンクを同じ DAT から探し、初期化時に子グループを
       生成して `rec+8` にポインタを格納する（カタログ 478 件）。
     - `0x05`: グループの終了フラグ（AltanaView `+0x5e`、dying）を立てる（カタログ 372 件）。
     - それ以外（`0x04`/`0x07`）は AltanaView も処理しないため無視。
   - **list2 の AltanaView 処理型（全体）**: `0x01, 0x02, 0x03, 0x06, 0x07, 0x08, 0x09, 0x0A,
     0x0B, 0x0C, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x16–0x18, 0x1E, 0x1F, 0x21–0x2F, 0x30, 0x31,
     0x33–0x36, 0x3A, 0x3B, 0x3C, 0x41, 0x44, 0x45, 0x47, 0x49, 0x4F, 0x53, 0x55, 0x59–0x5B,
     0x67, 0x6A, 0x72`。これ以外の型（カタログで多い順に `0x1D`, `0x19`, `0x56`, `0x32`, `0x82`,
     `0x4C`, `0x58`, `0x8F`, `0x63`, `0x3D`, `0x40`, `0x43` など）は
     AltanaView も初期化・生成・毎フレームのいずれでも処理しないため、
     読み飛ばして 1 回だけログする。
4. list1 は更新側で参照（type 0x11 で `FUN_0040e580` 相当の初期化。`rec+4 != 0` のときのみ）。
   - AltanaView `FUN_0040e0b0` は list1 では `0x11` のみ処理する。
     `0x04`（`yur0`/`pik3` の `y0gn`/`p3gn`）をはじめ他の型（カタログで多い `0x0A`, `0x15`,
     `0x5D`, `0x14`, `0x0F`, `0x07` など）は参照しないため、すべて読み飛ばす。
5. グループヘッダ:
   - `spawnPeriodSec = (u16(chunk+0x76)+1)/60`
   - `spawnCount = chunk[0x78]+1`
   - `flag79 = (chunk[0x79] == 0x10)`
   - `groupFlags`（type1 rec+4）の意味（AltanaView 観測分）:
     - `bit 0x00800000`: パーティクル更新時にグループ変換（group+0x60）を
       コピーし直さない（`yur0`/`pik3` が該当）。毎フレームのパーティクル行列を
       パーティクル自身の pos/rot/scale から構成する場合もこのフラグで
       グループ変換の継承有無を切り替える。
     - `bit 0x01000000`: 0x55 テクスチャを使った2パス描画を有効化（`spe0`）。
     - `bit 0x00100000`: 共有デフォルトテクスチャ（後述）への差し替え（Shell 未使用）。
     - 下位ニブル `0xF`: `0xD` で別処理（`0x45` の追従・カリング無効）。
   - `groundValue` は 0x30 / 0x72 レコードで設定。
     - 0x72 は `rec+4 + <外部ターゲット情報> * 0.25`。
       スタンドアロンの Palladium には外部ターゲットが無いため**外部項は 0** とし、
       `groundValue = rec+4` を採用する（設計上の決定）。
6. 共有 DAT フォールバック（AltanaView の適用箇所に合わせる）:
   - `g_sharedFile`（`ROM\0\0.DAT`）を起動時に読み込み、
     `FindChunkFallback(file, id, type)`（現在 DAT → 共有 DAT）を用意。
   - フォールバックする箇所:
     - エレメントチャンク（list2 type 1 の kind 解決）
     - list2 0x4F（type 0x3E 点テーブル）
     - list2 0x55（type 0x20 テクスチャ）
     - タイムライン op 0x03（サブスケジュールチャンク）
   - フォールバック**しない**箇所:
     - キーフレームバインド（list2 0x21–0x2F / 0x33–0x36 / 0x59–0x5B）は現在 DAT のみ
     - タイムライン op 0x02 のグループ本体（type 5）は現在 DAT のみ
     - 0x44/0x53/0x6A の子 group 参照は AltanaView も現在 DAT の group 検索
   - 共有 DAT 由来のエレメントは、`EffectElementC` 等の境界チェックが
     参照するファイル（`pdat`/`dwSize`）を**生成元ファイルごとに保持**する。
     現在の `g_effectFile.pdat` 固定参照をやめる。
   - Shell の `tgt0` が参照する `mdam` は共有 DAT 側に存在する（中身はほぼ空）。
     サブスケジュール解決の一貫性のため復活させる。

### 5.5 パーティクル生成（`SpawnParticle`、AltanaView `FUN_0040e650` 相当）

- バッファをゼロ初期化し、`scale = 1.0`、`transform` はグループ変換をコピー、
  `particle[0x40] = group`、`particle[0x41] = group->id` を設定。
- list2 を先頭から走査し、種別ごとに以下を適用する
  （AltanaView `FUN_0040e650` が処理する全型）:

| list2 type | 処理（生成時） |
|---|---|
| 0x02 / 0x0B / 0x12 | チャンネルベクトル `ext[ch..ch+2]` に rec+4/+8/+12 の float を設定 |
| 0x03 / 0x0C / 0x13 | チャンネルベクトル各成分を `[-rec, +rec]` の一様乱数で初期化 |
| 0x06 | 球面上のランダムオフセットを pos に加算（半径 `rec+8 + rand*rec+4`、ヨー/ピッチ/ロール乱数） |
| 0x07 | ランダム方向ベクトル（rec+0x0C/+0x10/+0x14 で軸スケール）を作り、速度から pos と進行方向を補正 |
| 0x08 / 0x41 | 速度（固定 / 乱数付き。AltanaView は `FUN_0042d4fd` の方向ベクトル×rec+4）を pos に加算 |
| 0x09 / 0x0A | 初期 rotation（固定 / 乱数加算） |
| 0x0F / 0x10 / 0x11 | 初期 scale（固定 / 各軸乱数加算 / 共通乱数加算） |
| 0x16 / 0x17 / 0x18 | 初期色（固定：各バイト/255 / 各成分乱数 / 共通乱数） |
| 0x1F | 螺旋配置（rec+4/+8/+0x14/+0x20/+0x24/+0x2C を使用。AltanaView の式を移植） |
| 0x21–0x2F, 0x33–0x36, 0x59–0x5B | キーフレームバインド: `ext[ch+1]` に rec+8 のキーフレーム先頭ポインタを格納（`0x20` は含まない） |
| 0x31 | pos に `rand * rec+4` を全軸加算 |
| 0x3B | `(frame+1) * rec` を rotation に加算（X は rec+4、Y は rec+8、Z は rec+12、+π 付き） |
| 0x3C | 子グループへパーティクル状態をコピーして更新を実行（`FUN_0040e600` 相当） |
| 0x44 / 0x53 / 0x6A | rec+8 の type 5 チャンクから子グループを生成して追加。**生成した子グループのポインタをチャンネル `ext[ch+0]` に格納**。`0x44` は状態コピー、`0x53`/`0x6A` は親から変換を初期化（`FUN_0040f8b0` 相当）。list3 の 0x33 / 0x46 がこのチャンネルを参照する |
| 0x45 / 0x47 / 0x49 | 追従対象ポインタ（AltanaView グループ `+0x1a0`）が非 NULL のときだけ実行される。スタンドアロンでは常に NULL のため**読み飛ばす**（AltanaView も対象なしでは素通りする） |
| 0x4F | `type 0x3E` 点テーブルから `frame % count` 番目の XYZ を pos に加算（点配列はチャンク+0x20、count は +0x10） |
| 0x55 | テクスチャ色・パラメータを particle[0x33..0x39] に設定（colour は `rec+0x21..0x23`、パラメータは rec+4..、描画の2パス目で使用） |
| 0x67 | 特殊速度計算: pos を `-pos * lifetimeSec * 60` に設定（AltanaView 実装あり） |

（list2 `0x01`（エレメント/ストライド/寿命）、`0x1E`（ブレンド）、`0x30`/`0x72`（基準高さ）、
  `0x3C`（子グループ生成）、`0x44`/`0x53`/`0x6A`（子グループ解決）は初期化側で処理済み（§5.4）。
  上記の表と初期化側の型以外は AltanaView の生成・初期化・毎フレームのいずれでも処理されないため、
  読み飛ばして 1 回だけ警告ログを出す。）

### 5.6 毎フレーム更新（`ParticleFrameUpdate`、AltanaView `FUN_0040f4b0` 相当）

- 各パーティクルについて:
  1. 経過時間 `particle[0x3B] += dt`、寿命比 `ratio = age / lifetimeSec` を計算。
  2. list3 を走査し、種別ごとに処理（チャンネル `ch = RecChannel(rec)`）:

| list3 type | 処理 |
|---|---|
| 0x02 / 0x05 / 0x08 | `pos / rot / scale` に対応する固定フィールドへ、チャンネルベクトル×dt を加算 |
| 0x03 / 0x06 / 0x09 | チャンネルベクトルに rec の値×dt を加算（速度の時間積分） |
| 0x0F–0x21 | キーフレーム補間: チャンネルカーソルを進め、補間値をフィールド `type+0x11` に書き込む。`0x12–0x14`（回転）は係数 π、それ以外は 1.0 |
| 0x25 | チャンネルの子グループへ状態をコピー |
| 0x27 / 0x28 | UV オフセット（フィールド 0x2D / 0x2E）に rec 値×dt を加算 |
| 0x2C | チャンネルベクトルを `rec値^(dt*60)` で指数スケール |
| 0x35–0x37 | キーフレーム補間をフィールド `type+2`（0x37–0x39 の 0x55 パラメータ）へ適用（`0x34` は AltanaView 未処理） |
| 0x33 / 0x46 | `ext[ch+0]` が子グループを指す場合、子グループの変換同期（AltanaView `FUN_0040f8b0` 相当）を実行。`mah3`/`tam2`/`yur1` の `0x46` がこれに該当し、`mah3→mah2` の子グループ連動に必要 |

- AltanaView の毎フレーム評価（`FUN_0040f4b0`）が処理するのは上表の型のみ。
  それ以外の list3 型（`0x0B`, `0x0C`, `0x0D`, `0x0E`, `0x22`, `0x24`, `0x26`, `0x29`–`0x2B`,
  `0x2E`, `0x2F`, `0x31`, `0x34`, `0x3A`–`0x45`, `0x47`–`0x5B`, `0x5F`, `0x60`, `0x64`, `0x65`,
  `0x68`, `0x69`, `0x6A` など、カタログに存在する型すべて）は読み飛ばす。
  特に `0x0E` はカタログの 46,798 グループに現れるが、AltanaView も個別処理していない
  （無害のマーカー等とみられる）。
- パーティクル変換行列（フィールド 0x10..0x1F）は、list3 評価後の pos/rot/scale から
  毎フレーム構成する（AltanaView の描画が参照する行列に相当。`groupFlags & 0x800000`
  が立っていない場合はグループ変換を継承する）。

  3. キーフレーム評価 `EvalKeyframe(cursor, dest, oldRatio, newRatio, factor)`:
     - AltanaView `FUN_0040f820` と同じく、カーソルが指す区間の `(time,value)` を
       前フレーム比率 `oldRatio` と今回比率 `newRatio` で線形補間し、カーソルを進める。
     - カーソルは `ext[ch+1]`（パーティクルごと）に保持するため、同じ曲線を共有する
       複数パーティクルが独立した再生位置を持つ。
  4. 死亡判定: `age >= lifetimeSec` かつグループが終了状態なら削除対象。
     削除は連続バッファの `memmove` で詰める（AltanaView と同様）。

### 5.7 グループ更新・スポーン（`GroupUpdate`、AltanaView `FUN_0040e0b0` 相当）

- 時間ベースのスポーン管理へ移行:
  - スポーン周期 `spawnPeriodSec` ごとに `spawnCount` 個のパーティクルを生成。
  - 生成時に `SpawnParticle` を呼び、group のフレームカウンタをインクリメント。
  - グループ寿命（`durationSec`）を超えたら新規スポーンを停止し、
    パーティクルが全て消えたらグループ終了。
- 子グループ（`children`）は親と同じ `dt` で再帰更新。
  - **所有権・寿命（設計上の決定）**: 親グループが所有し、親の破棄時に再帰的に破棄する。
    生成元パーティクルが消滅しても即破棄せず、子グループ自身の寿命終了
    （新規スポーン停止＋粒子全滅）で完了マークを付け、親の更新で一覧から除去・破棄する。
  - **上限**: 子グループ数は親あたり `MAX_EFFECT_CHILDREN` (256)、
    再帰の深さは 8 段、パーティクル総数はグループあたり 1024 のまま。
    上限超過時は生成をスキップして 1 回だけ警告ログ。
  - **スケジュール終了後**: グループは破棄せず描画・更新を停止した状態で保持
    （現行 Palladium と同じ。エフェクト再読み込みで `FreeEffect` が全解放）。
  - **性能**: パーティクルごとの `DrawPrimitiveUP` は現行方式を維持する。
    Shell 規模（十数グループ、数百粒子）で問題になる場合のみバッチ化を検討。
- list1 の type 0x11 はグループ変換の初期化（AltanaView `FUN_0040e580` 相当、`rec+4 != 0` のときのみ）。
- list4 `0x01` は初期化時に子グループを関連付け（§5.4）、list4 `0x05` は終了フラグを立てる。
- 追従対象ポインタ（AltanaView `+0x1a0`）はスタンドアロン Palladium では常に NULL。
  そのため list2 `0x45`/`0x47`/`0x49` は実行されない。
- グループ変換（`transform[16]`）は AltanaView `FUN_0040e300` と同様の奥行きソートが必要なら実装
  （Shell では必須ではないため初期実装では省略可。描画順の差が出たら追加）。

### 5.8 描画（`DrawEffectGroup` / `effect_elements.cpp`）

グループ描画（AltanaView `FUN_0040e460` 相当）:

1. ブレンドステート:
   - `blendFlags` がある場合: `D3DRS_BLENDOP` を bit1 で `ADD`/`REVSUBTRACT`、
     `D3DRS_DESTBLEND` を bit2 で `ONE`/`INVSRCALPHA`。
   - 既定は現行どおり `SRCALPHA / ONE`。
2. `groupFlags` に応じたステート:
   - bit12: Z 有効/無効
   - 下位ニブル `0xF`: `0xD` ならカリング無効、それ以外はカリング有効
   - bit `0x100000`: 共有デフォルトテクスチャへ差し替え。
     Shell では未使用。Palladium では共有の 1x1 白テクスチャ（または NULL）を
     既定値として扱う（設計上の決定）。
   - bit `0x800000`: グループ変換の継承を無効化（§5.6/§5.7 参照）。
     描画時はパーティクル自身の pos/rot/scale のみから行列を構成する。
3. 各パーティクルを描画:
   - パーティクル変換行列・RGBA 係数（`0x29..0x2C` を 0..255 化）・UV オフセット
     （`0x2D/0x2E`）をエレメント描画へ渡す。
   - `EffectElementA/B/C` は既存の Setup を維持しつつ、
     `DrawWithParams(const D3DMATRIX* world, DWORD colorMul, float uvOffU, float uvOffV, IDirect3DTexture9* overrideTex)` を追加。
   - type 0x1F (ElementA) はテクスチャグループ単位で描画（枚数・三角形数は現行 `Setup` の解釈を維持）。
   - type 0x21 (ElementB) は LOD 選択を AltanaView に合わせる（要検証、下記「未決事項」）。
   - kind `'ring'`（0x24）の専用エレメントオブジェクトも描画対象（詳細は §8）。
4. `groupFlags & 0x1000000` かつ `overrideTex`（0x55 の `kori`）がある場合:
   - `ALPHABLENDENABLE=1`, `DESTBLEND=ONE`, `ZENABLE=0` で同じエレメントをもう一度描画する。
   - Shell `spe0`（`s1ns`）がこれに該当し、AltanaView ではテクスチャ付きで2回描かれる。
5. 既存の `EffectElement` テクスチャキャッシュ・`RegisterTextureChunk` はそのまま利用する。

### 5.9 タイムライン（`UpdateEffectFrame`、AltanaView `FUN_004103d0` 相当）

AltanaView のタイムライン解釈（`FUN_004103d0` の全分岐）:

| op | 処理 |
|---|---|
| 0x02 | 現在 DAT の type 5 チャンクからグループ生成（引数フレーム/60 秒） |
| 0x03 | サブスケジュール（type 7）生成。現在 DAT → 共有 DAT の順で探索 |
| 0x0A / 0x0B / 0x4A / 0x53 / 0x60 | 音イベント（現行維持） |
| 0x3C ('<') | ターゲットスケジュール有効フラグ（Effect `+0x15` 相当）が立っている場合のみ、共有 DAT から type 7 チャンクを別スケジュールとして生成し、現在のタイムラインを終了する。スタンドアロン Palladium ではこのフラグは常に不成立のため **no-op**（設計上の決定） |
| 0x3D ('=') | 後続の `0x3E` レコードまで読み飛ばし、`0x3E` の次のレコードから再開する（`0x3E` はブロック終端マーカー） |
| 0x69 ('i') | タイムラインの終端（op 0）まで読み飛ばして終了する |
| 0x3F ('?') | `0x02` と同様に type 5 グループを生成する（payload に複数 ID を持つ例があり、正確な仕様は実装時に要解析） |
| 0x3B (';') | サブスケジュール生成後に現在のタイムラインを終了する（AltanaView `+0x20` done） |
| 0x57 ('W') | 参照解決（`FUN_0040a830`）後にサブスケジュール生成（詳細は実装時に要解析） |
| 0x05 | 特殊アクション `FUN_0040ab60(...)` 呼び出し（詳細は実装時に要解析。カタログ出現 8,232 回） |
| その他 | AltanaView も個別処理しない。レコードの delta 時間だけ加算して次へ進む（カタログには 0x04, 0x07–0x09, 0x0C–0x10, 0x15–0x1F, 0x20–0x32, 0x41–0x56 など約 100 種） |

- グループ／サブスケジュール生成直後、AltanaView は生成物へ「残り時間」で 1 回更新をかける
  （`-this+0x1c`）。Palladium でも生成直後の catch-up 更新を実装してスポーン時刻を合わせる。
- op `0x01` / `0x56` / `0x31` / `0x32` / `0x20` などは上表の「その他」に含まれ、時間加算のみ。
  ※Shell `main` の `0x3C`（`shwh`）は両 DAT に存在しないため、no-op で挙動差はない。
- 位置引数 `arg` の単位はフレーム（1/60 秒）のまま維持。
- ループは現行の「33ms ごとに 2 回 Update」を維持（Shell の既存検証と合わせる）。

### 5.10 ファイル別の変更点

| ファイル | 主な変更 |
|---|---|
| `palladium.h` | `EffectGroup` 拡張、`ChanWord`、レコードヘルパ宣言、共有 DAT 宣言 |
| `ffxi_file.cpp` | `g_sharedFile` 読み込み、`FindChunkFallback` 追加 |
| `effect_data.cpp` | `LoadEffectGroup` の3段化、list1〜4 参照解決（list4 `0x01`/`0x05`、`ring`、`0x3A` を含む）、`CreateEffectGroup` の時間ベース化、子グループ生成 |
| `effect_runtime.cpp` | `SpawnParticle` / `ParticleFrameUpdate` / `EvalKeyframe` / `GroupUpdate` / `DrawEffectGroup` を新設（`0x67`、list3 `0x35–0x37`、タイムライン op `0x3D/0x3E/0x69/0x3F/0x3B/0x57/0x05` を含む）。旧 `UpdateParticle` / `UpdateParticleSystem` / `DrawParticleSprite` は置換 |
| `effect_elements.cpp` / `.h` | `DrawWithParams` 追加、パーティクル色/UV/上書きテクスチャ対応 |
| `d3d_gfx.cpp` | 変更なし（`RenderFrame` は `DrawEffectFrame` を呼ぶだけ） |
| `palladium_main.cpp` | 共有 DAT の初期化呼び出し、`LoadEffect` のスケジュール ID 解決は現行維持 |
| `tools/` | 既存検証スクリプトはそのまま。必要なら AltanaView 比較用のスクリーンショット手順を追記 |

## 6. 検証

1. ビルド: `build.bat` / MSBuild Release|Win32 が成功すること。
2. 既存検証: `tools\verify_window.ps1`（起動・タイトル・生存・終了）、
   `tools\verify_panel.ps1`（パネル操作）が通ること。
3. Shell 目視/画像比較:
   - Palladium と AltanaView それぞれで `ROM\10\56.DAT` を再生し、
     1秒・2秒・3秒時点のスクリーンショットを比較。
   - 既存の GREEN ピクセル数比較は ffxitool5 基準なので、**新しい基準値として記録**し、
     リグレッション判定は「シェルの主要形状が描画されること」と「主要パラメータが一致すること」で行う。
4. データ駆動の単体確認:
   - `m2sx` のキーフレーム補間値を t=0.0/0.5/1.0 で計算し、期待値と一致することを確認。
   - 全カタログ（`List\Effect\*.csv` の 3,304 キー、DAT 存在 3,226）を走査し、
     **AltanaView が個別処理する型**（§5.4〜§5.9 の集合）のうち未実装のものが 0 件であること。
     AltanaView が処理しない型（list2 `0x19`/`0x1D`/`0x32`/`0x56`/`0x82`、list3 `0x0E`/`0x0D`/`0x0B`、
     タイムラインの未処理 op など）は読み飛ばされることを確認する。
   - 代表エフェクトで AltanaView とスクリーンショット比較する:
     `10/9`（ケアル）、`11/17`（ファイア）、`10/56`（シェル）、および
     `ring` / `0x67` / list4 `0x01` / タイムライン `0x05`・`0x57` を含む効果を各 1 件。
5. クラッシュ耐性:
   - 境界外チャンク参照・0 長レコード・欠損 ID を含む DAT でも例外なく継続すること。

## 7. マイルストーン（実装順の目安）

1. **基盤**: レコードヘルパ、`EffectGroup` 拡張、所有コピー化、list2/list4 の参照解決、
   共有 DAT フォールバック。
2. **チャンネルと list2/list3 コア**: `ParticleState`、`SpawnParticle`（Shell 使用タイプ）、
   `ParticleFrameUpdate`、`EvalKeyframe`。この段階でランダム以外の決定論的挙動を一致させる。
3. **子グループ・特殊処理**: `0x6A/0x44/0x53/0x3C`、`0x4F`、`0x55`、`0x67`、`0x3A`、`0x72`、`0x3B`、`0x59`、
   list4 `0x01`/`0x05`、`ring` エレメント、`0x45`/`0x47`/`0x49`（対象なしスキップ）。
4. **描画**: `DrawWithParams`、RGBA/UV/上書きテクスチャ2パス、ブレンド/カリングステート。
5. **タイムライン・スケジュール**: `0x02/0x03/0x0A/0x0B/0x4A/0x53/0x60/0x3C` に加え、
   `0x3D/0x3E/0x69/0x3B/0x3F/0x57/0x05` を解析・実装。共有 DAT 参照、生成直後 catch-up、時間ベース化の微調整。
6. **検証・調整**: 全カタログ走査での型カバレッジ確認、代表エフェクトのスクリーンショット比較、
   乱数/色変換/LOD の差分調整。

## 8. 未決事項・要確認（実装時に潰す）

- **色 float→byte 変換**: AltanaView の描画コードで `<1.0` の分岐に乱数呼び出しが見えるが、
  逆コンパイルの表記揺れの可能性がある。実機の AltanaView 画像と合わせて
  `(int)(f*255)` 系の単純変換でよいか確認する。
- **キーフレームチャンネルのスロット重複**: Shell `mah2` では list2 `0x2B`(m0cg) と
  `0x2C`(m0cr) のチャンネル値が同じ 3 に見える。AltanaView の実際の描画で
  G/B がどう補間されるかをスクリーンショットで確認し、仕様どおり（後勝ち）か、
  解釈違いかを判定する。
- **type 0x21 (ElementB) の LOD 選択**: AltanaView `FUN_0040c4e0` は LOD 選択に
  乱数相当の処理をしているように見える。Palladium 現行の `t` 比例選択とどちらが
  Shell の `yura` に合うか比較して決める。
- **乱数消費順**: `Rand01()` の呼び出し順を AltanaView と完全一致させることは目的にしない
  （見た目の分布が同等であれば可）。
- **kind 0x24 `ring` の専用オブジェクト**: AltanaView は 0x24 バイトの専用オブジェクト
  （vtable `0x451e5c`）を生成するが、動作は未解析。`FUN_0040d790` が参照する関数群を
  解析して移植する（カタログ 269 件）。
- **list2 0x3A のエレメント仮想メソッド**: 呼び出し先はエレメント種別ごとの vtable +4。
  ElementA/B/C の実処理を解析し、効果のある型にだけ実装する（カタログ 269 件）。
- **タイムライン op 0x3F / 0x3B / 0x57 / 0x05 の詳細**:
  `FUN_004103d0` の分岐は特定済みだが、呼び出し先（`FUN_0040a830`, `FUN_0040ab60`,
  `FUN_00410350` 等）の引数意味と生成物の挙動を実装時に解析する。
  `0x3D`/`0x3E` のスキップと `0x69` の終端ジャンプは仕様確定。
- **0x72 の外部項**: スタンドアロンでは外部ターゲットが無いため 0 固定（設計上の決定）。
  カタログでは `0x72` が 21,913 回と多いので、実機比較で違和感があれば再検討。
- **カタログ走査で見つかった不整合**: list2 `0x55` の参照先が同じ DAT・共有 DAT の
  どちらにも見つからない例が 324 件、タイムライン op `0x03` の参照先が未解決の例が 13,103 件。
  スキャナ側の解釈（複数 ID・別形式）を実装時に再確認する。
- **グループタイマー初期値**: AltanaView `FUN_0040e0b0` の `+0x50/+0x54/+0x58` の初期化元が
  未特定（`+0x4c` がスポーン個数、`+0x54` が周期、`+0x58` が次回スポーンまでの残り時間、
  `+0x50` が寿命カウンタとみられる）。初期実装は時間ベースで等価に実装し、
  スクリーンショットでタイミングを合わせる。
- **AltanaView が処理しない型**: 独自解釈の実装は本設計の範囲外（非目標）。必要になった時点で別途検討する。

## 9. ビルダーレビューでの指摘と解決

別エージェントによる設計書レビュー（2026-12-24）で挙がった5点は以下のように解決した。

1. **56.DAT の仕様表漏れ・矛盾**: 上記 §5.4〜§5.6 に反映。
   - list1 0x04 / list2 0x1D / list3 0x0D・0x0E・0x60 / kind 0x57 は
     AltanaView も未処理のため「無視」と明記。
   - list3 0x46 は §8 のスキップ記載を撤回し、**実装対象**に修正。
   - groupFlags bit 0x00800000 の意味を追記。
2. **0x72 / 0x45 / bit 0x100000 の外部依存**: スタンドアロン Palladium では
   外部ターゲット・アクターを「原点・単位行列」で供給し、0x72 は `rec+4` のみ採用、
   bit 0x100000 は白テクスチャ扱いとする設計上の決定を明記。
   （0x45/0x47/0x49 は §10 の監査で「追従対象ポインタ非 NULL のときのみ実行」に更新。
   対象なしのスタンドアロンでは読み飛ばす。）
3. **子グループの所有権・寿命・上限・性能**: §5.7 に設計上の決定を追記
   （親所有・完了時除去・上限・現行描画方式維持）。
4. **タイムライン op 0x3C ほか未記載 op**: §5.9 に追記。
   0x3C はターゲットフラグ不成立で常に no-op、その他の op も AltanaView と同様に無視。
5. **共有 DAT フォールバックの適用範囲**: §5.4 に「する箇所／しない箇所」を明記し、
   キーフレーム・op 0x02 グループは現在 DAT のみ（AltanaView と同じ）、
   共有 DAT 由来エレメントは境界チェック用ファイルを個別保持することを追記。

## 10. 全リスト走査と AltanaView ハンドラ監査（2026-12-24 追加）

Shell(56.DAT) だけでなく `List\Effect\*.csv` 全体（ユニーク 3,304 キー、DAT 存在 3,226、
type 5 グループ 53,314、type 7 タイムライン 23,519）を走査し、AltanaView の
`FUN_0040d790`（初期化）、`FUN_0040e650`（生成）、`FUN_0040f4b0`（毎フレーム）、
`FUN_0040e0b0`（グループ更新）、`FUN_004103d0`（タイムライン）の全分岐を確認した。
その結果を §5.4〜§5.9 に反映し、以下を修正した:

- 対応範囲を「AltanaView と同等」と明記（AltanaView が処理しない型は無視）。
- **list4 の処理を追加**: `0x01`（子グループ関連付け、478 件）、`0x05`（終了フラグ、372 件）。
  `0x04`/`0x07` は無視。
- **list2 `0x67` を実装対象へ変更**（pos = `-pos * lifetimeSec * 60`）、
  **`0x3A` を実装対象へ追加**（エレメント仮想メソッド）。
- **list2 `0x45`/`0x47`/`0x49` は追従対象ポインタが非 NULL のときだけ実行**。
  スタンドアロンでは常に NULL のため読み飛ばし（以前の「原点・単位行列で実行」から変更）。
- **キーフレームバインドの list2 範囲を `0x21–0x2F` に修正**（`0x20` は含まない）。
- **list3 の 0x55 パラメータ補間を `0x35–0x37` に修正**（`0x34` は AltanaView 未処理）。
- **タイムラインの処理 op を `FUN_004103d0` の全分岐に更新**:
  `0x02/0x03/0x0A/0x0B/0x4A/0x53/0x60/0x3C` に加え、`0x3D('=')`・`0x3E`・`0x69('i')`・
  `0x3F('?')`・`0x3B(';')`・`0x57('W')`・`0x05` を追加。生成直後の catch-up 更新も追記。
- **list1 は `0x11` のみ処理**（`FUN_0040e0b0` で確認。カタログで多い `0x0A`/`0x15`/`0x5D`/`0x04` 等は無視）。
- **共有 DAT フォールバックは実際に使われている**: 0x4F は 58 件、0x55 は 84 件が共有 DAT のみに存在。
- **エレメント kind の整理**: AltanaView が要素を作るのは `0x0B`/`0x0E`/`0x1D`/`0x3D` と
  `'ring'`(0x24)、`'dist'`(0x22) は要素なし。その他の kind（`0x01`, `0x23`, `0x2C`, `0x39`,
  `0x47`, `0x57`, `0x5A`, `0x5C` など）も要素なし。
- **AltanaView 未処理の型が多数あることを明記**: 例として list2 `0x19`/`0x1D`/`0x32`/`0x56`/`0x82`、
  list3 `0x0E`/`0x0D`/`0x0B`、タイムライン約 100 種。`0x0E` は 46,798 グループに現れるが
  AltanaView も個別処理していない（無害なマーカー等とみられる）。
