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
    bool   dying;           // Palladium 側の終了管理用（AltanaView +0x5e ではない）
    bool   noAutoEnd;       // AltanaView group+0x5c（flag79==0x10 または list4 0x01/list2 0x3C 子）
    bool   persistParticles;// AltanaView group+0x5e（list4 0x05: 期限切れ粒子を残す/再スタート）
    bool   transformFromParent; // AltanaView group+0x5d（list1 0x11 初期化をスキップ）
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
- 0x00..0x0F: グループ変換 `group+0x60` のコピー（follow target が NULL かつ
  `groupFlags & 0x00800000 == 0` のとき、生成時と毎フレーム更新の先頭で更新。
  AltanaView `FUN_0040e650` / `FUN_0040f4b0`）
- 0x10..0x1F: パーティクル変換行列（4x4）。`FUN_0040f8b0` が
  pos/rot/scale/anchor/種々のフラグから構成する描画用行列
- 0x20..0x22: position (float xyz、**相対座標**。生成時は 0 で、
  anchor は行列構築時に加算される)
- 0x23..0x25: rotation (float xyz)
- 0x26..0x28: scale (float xyz、既定 1.0)
- 0x29..0x2C: color R,G,B,A (float 0..1)
- 0x2D..0x2E: UV オフセット U,V
- 0x33..0x36: 0x55 テクスチャ色パラメータ
- 0x37..0x39: 0x55 テクスチャパラメータ
- 0x3A: 深度ソート用キー（`FUN_0040e300` が書き込む）、0x3B: 経過秒、0x3C: 寿命比 0..1
- 0x3D..0x3F: 前フレーム位置差分（`FUN_0040f4b0`: 更新前の pos を退避し、
  更新後 `pos - oldPos` を格納。`fdt != 0` のときのみ更新）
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
     子グループの `duration` は AltanaView と同じく**親パーティクルの `lifetimeSec`**
     （`FUN_0040e650` → `FUN_0040d5a0` の param_3）。
   - 0x3C: `id = *(DWORD*)(rec+8)` の type 5 チャンクをロードし、初期化時に子グループを作成して
     `children` へ追加。AltanaView `FUN_0040d790` は `duration=0` で生成し、
     `child+0x58 = -4.0`（次回スポーンを止める）、`+0x5c=1`（自動終了しない）、
     `+0x5d=1`（list1 0x11 の変換初期化をスキップ）を設定する。
     list4 `0x01` の子も同じ休眠設定。
   - 0x3A: エレメント（`+0x1b8`）の仮想メソッド +4 を `rec+4` を引数に呼ぶ。
     エレメントが無い場合は何もしない（AltanaView は無条件呼び出しだが Palladium では NULL チェック）。
     エレメント種別ごとの実処理は実装時に解析する（カタログ 269 件）。
   - **list4**（AltanaView `FUN_0040d790` の第 4 リスト走査）:
     - `0x01`: `rec+8` の type 5 チャンクを同じ DAT から探し、初期化時に休眠子グループを
       生成して `rec+8` にポインタを格納する（カタログ 478 件）。親パーティクルの
       寿命切れ時（`FUN_00410090`）に `rec+8` の子へ状態をコピーして子バッチを生成する。
     - `0x05`: `group+0x5e = 1` を立てる（カタログ 372 件）。これは「終了フラグ」ではなく、
       `FUN_0040e0b0` の期限切れ粒子削除を抑止し、`FUN_00410090` で粒子の age/ratio/
       回転/UV/キーフレームカーソルをリセットして再利用するフラグ。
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
   - `groupFlags`（type1 rec+4）の意味（AltanaView 再解析 2026-12-25 で確定）:
     - `bit 0`: 描画用 `FUN_0040f8b0`（e300 経由）で arg3=1 として渡され、
       `groupFlags & 0xc0 == 0` のときカメラ基底（実行時 `0x45d694`）を掛ける
       （ビルボード系）。Shell では `tam2` 以外のほぼ全グループが該当。
       `0x46`/`0x6A` から f8b0 を呼ぶ場合はグループフラグに関係なく arg3=1。
     - `bit 1 (0x2)`: f8b0 のスケール/回転の積算順を `R*S` に切り替える
       （0 なら `S*R`）。
     - `bit 8..` の `0x200`: f8b0 のオイラー角式を別式に切り替える。
     - `0x000000c0`: 0 以外で f8b0 がカメラ/軸ビルボード用の look-at 行列分岐に入る
       （Shell は 0。詳細は §11）。
     - `0x00004000`: f8b0 が固定行列 `0x45d694` を掛ける分岐。
     - `0x00800000`: follow target が NULL のとき、`group+0x60` をパーティクル
       DWORD `0x00..0x0F` へコピーする処理を抑止する（`yur0`/`pik3` が該当）。
       旧記述の「パーティクル行列がグループ変換を継承するか」は誤解釈。
     - `0x01000000`: 0x55 テクスチャを使った2パス描画を有効化（`spe0`）。
     - `0x00100000`: 共有デフォルトテクスチャへの差し替え（Shell 未使用）。
     - `0x00200000`: f8b0 arg4 の ground 補正を無効化する。
     - 下位ニブル `0xF`: `0xD` で `FUN_0040e0b0` がグループ変換を
       `(16, -16, -16)` で初期化/乗算する専用分岐、f8b0 も別分岐に入る
       （Shell は 1 または 0 なので非該当）。
   - `groundValue`（group+0x1d0）は 0x30 / 0x72 レコードで設定。
     - 0x30: `groundValue = rec+4`
     - 0x72: `groundValue = rec+4 + <外部ターゲット情報> * 0.25`
       スタンドアロン Palladium には外部ターゲットが無いため外部項は 0 としているが、
       AltanaView では非 0 になる可能性があり、Shell 比較では要実測（§8）。
   - グループ変換 `group+0x60` の初期化（`FUN_0040d790` 末尾 / `FUN_0040e580`）:
     - follow target が NULL かつ `group+0x5d == 0` のとき、
       ファイル文脈の回転テーブル（`FUN_00408d10` 相当）を適用した後、
       `chunk+0x10 & 8 == 0` なら transform をゼロ化して対角 1.0 を設定。
       `groupFlags & 0x20000` なら固定行列 `0x45d694` を掛ける。
     - `FUN_0040e580` は list1 `0x11`（rec+4 != 0）のとき毎回のグループ更新で呼ばれる。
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

- バッファをゼロ初期化し、`scale = 1.0`。`particle[0x00..0x0F]` に
  グループ変換 `group+0x60` をコピー（follow target が NULL かつ
  `groupFlags & 0x00800000 == 0` のとき）、`particle[0x40] = group`、
  `particle[0x41] = group->id` を設定。
- **pos は 0 で開始する**（旧 Palladium のように anchor を入れない）。
  anchor は `FUN_0040f8b0` で行列を組むときに `translation = anchor + pos` として加算する。
- list2 を先頭から走査し、種別ごとに以下を適用する
  （AltanaView `FUN_0040e650` が処理する全型）:

| list2 type | 処理（生成時）— 2026-12-25 再解析で確定した式 |
|---|---|
| 0x02 / 0x0B / 0x12 | チャンネルベクトル `ext[ch..ch+2]` に rec+4/+8/+12 の float を設定 |
| 0x03 / 0x0C / 0x13 | チャンネルベクトル各成分 `ext[i] += uniform(-rec_i, +rec_i)` |
| 0x06 | `radius = rec+8 + rand*rec+4`、`yaw = rand*2π`、`pitch = rand*(π/2) - π/2`。`pos += (cos(pitch)cos(yaw), sin(pitch), cos(pitch)sin(yaw))*radius`（roll なし） |
| 0x07 | `rad/speed = rec+8 + rand*rec+4`、`yaw = rand*2π`、`pitch = rand*(π/2)-π/2`。`R = Rz(rec+0x18) * Ry(rec+0x1c)`、`vec = (cos(pitch)cos(yaw)*rec+0xc, sin(pitch)*rec+0x10, cos(pitch)sin(yaw)*rec+0x14) * rad`、`pos += TransformNormal(vec, R)`。**チャンネルは変更しない**（旧 Palladium の lifetime 加算・channel 速度補正は誤り） |
| 0x08 / 0x41 | `pos` を正規化した方向（`D3DXVec3Normalize(pos)`。anchor は pos に含まれない）を `ext[ch..ch+2]` に加算。`0x41` は `rec+4 * Rand01()`、`0x08` は `rec+4` |
| 0x09 / 0x0A | 初期 rotation（固定 / 各軸 `uniform(-amp,+amp)` 加算） |
| 0x0F / 0x10 / 0x11 | 初期 scale（固定 / 各軸 `+=rand*rec_i` / 共通 `+=rand*rec+4`） |
| 0x16 / 0x17 / 0x18 | 初期色（固定：rec+4..+7 の各バイト/255 / 各成分 `+=rand*byte/255` / RGB 共通 `+=rand*byte/255`） |
| 0x1F | 螺旋配置: `rad = rec+8 + rand*rec+4`、`angle = rec+0x2c==0 ? rand*2π : spawnCounter*2π/(rec+0x2c+1)`、`range = rec+0x20 + uniform(-rec+0x24, +rec+0x24)`。`R = Rz(rec+0x18) * Ry(rec+0x1c)`、`rec+0x28==1 && (groupFlags & 0xc)!=0xc` なら `R = R * cameraBasis(0x45d694)`。`vec = (cos(range)*rec+0xc*cos(angle)*rad, sin(range)*rec+0x10*rad, cos(range)*rec+0x14*sin(angle)*rad)`、`pos += TransformNormal(vec, R)` |
| 0x21–0x2F, 0x33–0x36, 0x59–0x5B | キーフレームバインド: `ext[ch+1]` に rec+8 のキーフレーム先頭ポインタ（ロード時は type 0x19 チャンクの `+0x10`）を格納（`0x20` は含まない） |
| 0x31 | **チャンネルベクトル** `ext[ch..ch+2]` に `Rand01()*rec+4` を全軸加算（pos ではない） |
| 0x3B | `(spawnCounter+1) * rec+4/+8/+12` を rotation 各軸に加算し、さらに各軸 `+π`。`spawnCounter` は e650 の list2 走査後にインクリメント |
| 0x3C | 子グループへ粒子固定部 0x42 DWORD をコピーし、`FUN_0040e600(child, spawnDt)` を実行 |
| 0x44 / 0x53 / 0x6A | rec+8 の type 5 チャンクから子グループを生成（duration = **親の lifetimeSec**）。ポインタを `ext[ch+0]` に格納。`0x44` は粒子 0x42 DWORD を子の `+0xa0` へコピー、`0x53`/`0x6A` は子 `+0x5d=1` とし、`FUN_0040f8b0(parent particle, child+0x60, arg3 = (0x6A?1:0), arg4=0)` を実行。子 `+0x5e = parent+0x5e`。list3 の 0x33 / 0x46 がこのチャンネルを参照する |
| 0x45 / 0x47 / 0x49 | 追従対象ポインタ（AltanaView グループ `+0x1a0`）が非 NULL のときだけ実行される。スタンドアロンでは常に NULL のため読み飛ばす |
| 0x4F | `type 0x3E` 点テーブルから `spawnCounter % count` 番目の XYZ を pos に加算（点配列はチャンク+0x20、count は +0x10、エントリは 0x10 バイト） |
| 0x55 | TEXCOLOR 4 成分を `rec+0x20..0x23` の各バイト/255 で particle[0x33..0x36]、TEXPARAM を `rec+4/+8/+12` で particle[0x37..0x39] に設定 |
| 0x67 | `pos = -ext[ch] * lifetimeSec * 60`。**参照元はチャンネルベクトル**（`-pos * lifetimeSec * 60` ではない） |

- AltanaView `FUN_0040e650` は list2 走査後に `spawnCounter++` し、末尾で
  `FUN_0040f4b0(group, particle, spawnDt)` を呼ぶ（生成した particle はその場で 1 回更新される）。
  呼び出し元 `FUN_0040e0b0` はこれを `spawnDt = group+0x58 - group+0x50`
  （予定スポーン時刻からの経過分）で呼ぶ。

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
| 0x0F–0x21 | `FUN_0040f820(cursor, dest=&particle[type+0x11], oldRatio=particle[0x3C], newRatio, factor)`。factor は `0x12–0x14`（回転）のみ π、他は 1.0。詳細は下記 |
| 0x25 | `ext[ch]` が指す子グループの `+0xa0` へ粒子固定部 0x42 DWORD をコピー（`FUN_0040f4b0` は子の transform には触れない） |
| 0x27 / 0x28 | UV オフセット（フィールド 0x2D / 0x2E）に `rec+4 * fdt` を加算 |
| 0x2C | チャンネルベクトルを `rec+4^(fdt)` で指数スケール（fdt = dtEff*60） |
| 0x35–0x37 | `FUN_0040f820` をフィールド `type+2`（0x37–0x39）へ factor=1.0 で適用（`0x34` は AltanaView 未処理） |
| 0x33 / 0x46 | `ext[ch]` が指す子グループへ `FUN_0040f8b0(particle, child+0x60, arg3=(type==0x46?1:0), arg4=0)` を実行。`mah3`/`tam2`/`yur1` の `0x46` が該当し、`mah3→mah2` 等の子グループ変換を更新 |

- AltanaView の毎フレーム評価（`FUN_0040f4b0`）が処理するのは上表の型のみ。
  それ以外の list3 型（`0x0B`, `0x0C`, `0x0D`, `0x0E`, `0x22`, `0x24`, `0x26`, `0x29`–`0x2B`,
  `0x2E`, `0x2F`, `0x31`, `0x34`, `0x3A`–`0x45`, `0x47`–`0x5B`, `0x5F`, `0x60`, `0x64`, `0x65`,
  `0x68`, `0x69`, `0x6A` など、カタログに存在する型すべて）は読み飛ばす。
  特に `0x0E` はカタログの 46,798 グループに現れるが、AltanaView も個別処理していない
  （無害のマーカー等とみられる）。
- **更新前後の寿命処理（`FUN_0040f4b0`、2026-12-25 再解析で確定）**:
  - `newAge = particle[0x3B] + dt`。
  - `lifetime == 0` または `newAge < lifetime` なら `alive = 1`、
    `ratio = (lifetime == 0) ? 0 : newAge / lifetime`、積分 dt はそのまま。
  - それ以外（寿命超過）なら `alive = 0`、`ratio = 1.0`。さらに
    `lifetime <= oldAge` なら `dtEff = 0`、そうでなければ
    `dtEff = lifetime - oldAge` として寿命超過分を切り詰める。
  - `dtEff != 0` のとき、list3 評価前の `pos` を `particle[0x3D..0x3F]` に退避し、
    評価後に `particle[0x3D..0x3F] = pos - oldPos`（前フレーム位置差分）を格納する。
  - list3 へ渡す `fdt = dtEff * 60.0f`（0x02/03/05/06/08/09/27/28/2C が使用）。
  - 更新完了後に `particle[0x3B] = newAge`、`particle[0x3C] = ratio` を保存し、
    `alive` を返す（呼び出し元 `FUN_0040e0b0` が 0 の粒子を期限切れとして扱う）。

- **キーフレーム評価 `FUN_0040f820(cursor, dest, oldRatio, newRatio, factor)`**:
  - カーソル `cursor = ext[ch+1]` はキーフレームチャンクの **`chunk+0x10`（pair 0）** を指す。
  - pair 0 はベース（ダミー）で、**最初の実キーは `cursor+8`（pair 1）**。
  - アルゴリズム:
    1. `oldRatio == newRatio` または `cursor == NULL` なら何もしない。
    2. `curVal = *dest`、`prevTime = oldRatio`、`nextTime = pair1.time`、
       `nextVal = factor * pair1.value`。
    3. `newRatio > nextTime` の間、次のキーへ進む:
       `curVal = nextVal; prevTime = nextTime; nextTime = 次のキー time;`
       `nextVal = factor * 次のキー value; cursor += 8バイト;`
       （ループ終了後、cursor は直前のキーペアを指す）。
    4. `*dest = ((newRatio - prevTime) * (nextVal - curVal)) / (nextTime - prevTime) + curVal`。
       分母 0 の場合は `nextVal` を採用する（AltanaView は 0 除算になるため安全側）。
  - 先頭区間は **現在のフィールド値 `*dest` から pair 1 へ**補間する。
    したがって `mah3/tam2/yur1` の rot.z 初期値 `-3.14/-2.79/-2.09` が
    最初の 0.0887（約 0.2 秒）区間の開始角度として使われる。
    旧仕様の「pair0 `(0,0)` を最初のキーとして 0 から補間」は誤り。
  - キーフレームカーソルはパーティクルごとに `ext[ch+1]` に保持する（複数粒子で共有しない）。

- **パーティクル/子グループ行列 `FUN_0040f8b0(particle, group, out, arg3, arg4)`**:
  - 引数は `EAX=particle`、スタックに group / outMatrix / arg3 / arg4（4 引数、callee が 16 バイト cleanup）。
  - 回転行列:
    - `groupFlags & 0x200 == 0`: `R = Rz(rot.z) * Ry(rot.y) * Rx(rot.x)`（行ベクトル規約。
      旧 Palladium の `Ry*Rx*Rz` は誤り）。
    - `groupFlags & 0x200 != 0`: 別式
      `[cz*cy, sz*cy, -sy; sy*sx*cz - sz*cx, cz*cx + sz*sy*sx, sx*cy; sz*sx + sy*cz*cx, sz*sy*cx - sx*cz, cy*cx]`。
  - スケール: `groupFlags & 2 != 0` なら `local = R * S`、なければ `local = S * R`。
  - カメラ/ビルボード/固定行列分岐（`out` の回転部に右から掛ける）:
    - `groupFlags & 0x4000`: 固定行列 `0x45d694` を掛ける。
    - `groupFlags & 0xc0 == 0`:
      - `arg3 != 0`: 固定行列 `0x45d694` を掛ける。
      - `arg3 == 0 && (group+0x48 & 8) != 0`: パーティクル先頭の
        `DWORD 0x00..0x0F`（グループ変換コピー）を掛ける。
    - `groupFlags & 0xc0 != 0`: カメラ位置 + フラグに応じた look-at/軸ビルボード行列
      （0x40/0x80/0xc0 と flag bit0/bit1 の分岐、Shell は非該当）。
  - 平行移動: `out.translation = group->anchor + particle.pos`
    （`pos` は相対座標。altana の 0x1F/0x4F/0x06 等はこの pos に加算される）。
  - ground 補正（`arg4 != 0 && (groupFlags & 0x200000) == 0`）:
    `C = camera eye (0x45d6e0)`、`P = anchor + pos`、`len = |C - P|`、
    `g = group+0x1d0 (groundValue)`、`factor = (len + g) / len` として
    回転/スケール部と translation を factor 倍し、
    `translation -= g * normalize(C - P)`。
  - `groupFlags & 0xF == 0xD`: translation を書いた後、group+0x60 を掛ける専用分岐。
  - **AltanaView の実行時定数（2026-12-25 実測）**:
    `0x45d694` は正規化されたカメラ基底（回転行列）、`0x45d6e0` はカメラ位置
    `(2.253, -1.490, 0.679)`。ファイル上はゼロで実行時に設定される。
  - **Palladium への写像は未確定（§8）**: AltanaView はこのカメラ基底を
    パーティクル行列に直接掛ける一方、Palladium は D3DTS_VIEW でカメラ変換を行う。
    AltanaView の `0x45d694` をそのまま Palladium の粒子行列に掛けると二重変換になるため、
    観測される動き（画面平面内の回転・拡大）から必要な等価行列を設計する必要がある。
    2026-12-25 時点では「ビュー行列の逆回転を最終行列に 1 回掛ける」案を検討したが
    未検証・未採用（リバート済み）。

  3. 描画用行列は `FUN_0040e300` が可視条件（alpha>0・scale 非0・ratio<1）の粒子について
     `f8b0(particle, group, particle+0x40, arg3=groupFlags&1, arg4=1)` で構築する。
     `FUN_0040f4b0` からは `0x33/0x46`、`FUN_0040e650` からは `0x53/0x6A` のために
     `f8b0` を呼ぶ（引数は上表参照）。旧 Palladium のように全粒子の行列を毎フレーム
     自前で組み直す実装とは、再構築条件・引数・合成タイミングが異なる。
  4. 期限切れ粒子の処理（`FUN_0040e0b0` → `FUN_00410090`）:
     - `alive == 0` の粒子ごとに `overrun = age - lifetime` を渡して `FUN_00410090` を呼ぶ。
     - `FUN_00410090` は list4 `0x01` の子（`rec+8`）へ粒子固定部 0x42 DWORD を
       `child+0xa0` にコピーし、`FUN_0040e600(child, overrun)` を実行する。
     - `group+0x5e != 0`（list4 `0x05`、`persistParticles`）の場合、粒子の
       `ratio=0, age=0`、回転から `floor? / 2π` の整数倍を減算、UV から整数部を減算、
       list2 のキーフレームバインドからカーソルを初期化し、
       `FUN_0040f4b0(group, particle, overrun)` を呼んで粒子を再利用する。
     - `group+0x5e == 0` なら削除対象として詰める（AltanaView は削除バイト数をまとめて
       `memmove` する）。

### 5.7 グループ更新・スポーン（`GroupUpdate`、AltanaView `FUN_0040e0b0` 相当）

**2026-12-25 再解析で確定したタイマー初期値と更新順序**:

- グループ生成 `FUN_0040d5a0(file, fileCtx, chunk, duration)` のフィールド:
  - `+0x4c = chunk[0x78] + 1`（スポーン個数）
  - `+0x50 = +0x58 = param_3`（duration。タイムライン op 0x02/0x03 では `arg/60`、
    `0x44/0x53/0x6A` 子では **親粒子の lifetimeSec**、`0x3C`/list4 `0x01` 子では 0）
  - `+0x54 = (u16(chunk+0x76)+1)/60`（スポーン周期）
  - `+0x5c = (chunk[0x79] == 0x10)`（`flag79`。ただし lifetime==0 のとき d790 が 0 にクリア）
  - `+0x5d = +0x5e = 0`
  - `+0x6a` は未使用。`+0x1c4` がスポーンカウンタ。
- `FUN_0040e0b0(group, dt)` の処理順:
  1. list1 を走査し、`0x11` かつ `rec+4 != 0` なら毎回 `FUN_0040e580()` を呼ぶ。
     `groupFlags & 0xF == 0xD` のときは変換を `(16, -16, -16)` で初期化/乗算する専用分岐。
  2. 既存パーティクルを先頭から `FUN_0040f4b0(group, particle, dt)` で更新する。
     - 戻り値（alive）が 0 なら `FUN_00410090(group, particle)` を呼び、
       `group+0x5e == 0` のときだけ削除対象としてカウントする
       （`group+0x5e != 0` なら粒子は残り、`FUN_00410090` がリセットする）。
     - 削除は削除バイト数を合算して最後に 1 回 `memmove`、粒子数（バイト数）を更新する。
  3. `group+0x50 -= dt`。`fVar1 = group+0x58`。
     `while (0 <= group+0x58 && group+0x50 < group+0x58)`:
     - `fVar2 = group+0x50`、`spawnDt = group+0x58 - fVar2`。
     - `group+0x4c` 個の粒子を `FUN_0040e650(group, particle, spawnDt)` で生成
       （`e650` が末尾で `f4b0(particle, spawnDt)` を呼ぶ）。
     - 更新: `if (group+0x5c == 0 || group+0x54 <= group+0x58) group+0x58 -= group+0x54;`
       `else group+0x50 = group+0x54 + group+0x50;`
       （`flag79` グループのループ延長処理）。
  4. 終了条件: `(group+0x5c == 0) && (particleCount == 0) && (group+0x50 < 0.0)` なら 0 を返す。
- **Palladium 実装上の対応（2026-12-25 修正方針）**:
  - `durationSec` は生成時 param_3 を保存。子 `0x44/0x53/0x6A` は親の
    `lifetimeSec` を渡す（旧実装の `parent->durationSec` は誤り）。
  - `list4 0x01` / `list2 0x3C` の子は `duration=0`, `noAutoEnd=true`
    （AltanaView `+0x58=-4.0, +0x5c=1, +0x5d=1`）で休眠させ、
    `0x3C` の `FUN_0040e600` または期限切れ時の `FUN_00410090` からのみ起動する。
  - 更新は「既存粒子更新→削除→スポーン（spawnDt で即時 f4b0）」の順。
  - 旧 Palladium の「`list4 0x05` を `dying` にする」「残り時間を正の catchup として
    グループ更新する」は AltanaView と異なるため要再検討（§8）。
- 子グループの所有権・上限（設計上の決定）:
  - 子グループは親が所有し、親破棄時に再帰破棄。`MAX_EFFECT_CHILDREN` (256)、
    再帰深さ 8、粒子上限 1024/グループ。上限超過はスキップ＋1 回ログ。
  - スケジュール終了後は解放せず保持（エフェクト再読み込みで `FreeEffect`）。
  - AltanaView の子はエフェクト側のグループ一覧で独立更新されるが、
    Palladium では親の `GroupUpdate` で同じ `dt` を与えて再帰更新する。
- `FUN_0040e300` の深度ソート（`particle+0x3A` に深度キーを書き、ソートして描画）は
  未実装。描画順が重なりに影響するため要実装（§8）。
- 追従対象ポインタ（`+0x1a0`）はスタンドアロンでは NULL のため
  list2 `0x45/0x47/0x49` は実行されない。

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
   - bit `0x800000`: follow target が NULL のとき `group+0x60` をパーティクル
     先頭（DWORD `0x00..0x0F`）へコピーする処理を抑止するフラグ。
     **旧記述の「パーティクル行列がグループ変換を継承しない」は誤り**（§5.3/§5.6 参照）。
   - bit `0x1000000`: 0x55 override テクスチャによる2パス目を有効化（`spe0`）。
3. 各パーティクルを描画（AltanaView `FUN_0040e460` → element vtable +8/+0xc）:
   - パーティクル変換行列・RGBA 係数（`0x29..0x2C` を 0..255 化）・UV オフセット
     （`0x2D/0x2E`）をエレメント描画へ渡す。
   - `EffectElementA/B/C` は既存の Setup を維持しつつ、
     `DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul, float uvOffU, float uvOffV, IDirect3DTexture9* overrideTex, const float* texColor, const float* texParam)` を追加。
   - **色乗算**（`FUN_00401f70`、2026-12-25 確定）:
     各成分 `min(255, (a * b) >> 7)`。`0x80` が等倍、`0xFF` は最大 2 倍で飽和する。
     旧 Palladium の `(a*b+127)/255`（0xFF 等倍）は誤り。
     パーティクル色→バイト変換は `f<=0 -> 0`, `f>=1 -> 255`, それ以外は
     `(int)(f*255 + 0.5)`（`FUN_0044c55c`）。
   - **type 0x1F (ElementA)**（`FUN_0040bb80`）:
     テクスチャグループ単位で描画。頂点色は `FUN_00401f70(particle RGBA, vertexColor)`、
     UV は `vertex.uv + particle[0xB4/0xB8]`（DWORD 0x2D/0x2E）。
     次グループへの頂点アドバンスは **三角形数 `cnt` 分（`cnt*3` 頂点）**。
     旧 Palladium の `v += 1 + cnt`（1 三角形分余分に進む）は誤り。
   - **type 0x21 (ElementB)**（`FUN_0040c4e0`）:
     LOD 選択は `sel = (int)(lodCount * particleRatio)`（`particle[0xF0]` = DWORD 0x3C）。
     `lodCount` は `chunk+0x12`、LOD ブロックは `chunk+0x28` から各エントリ
     `4 + count*0x90` バイト。描画は `count*6` 頂点 / `count*2` 三角形。
     AltanaView の vtable+0xc は `0x40b540`（no-op）で、ElementB/ElementC には
     2パス目 override 描画は存在しない。旧 Palladium の `while (sel/lodCount < t)`
     と `t>=1` 非描画は誤り。
   - **type 0x25 (ElementC)**（`FUN_0040ca50`）:
     パーティクル行列・色・UV を使用。頂点 A/B 間の補間パラメータは
     particleRatio（詳細は要再確認）。
   - kind `'ring'`（0x24）の専用エレメントオブジェクトも描画対象（詳細は §8）。
   - **ビルボード/カメラ空間と Palladium のカメラ**:
     AltanaView の f8b0 はカメラ基底 `0x45d694` を粒子行列に直接掛け、
     独自のカメラ空間で描画する（実行時の `0x45d694` は正規化回転行列、
     `0x45d6e0` はカメラ位置 `(2.253, -1.490, 0.679)`）。
     Palladium は D3DTS_VIEW でカメラ変換を行うため、そのままコピーすると二重変換になる。
     **画面に現れる動き（3つのスクエアの画面平面内回転・拡大）から必要な等価行列を
     導出して実装する必要がある（未解決、§8）**。
     2026-12-25 の比較（`screenshots/shell_sync_*`）では、AltanaView は約 0.4〜0.8 秒に
     3つの魔法陣、1.2〜2.0 秒に 3 つの半透明回転スクエア＋上下の白いオーブを表示するが、
     Palladium は 0.08 秒に 1 つの魔法陣、0.93 秒付近に緑の菱形＋平たい多角形＋点しか
     表示できておらず、ビルボード基底・グループ変換・エレメント描画の整合が取れていない。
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

- グループ／サブスケジュール生成直後、AltanaView は生成物へ
  `Effect+0x1c` の値（`eventTime - frameTime`、負の残り時間オフセット）を dt として
  1 回 `FUN_0040e0b0` を呼ぶ。Palladium の旧実装は正の catch-up を渡し、
  さらに同じフレーム末に `dt` でも更新していたため、初回スポーン時刻がずれる可能性がある（要修正）。
- タイムラインの `delta` は「そのレコードを処理した後、次のレコードまで待つ時間」。
  `FUN_004103d0` は毎フレーム最初に `Effect+0x1c -= dt` し、
  `Effect+0x1c < 0` の間レコードを処理して `delta/60` を加算する。
  Shell `main` の `0x03 tgt0`（delta=59）は `tgt0` を**先に生成**し、その後の待ちが 59 フレーム。
  AltanaView の撮影で見える最初の魔法陣の遅れは、Play クリック後の UI 処理遅延も含むため、
  比較時は「Play クリック時刻」ではなく実際のエフェクト開始（最初の描画変化）で
  タイミングを取る必要がある（§6）。
- op `0x01` / `0x56` / `0x31` / `0x32` / `0x20` などは上表の「その他」に含まれ、時間加算のみ。
  ※Shell `main` の `0x3C`（`shwh`）は両 DAT に存在しないため、no-op で挙動差はない。
- 位置引数 `arg` の単位はフレーム（1/60 秒）のまま維持。
- ループは現行の「33ms ごとに 2 回 Update」を維持（Shell の既存検証と合わせる）。
- **スケジュール既定値**: AltanaView.ini は `Schedule=0`（Shell では `main`）。
  Palladium は起動時のみ `ChooseDefaultSchedule` を呼び、`k`/`m` でエフェクトを
  切り替えると前のエフェクトの `g_selectedSchedule` を引き継ぐため、
  Shell でも `tgt0` のままになる不具合があった（2026-12-25 修正: `k`/`m` 切替と
  パネル選択時に `g_selectedSchedule` をクリアし、エフェクトごとに `main` を既定にする）。

### 5.10 ファイル別の変更点

| ファイル | 主な変更 |
|---|---|
| `palladium.h` | `EffectGroup` 拡張（`noAutoEnd`/`persistParticles`/`transformFromParent` 等）、`ChanWord`、レコードヘルパ宣言、共有 DAT 宣言 |
| `effect_channel.cpp` / `.h` | `EvalKeyframe` を AltanaView `FUN_0040f820` のカーソル進行・初回補間・ループ・回転 π 倍に合わせて実装。`MulColor255` を飽和 `(a*b)>>7` に修正 |
| `ffxi_file.cpp` | `g_sharedFile` 読み込み、`FindChunkFallback` 追加 |
| `effect_data.cpp` | `LoadEffectGroup` の3段化、list1〜4 参照解決（list4 `0x01`/`0x05`、`ring`、`0x3A` を含む）、`CreateEffectGroup` の時間ベース化、子グループ生成（`CreateChildGroupFromChunk(..., durationOverride, dormant)`）。list4 `0x05` は `persistParticles`、`0x44/0x53/0x6A` 子は親 lifetimeSec、`0x3C`/list4 `0x01` 子は休眠生成。`ChooseDefaultSchedule` は `main` 優先 |
| `effect_runtime.cpp` | `SpawnParticle` / `ParticleFrameUpdate` / `EvalKeyframe` / `GroupUpdate` / `HandleParticleExpiry` / `BuildParticleMatrix` / `DrawEffectGroup` を新設（`0x67` チャンネル、list3 `0x35–0x37`、タイムライン op `0x3D/0x3E/0x69/0x3F/0x3B/0x57/0x05` を含む）。行列は Rz*Ry*Rx・alt Euler・R*S/S*R・anchor+pos・view 基底・ground 補正を実装。グループ更新は既存粒子更新→スポーン→同フレーム f4b0 の順。旧 `UpdateParticle` / `UpdateParticleSystem` / `DrawParticleSprite` は置換 |
| `effect_elements.cpp` / `.h` | `DrawWithParams` 追加、パーティクル色/UV/上書きテクスチャ対応。ElementA 頂点送り `cnt*3`、ElementB LOD `(int)(lodCount*t)`、色乗算 `>>7`、既定色 `0x80808080`。2パス目 override は ElementA のみ |
| `d3d_gfx.cpp` | 変更なし（`RenderFrame` は `DrawEffectFrame` を呼ぶだけ） |
| `palladium_main.cpp` | 共有 DAT の初期化呼び出し。`k`/`m` のエフェクト切替時に `g_selectedSchedule[0]` をクリアし、`ChooseDefaultSchedule`（`main` 優先）で再選択 |
| `panel.cpp` | パネルからエフェクトを切り替えた際も `g_selectedSchedule[0]` をクリア |
| `tests/engine_tests.cpp` | キーフレーム・`0x67`・anchor 相対 pos・`0x06`・`0x800000` 継承・グループスポーン順の期待値を AltanaView 仕様に更新 |
| `.superpowers/sdd/.../capture/` | AltanaView（`capture.ps1`）と Palladium（`capture_palladium_sync.ps1`）の同刻撮影スクリプトと比較画像（§6）。`tools/` の既存検証スクリプトはそのまま |

## 6. 検証

1. ビルド: `build.bat` / MSBuild Release|Win32 が成功すること。
2. 既存検証: `tools\verify_window.ps1`（起動・タイトル・生存・終了）、
   `tools\verify_panel.ps1`（パネル操作）が通ること。
3. Shell 目視/画像比較（2026-12-25 の失敗を踏まえた必須手順）:
   - AltanaView は `AltanaView.ini` の `[Graphics] Alpha=1` に一時変更し、
     Shell を選択して `Play` を押す（撮影後に `Alpha=0` へ復元する）。
   - AltanaView の `Schedule` は `main`（ini の `Schedule=0`）。
   - Palladium は **必ず `main` スケジュールで再生**する。
     旧実装はエフェクト切替時に前の `g_selectedSchedule` を引き継ぎ、Shell でも
     `tgt0` のままになる不具合があった（§5.9 の修正を参照）。
     撮影スクリプトではタイトルだけでなく、選択中スケジュールが `main` であることを確認する。
   - タイミングは **Play クリック / キー入力時刻ではなく、実際の描画開始（最初の変化）** を
     基準に揃える。AltanaView は Play 押下後に約 0.3 秒の UI 遅延が入るため、
     クリック時刻基準のペアリングは約 1 秒ずれる（2026-12-24〜25 の比較ミス）。
   - タイムスタンプをファイル名に記録して同刻のフレームを並べ、以下を確認する:
     - 約 0.4〜0.8 秒: 3 つの魔法陣が重なって回転する（AltanaView）
       → Palladium は 0.08 秒に 1 つの魔法陣しか出ていない（不一致）
     - 約 1.2〜2.0 秒: 大きさの異なる 3 つの半透明スクエアが Z 軸周りに回転し、
       上下に白いオーブ、周囲に星が出る
       → Palladium は緑の菱形 1 枚＋平たい多角形＋点のみ（不一致）
     - 3.2 秒以降のフェードと残存火花
   - 「時刻ラベルが揃った」「タイミングが一致した」だけでは合格としない。
     形状・枚数・回転方向・画面平面性・透明/加算の見え方まで一致することを確認する。
   - 比較画像は `screenshots/shell_sync_contact.png` と `screenshots/shell_sync_*.png` に保存する
     （2026-12-25 時点は不一致の記録）。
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
6. **検証・調整**: 全カタログ走査での型カバレッジ確認、代表エフェクトのスクリーンショット比較。
   2026-12-25 時点では色変換・LOD は解析で確定済み、残る調整対象はカメラ基底／ビルボードと
   グループ変換の合成、深度ソート、子粒子の追従（§8）。

## 8. 未決事項・要確認（2026-12-25 REA再解析で更新）

解決済み（2026-12-25 に確定）:
- **色 float→byte 変換**: `FUN_0044c55c` は `f<=0 -> 0, f>=1 -> 255, それ以外 (int)(f*255+0.5)`。
  色乗算 `FUN_00401f70` は `min(255, (a*b)>>7)`（0x80 が等倍）。§5.8 に反映。
- **type 0x21 (ElementB) の LOD 選択**: `FUN_0040c4e0` は乱数ではなく
  `(int)(lodCount * particleRatio)`。§5.8 に反映。
- **グループタイマー初期値**: `FUN_0040d5a0` で `+0x50 = +0x58 = duration`、
  `+0x54 = spawnPeriod`、`+0x4c = spawnCount`、`+0x5c = flag79`。§5.7 に反映。
- **list2 0x67**: `pos = -channel * lifetimeSec * 60`（`-pos*...` は誤り）。§5.5 に反映。
- **ElementA 頂点送り**: 1 グループあたり `cnt*3` 頂点（旧 `v += 1+cnt` は誤り）。§5.8 に反映。
- **ElementB/C の2パス目**: エレメント vtable+0xc は `0x40b540`（no-op）で、
  2パス目 override 描画は ElementA のみ。§5.8 に反映。

未解決・要対応:
- **カメラ基底/ビルボードと Palladium の描画空間（最重要）**:
  AltanaView `FUN_0040f8b0` は実行時カメラ基底 `0x45d694` を粒子行列に掛け、
  別途 `0x45d6e0` のカメラ位置で ground 補正を行う。実行時の値は
  `0x45d694`（正規化回転行列）と `0x45d6e0 = (2.253, -1.490, 0.679)`。
  Palladium は D3DTS_VIEW / PerspectiveFovLH で描画するため、AltanaView の行列を
  そのままコピーすると二重変換になる。観測される動き（3 スクエアが画面平面内で
  Z 回転し、大きさが異なる）から必要な等価行列を導出し、Palladium の
  `BuildParticleMatrix`・グループ変換・エレメント描画の一貫したパイプラインを決める。
  試した「view 逆回転を最終行列に 1 回掛ける」案は未検証のままリバート済み。
- **グループ変換 `group+0x60` の合成順序**: AltanaView は子グループ変換を
  `0x6A`/`0x46` で `f8b0` に更新し、描画側でグループ変換と粒子行列をどう合成するかが
  残課題。Palladium の「粒子行列に `g->transform` を左から掛ける」実装は
  子スクエアが斜面/多角形に潰れる原因の候補。`0x46`（arg3=1）と子粒子
  （groupFlags bit0=1）でカメラ基底が二重に掛かる問題を含めて要検証。
- **0x1F / 0x07 の spawn 配置**: 0x1F は `Rz(rec+0x18)*Ry(rec+0x1c)`、
  `rec+0x28==1` 時の `R*cameraBasis` まで含めて式を確定した（§5.5）。
  0x07 も同構造（speed/yaw/pitch + Rz*Ry）で実装したが、Shell では未使用のため
  実機比較は未実施。
- **groupFlags & 0xc0 のビルボード分岐**と**下位ニブル 0xD の変換 `(16,-16,-16)` 分岐**、
  `groupFlags & 0x4000` の固定行列分岐は未実装（Shell は非該当）。
- **`FUN_0040e300` の深度ソート**: particle+0x3A への深度キー書き込みとソートが
  未実装。アルファ重なりの描画順に影響するため要実装。
- **`0x44` / `0x3C` 子の transform アダプタ**: AltanaView は `0x3C`/list4 `0x01` 子を
  `+0x5d=1`、`+0x60` ゼロのまま休眠させ、親粒子状態は `child+0xa0` 経由で扱う。
  Palladium の「粒子状態コピー時に `child->transform` もミラーする」処理は
  AltanaView に無いため、子の追従方法を含めて設計し直す必要がある。
- **`0x72` の外部項**: スタンドアロンでは外部ターゲットが無いため
  `groundValue = rec+4` としているが、AltanaView では外部項が非 0 の可能性がある。
  Shell の見え方比較（スクエアの大きさ・位置）で要実測。
- **`list4 0x05` / 期限切れ粒子**: `FUN_00410090` の粒子再スタート
  （age/ratio/回転/UV/キーフレームカーソルのリセット、`FUN_0040f4b0(..., overrun)`）
  と list4 `0x01` 子の起動タイミングは概要のみ実装。Shell 外での検証が必要。
- **タイムライン生成直後の catch-up**: AltanaView は `Effect+0x1c`（負の残り時間）を
  `FUN_0040e0b0` に渡す。Palladium の正の catch-up + 同フレーム dt 追加は
  初回スポーンが 1 フレームずれる可能性がある（§5.9）。
- **`FUN_0040d790` の `0x72`・`0x30`・`0x55`・`0x4F` 以外のロード処理**:
  グループ変換のファイル回転テーブル（`FUN_00408d10`）、`group+0x48` の意味、
  `chunk+0x10 & 8` の分岐は Shell では非該当だが、一般エフェクトで要検証。
- **キーフレームチャンネルのスロット重複**: Shell `mah2` の list2 `0x2B`(m0cg) と
  `0x2C`(m0cr) が同じ channel 3 を指す件は、AltanaView も記録順に後勝ちで
  上書きする（`ext[ch+1]` カーソルも同時に上書きされる）ことを確認。挙動差の有無を
  実機画像で再確認する。
- **乱数消費順**: 完全一致は目的にしないが、`0x1F`/`0x06` の引数順
  （radius → angle → range）は AltanaView の呼び出し順に合わせた（§5.5）。
- **kind 0x24 `ring` の専用オブジェクト**: 実装済みだが AltanaView 実機比較は未実施。
- **list2 0x3A のエレメント仮想メソッド**: ring 以外は no-op（`FUN_00428130`）で確定。
- **タイムライン op 0x3F / 0x3B / 0x57 / 0x05 の詳細**: 概要実装済み。呼び出し先の
  詳細挙動とカタログ不整合（0x55 未解決 324 件、op 0x03 未解決 13,103 件）は継続確認。
- **AltanaView が処理しない型**: 独自解釈の実装は本設計の範囲外（非目標）。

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
- **list2 `0x67` を実装対象へ変更**（当時 `pos = -pos * lifetimeSec * 60` と記載。
  2026-12-25 の再解析で `pos = -channel * lifetimeSec * 60` に訂正。§5.5 参照）、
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

## 11. 2026-12-25 REA 再解析による確定事項と現状

Shell の見え方が AltanaView と一致しない問題を受け、`AltanaView.exe` を REA で再解析し、
§5.3〜§5.9 の記述を以下の実測に基づいて改訂した。

### 11.1 解析で確定した AltanaView の動作

- **行列構築 `FUN_0040f8b0`**（引数: 粒子、グループ、子/親変換ポインタ、arg3、arg4）:
  - 回転は既定 `Rz * Ry * Rx`。`groupFlags & 0x200` で別の Euler 順。
  - スケールは `groupFlags & 2` なら `R * S`、それ以外は `S * R`。
  - 平行移動は `anchor(グループ変換) + pos(粒子)`。pos は相対座標。
  - 描画直前のカメラ基底は実行時 `0x45d694`（正規化回転行列）、カメラ位置は
    `0x45d6e0 = (2.253, -1.490, 0.679)`、前方向は `0x45d6ec = (-0.9388, 0.2017, -0.2792)`。
    ファイル上はゼロで、起動後に設定される。
  - `flags & 0x4000`、`flags & 0xc0 == 0` かつ（arg3 または `group+0x48 & 8`）で
    ビュー基底を乗算。`flags & 0xc0` にビルボード／ルックアット分岐。
  - arg4 かつ `!(flags & 0x200000)` で ground 補正:
    `len=|C-P|`, `factor=(len+g)/len`, 行列を factor 倍し、
    平行移動は `P*factor - g*normalize(C-P)`（g は `group+0x1d0`）。
  - 下位ニブル `0xD` の分岐は後段で `group+0x60` を乗算。
  - 呼び出し元: グループ描画 `FUN_0040e300` は arg3=`groupFlags&1`, arg4=1。
    `0x33` は arg3=0、`0x46` は arg3=1、`0x53` は arg3=0、`0x6A` は arg3=1、arg4=0。
- **キーフレーム `FUN_0040f820`**: カーソルはキーフレームチャンク `+0x10`（ペア0 が基準/ダミー）。
  実キーは `cursor+8` から。初回区間は現在の `*dest` から pair1 へ `oldRatio` 基準で補間。
  ループは `newRatio > nextTime` の間進む。回転チャンネル `0x12–0x14` は倍率 π。
  終了後カーソルは直前のキーペアへ進む。§5.6 に詳細。
- **生成 `FUN_0040e650`**: 粒子 pos は 0 初期化（anchor は行列側で加算）。
  追従先 NULL かつ `!(flags & 0x800000)` ならグループ変換を粒子 DWORD 0..0x0F にコピー。
  `0x06`/`0x07`/`0x08`/`0x41`/`0x1F`/`0x31`/`0x3B`/`0x3C`/`0x44`/`0x4F`/`0x53`/`0x55`/`0x67`/`0x6A`
  の式を §5.5 に反映（`0x67` はチャンネルへの書き込み、`0x3C` は子を休眠生成、
  `0x44/0x53/0x6A` の子 duration は親 lifetimeSec、末尾で spawnCounter++ と
  `FUN_0040f4b0(particle, spawnDt)`）。
- **毎フレーム `FUN_0040f4b0`**: 年齢・寿命、`dtEff`、`fdt=dtEff*60`、旧 pos を
  0x3D..0x3F に保存して更新後差分を書く。list3 の処理順を §5.6 に反映。
- **グループ更新 `FUN_0040e0b0`**: 既存粒子の更新→期限切れ処理（`FUN_00410090`）→
  削除条件（`group+0x5e==0` のときのみ）→タイマー減算→スポーンループ
  （`0 <= +0x58 && +0x50 < +0x58`、`spawnDt = +0x58 - +0x50`）→
  `+0x5c` 例外→終了条件（`+0x5c==0 && particleCount==0 && +0x50<0`）。
  §5.7 に詳細。
- **各関数の役割**:
  - `FUN_0040d5a0`: `+0x4c=spawnCount, +0x50=+0x58=duration, +0x54=spawnPeriod,
    +0x5c=(chunk[0x79]==0x10), +0x5d=+0x5e=0`。
  - `FUN_00410090`: list4 `0x01` は子へ 0x42 DWORD コピー＋`FUN_0040e600(child, age-lifetime)`。
    list4 `0x05` は粒子の age/ratio/回転/UV/キーフレームカーソルをリセットして
    `FUN_0040f4b0(..., overrun)` で再スタート。
  - `FUN_0040d790`: list4 `0x05` で `persistParticles=1`、list4 `0x01`/list2 `0x3C` の
    子は休眠（duration=0, +0x58=-4.0, +0x5c=1, +0x5d=1）。
  - `FUN_00401f70`: 色乗算 `min(255, (a*b)>>7)`。`FUN_0044c55c`: float→byte 飽和。
  - `FUN_0040c4e0` (ElementB): LOD `(int)(lodCount*ratio)`、vtable+0xc は no-op。
  - `FUN_0040bb80` (ElementA): 頂点送り `cnt*3`。
  - `FUN_004103d0`: delta はレコード処理後に加算。生成直後の catch-up は
    `Effect+0x1c` の**負**オフセット。
- **Shell データの再確認**: 14 個の type 5 グループ。`main` は op `0x01`、`0x56`、
  `0x3C shwh`、`0x31`、`0x03 tgt0`（delta=59）、`0x32`。グループ flags は主に 1、
  tam2 のみ 0、yur0/pik3 は `0x00800001`、spe0 は `0x01000001`。
  `0x16` アルファは親 0、子 mah2=0x80 / tam1=0x50 / yur0=0x28。
  pik3 の `0x1F` レコードは `rec+4=0.2, +8=0.55, +0xc=1, +0x10=0.29, +0x14=1,
  +0x18=-π/2, +0x1c=+π/2, +0x20=0, +0x24=π, +0x28=1, +0x2c=7`。
  mah2/tam1/yur0/pik3 は `s1pt` 点テーブルを使用。

### 11.2 設計書と実装への反映状況

- 設計書: §5.3〜§5.9 を上記の実測に合わせて書き換え、§5.10・§6・§7・§8・§10 を更新した。
- コード（未コミット）: `EffectChannel` のキーフレーム／色乗算、`BuildParticleMatrix`、
  `SpawnParticle` の各式、グループ更新順と期限切れ処理、`CreateChildGroupFromChunk`、
  ElementA/B 描画、スケジュール既定値リセット、単体テスト期待値を更新。
  単体テスト 43 件は通過。
- **未達**: 2026-12-25 の同刻比較（`screenshots/shell_sync_*`）では、AltanaView が
  約 0.4〜0.8 秒に 3 つの魔法陣、1.2〜2.0 秒に 3 つの半透明回転スクエア＋上下オーブ＋星を
  表示するのに対し、Palladium は 1 つの魔法陣、緑の菱形＋平たい多角形＋点に留まる。
  カメラ基底とグループ変換の合成順、ビルボード空間、深度ソート、子粒子追従が未解決（§8）。
  過去の「同一タイミング」比較は AltanaView の UI 遅延と Palladium の
  `g_selectedSchedule` 引継ぎにより不正確だったため、§6 の手順で再実施する必要がある。
  未検証のまま view 逆回転を足す変更は行わず、リバート済み。
