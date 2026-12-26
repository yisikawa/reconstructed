# AltanaView エフェクト処理 構造設計書（REA 解析ベース）

- 日付: 2026-12-25
- 対象バイナリ: `D:\tool\AltanaView-unpacked\AltanaView.exe`（UPX 展開版）
- 解析手段: REA（Ghidra）による逆コンパイル／逆アセンブル、および実行時メモリ観測
- 位置づけ: Palladium 側の設計書とは独立した、**AltanaView 実装の構造リファレンス**
- 表記: アドレスはイメージ仮想アドレス。オフセットは明記しない限り構造体先頭からのバイトオフセット

---

## 1. 全体構造

AltanaView のエフェクト処理は、DAT の type 5 グループを
「汎用チャンネル・プログラム」として実行する階層構造になっている。

```
[Effect / スケジュール]
  FUN_004103d0        タイムライン更新
  FUN_00410350        サブスケジュール生成
        |
        | type 5 グループ生成・ロード
        v
[EffectGroup]
  FUN_0040d5a0        コンストラクタ
  FUN_0040d790        ロード／コンパイル
  FUN_0040e0b0        毎フレーム更新
  FUN_0040e580        グループ変換初期化
  FUN_0040e600        子グループ一括スポーン
  FUN_0040e650        パーティクル生成（list2）
        |
        v
[Particle]
  FUN_0040f4b0        毎フレーム更新（list3）
  FUN_0040f820        キーフレーム補間
  FUN_0040f8b0        描画行列構築
  FUN_00410090        寿命切れ処理
        |
        | 描画
        v
[Group 描画]
  FUN_0040e300        行列構築・深度ソート
  FUN_0040e460        グループ描画／レンダーステート
        |
        v
[EffectElement]
  ElementA  FUN_0040bb80
  ElementB  FUN_0040c4e0
  ElementC  FUN_0040ca50
  ring      FUN_0040d160
```

共通の数値・色処理:

| 関数 | 役割 |
|---|---|
| `FUN_00401f70` | 色乗算 `min(255, (a * b) >> 7)`（`0x80` が等倍） |
| `FUN_0044c55c` | float→byte 変換（`<=0→0`, `>=1→255`, それ以外 `(int)(f*255+0.5)`） |

---

## 2. データ構造

### 2.1 レコードヘッダ

list1〜list4 のレコードは先頭 DWORD が以下のビットフィールドになっている。

```
bits  0..7 : type
bits  8..12: レコード長（DWORD 単位、rec[1] & 0x1f）
bits 13..31: チャンネルオフセット（拡張領域先頭からの DWORD オフセット）
```

- レコード長は `((rec[1] & 0x1f) * 4)` バイト。
- `type == 0` がリスト終端。
- チャンネルは DWORD オフセットであり、スロット番号ではない。

### 2.2 EffectGroup（type 5 グループ）

確認済みの主なフィールド:

| オフセット | 型/内容 | 説明 |
|---|---|---|
| `+0x00..` | chunk 関連 | 元チャンクへの参照・コピー領域 |
| `+0x08` | pointer | Effect（タイムライン）オブジェクトへの参照。`Effect+0x10` 先の文脈チェーンが変換テーブル・`0x72` の参照元 |
| `+0x10` | pointer | 元 chunk 参照（粒子 `0x41` へこの DWORD がコピーされる） |
| `+0x20` | list1 ポインタ | list1 先頭 |
| `+0x24` | list2 ポインタ | list2 先頭（生成・ロードで走査） |
| `+0x28` | list3 ポインタ | list3 先頭（毎フレーム更新で走査） |
| `+0x2c` | list4 ポインタ | list4 先頭（ロード・期限切れで走査） |
| `+0x48` | DWORD | type 5 ヘッダ `chunk+0x10` の値。bit0-1: 変換テーブル index のシフト量選択（`&3==1` なら `>>4`、それ以外 `>>10`）。bit3 (`&8`): 変換リセット抑止および `f8b0` の粒子先頭変換乗算条件 |
| `+0x4c` | int `spawnCount` | `chunk[0x78] + 1`。1 回のスポーンで生成する数 |
| `+0x50` | float 寿命カウンタ | 初期値 `duration`。毎フレーム `dt` を減算 |
| `+0x54` | float `spawnPeriod` | `(u16(chunk+0x76) + 1) / 60`（秒） |
| `+0x58` | float 次スポーン時刻 | 初期値 `duration`。スポーンループで更新 |
| `+0x5c` | byte `flag79` | `chunk[0x79] == 0x10`。lifetime 0 のときクリア |
| `+0x5d` | byte `transformFromParent` | 親粒子から変換を引き継ぐ子で立つ |
| `+0x5e` | byte `persistParticles` | list4 `0x05` で立つ。期限切れ粒子を残して再利用する |
| `+0x60` | 4×4 float 行列 | グループ変換。子グループの追従変換に使う |
| `+0xa0` | 0x42 DWORD 領域 | 親粒子状態のコピー先（`0x3C`/`0x44`/list4 `0x01`） |
| `+0x120..+0x128` | float[3] | 追従対象 `0x45` 用のオフセット位置 |
| `+0x12c..+0x134` | float[3] | 追従対象 `0x47` 用の回転加算値 |
| `+0x138..+0x140` | float[3] | 追従対象 `0x49` 用のスケール乗算値 |
| `+0x1a0` | pointer | 追従対象ポインタ。スタンドアロンでは NULL |
| `+0x1a8` | DWORD `groupFlags` | type 1 レコードの描画・追従フラグ（`f8b0` が参照） |
| `+0x1ac..+0x1b4` | float[3] `anchor` | 基準位置。`f8b0` で粒子 pos に加算される |
| `+0x1b8` | EffectElement* | 描画エレメント |
| `+0x1bc` | int `particleStride` | `extraBytes + 0x108` |
| `+0x1c0` | int `extraBytes` | type 1 レコード `rec[0x20] & 0xff` |
| `+0x1c4` | int `spawnCounter` | スポーンごとにインクリメント |
| `+0x1c8` | float `lifetimeSec` | type 1 レコード `u16(rec+0x22) / 60` |
| `+0x1cc` | DWORD `blendFlags` | list2 `0x1E` のブレンド設定 |
| `+0x1d0` | float `groundValue` | `0x30` / `0x72` で設定される ground 補正値 |
| `+0x1d4` | pointer | `0x55` override テクスチャオブジェクト |

グループは読み込み時に type 5 チャンクの `chunk+0x90..end` を所有コピーし、
`chunk+0x80..0x8C` のリストオフセットをコピー基準へ再配置する。
すべてのレコード参照書き換えはこのコピー上で行う。

### 2.3 Particle（パーティクル）

以下は **DWORD インデックス**である（バイトオフセットは ×4）。
固定部は DWORD `0x00..0x41`（`0x108` バイト）で、拡張部は DWORD `0x42` から始まる。
1 粒子のストライドは `0x108 + extraBytes`（`extraBytes` は type 1 レコード由来）。

| DWORD オフセット | 内容 |
|---|---|
| `0x00..0x0F` | グループ変換 `group+0x60` のコピー。生成時は追従対象 NULL ならコピーし、毎フレーム更新時は追従対象 NULL かつ `groupFlags & 0x00800000 == 0` のとき更新される |
| `0x10..0x1F` | 描画用 4×4 行列（`FUN_0040f8b0` が構築） |
| `0x20..0x22` | position（相対座標。生成時 0、anchor は行列構築時に加算） |
| `0x23..0x25` | rotation XYZ |
| `0x26..0x28` | scale XYZ（既定 1.0） |
| `0x29..0x2C` | color R,G,B,A（float 0..1） |
| `0x2D..0x2E` | UV オフセット U,V |
| `0x2F..0x32` | ElementC 用の重み配列（float[4]。`FUN_0040ca50` が読み出す） |
| `0x33..0x36` | `0x55` テクスチャ色（RGBA float） |
| `0x37..0x39` | `0x55` テクスチャパラメータ（3 float） |
| `0x3A` | 深度ソート用キー（`FUN_0040e300` が書き込む） |
| `0x3B` | 経過秒（age） |
| `0x3C` | 寿命比（ratio 0..1） |
| `0x3D..0x3F` | 前フレーム位置差分（`dtEff != 0` のとき更新） |
| `0x40` | 所属グループポインタ |
| `0x41` | `group+0x10` の DWORD（元 chunk 参照） |
| `0x42..` | 拡張領域 |

拡張領域のアクセス規則:

- ベクトルチャンネル: `ext[ch..ch+2]` の 3 float。
- キーフレームチャンネル: `ext[ch+1]` にキーフレームカーソル（チャンク `+0x10`）を保持。
- チャンネルカーソルはパーティクルごとに独立している。

### 2.4 EffectElement（エレメントオブジェクト）

エレメントは種類ごとに vtable を持つオブジェクトで、vtable のレイアウトは共通している。

| vtable オフセット | 役割 | 実体（vtable ダンプで確認） |
|---|---|---|
| `+0x00` | デストラクタ | Ring: `0x40d580`、A: `0x40c2c0`、B: `0x40c840`、C: `0x40d090` |
| `+0x04` | `ElementCommand(arg)`（list2 `0x3A`） | Ring: `0x40d0f0`、A/B/C: `0x428130`（no-op） |
| `+0x08` | Draw（粒子行列・色・UV で描画） | A: `0x40bb80`, B: `0x40c4e0`, C: `0x40ca50`, Ring: `0x40d160` |
| `+0x0c` | 2 パス目 override Draw | A: `0x40bf00`、B/C/Ring: `0x40b540`（no-op） |

vtable の実体アドレス:

- Ring: `0x451e5c` → `[0x40d580, 0x40d0f0, 0x40d160, 0x40b540]`
- ElementC: `0x451e6c` → `[0x40d090, 0x428130, 0x40ca50, 0x40b540]`
- ElementB: `0x451e7c` → `[0x40c840, 0x428130, 0x40c4e0, 0x40b540]`
- ElementA: `0x451e8c` → `[0x40c2c0, 0x428130, 0x40bb80, 0x40bf00]`

vtable の実体:

| kind | 型 | vtable | Draw |
|---|---|---|---|
| `0x0B` | ElementA（type `0x1F`） | `0x451e8c` | `FUN_0040bb80` |
| `0x0E` | ElementB（type `0x21`） | `0x451e7c` | `FUN_0040c4e0` |
| `0x1D` | ElementC（type `0x25`） | `0x451e6c` | `FUN_0040ca50` |
| `0x24` (`'ring'`) | Ring | `0x451e5c` | `FUN_0040d160` |

エレメント生成の分岐（list2 type 1 の kind）:

- `0x0B` → ElementA、`0x0E` → ElementB、`0x1D` → ElementC
- `0x3D` → サウンドエレメント
- `'dist'` + `0x22` → エレメントなし
- `'ring'` + `0x24` → Ring オブジェクト（0x24 バイト、vtable `0x451e5c`）
- その他の kind → エレメントなし

### 2.5 Effect / スケジュール

確認済みの Effect 側フィールド:

| オフセット | 説明 |
|---|---|
| `+0x15` | ターゲットスケジュール有効フラグ（タイムライン op `0x3C` の条件） |
| `+0x1c` | 残り時間。負の値が「次にレコードを処理すべき時刻を過ぎた量」を表す |
| `+0x20` | タイムライン終了フラグ（`0x3B`/`0x69` 等で立つ） |

スケジュールは type 7 チャンクから生成され、複数の type 5 グループを
`groups` 配列で保持する。

### 2.6 実行時カメラ定数と DX9 3D 描画パイプライン

| アドレス | 内容 |
|---|---|
| `0x45d594` | D3DTS_PROJECTION に設定される射影行列（SetTransform 状態 3） |
| `0x45d614` | D3DTS_VIEW に設定されるビュー行列（SetTransform 状態 2） |
| `0x45d654` | ビュー行列の逆行列（camera-to-world）。`0x40e0b0` の下位ニブル `0xD` 分岐で使用 |
| `0x45d694` | カメラ基底行列。行が right / up / forward 軸に対応（row2 は `0x45d6ec` と一致） |
| `0x45d6e0` | カメラ位置（eye） |
| `0x45d6ec` | カメラ前方向（forward） |
| `0x45d710` | 固定機能ライト（`D3DLIGHT9`、`SetLight(0, 0x45d710)` で設定） |

ファイル上はゼロで、起動後にランタイムが書き込む。

#### 実行時キャプチャ値（既定カメラ）

射影行列 `0x45d594`:

```
 1.501938   0          0          0
 0          1.830488   0          0
 0          0         -1.001957  -1
 0          0         -0.125245   0
```

- 右辺系（RH）の透視射影。`_34 = -1`、`_33 < 0`。
- `yScale = 1 / tan(fovY / 2) = 1.830488` より `fovY = 1.0 rad`（約 57.3°）。
- `aspect = yScale / xScale = 1.21875`。
- `near = 0.125`、`far = 64.0`（`_43 / _33 = near`、`_33 = -far / (far - near)`）。

ビュー行列 `0x45d614`:

```
-0.285057  -0.193363   0.938810  0
 0.000001  -0.979449  -0.201732  0
 0.958516  -0.057504   0.279188  0
-0.008192  -0.984841  -2.605192  1
```

- 右辺系（RH）の view。`0x45d6e0 = (2.252995, -1.49013, 0.678575)`。
- `0x45d6ec = (-0.938802, 0.20173, -0.279194)` は view の第 3 列の符号反転、
  すなわちカメラの前方向。
- `0x45d654` は `view` の逆行列（camera-to-world）で、回転部は view の列
  （カメラ軸 xaxis / yaxis / zaxis）、平行移動は eye になる。

カメラ基底 `0x45d694`:

```
-0.285056   0          0.958511  0
 0.193360   0.979438   0.057504  0
-0.938802   0.201730  -0.279194  0
 0          0          0         1
```

- 行ベクトル規約で行がカメラの right / up / forward 軸。
- view 回転部を `V`、`diag(1,-1,-1)` を `D` とすると
  **`B * V = D`、`B = D * V^T`**（実行時行列で確認）。
  単純な転置ではなく Y/Z の符号反転が含まれる。

#### 固定機能パイプラインの構成

1. AltanaView は D3D9 の固定機能パイプライン（シェーダなし）で描画する。
   `D3DTS_VIEW = 0x45d614`、`D3DTS_PROJECTION = 0x45d594` を描画前に
   `SetTransform` で設定する（`0x407f20`、`0x40b350`、`0x40b7a0`）。
2. **`D3DTS_WORLD` は粒子ごとに設定されない**（単位行列のまま）。
   粒子の world 変換は CPU 側で頂点ごとに
   `D3DXVec3TransformCoord(vertex, particle+0x40)` を実行して行う。
   GPU の固定機能は view と projection のみを適用する。
   - ElementA 1 パス目 (`0x40bb80`): FVF `0x152`、ストライド `0x24` の動的 VB。
     各頂点位置を粒子行列で `TransformCoord`、法線は 0、色は粒子色×頂点色、
     UV は頂点 UV＋粒子 UV オフセット。
   - ElementA 2 パス目 (`0x40bf00`): 法線由来 UV 用に
     `particleMatrix * view(0x45d614) * RotationYawPitchRoll(TEXPARAM)` を合成し、
     法線をカメラ空間へ変換して正規化・`+0.5` する。位置も同様に CPU 変換。
   - ElementB (`0x40c4e0`): 位置を `Vec3TransformCoord`。
   - ElementC (`0x40ca50`): 重み付き合成した位置を `Vec3TransformCoord`。
   - Ring (`0x40d160`): リング頂点を生成して `Vec3TransformCoord`。
3. 描画前後で `CreateStateBlock` によりデバイス状態を保存・復元する
   （`0x407f20`、`0x40b350`、`0x40b7a0`）。ライトは `0x45d710` を設定する。
4. 深度順序は `FUN_0040e300` が描画前に構築する RenderList で決める。
   粒子行列の平行移動 `M[3][0..2]` とカメラ前方向 `0x45d6ec..0x45d6f4` の内積を
   深度キーとし、降順に並べる。
5. `0x45d694` を粒子行列に右乗算してビルボードにすると、
   GPU の view 適用後は `local * B * V = local * D` となり、
   カメラ回転が相殺され Y/Z が反転したカメラ空間ビルボードになる。
6. 下位ニブル `0xD` 分岐では
   `group+0x60 = Scaling(16,-16,-16) * 0x45d654 = Scaling * view^{-1}`。
   GPU の view 適用で `view^{-1} * view` が相殺されるため、
   このグループはカメラ位置・回転に依存しない view 空間（画面空間）描画になる。

Palladium では同じ固定機能パイプライン（FVF、動的 VB / `DrawPrimitiveUP`、
CPU world 変換、GPU view/projection）を採用し、view/projection を
AltanaView の実行時行列と同等に設定する（構造設計書 §6.3）。

---

## 3. 関数構造と責務

### 3.1 グループのライフサイクル

#### `FUN_0040d5a0`（コンストラクタ）

引数に応じてグループを初期化する。

- `+0x4c = spawnCount`
- `+0x50 = +0x58 = duration`
- `+0x54 = spawnPeriod`
- `+0x5c = (chunk[0x79] == 0x10)`
- `+0x5d = +0x5e = 0`

#### `FUN_0040d790`（ロード／コンパイル）

type 5 チャンクを読み込み、実行可能なグループを構築する。
list1（`+0x20`）は末尾まで走査するだけで、実行時の処理対象は list2（`+0x24`）と
list4（`+0x2c`）である。

**list2 の処理:**

- type 1:
  - `groupFlags = rec+4` → `group+0x1a8`
  - `anchor = rec+0x14/+0x18/+0x1c` → `group+0x1ac/+0x1b0/+0x1b4`
  - `id = rec+0x0c`, `kind = rec[0x21]`（0x0B→0x1F, 0x0E→0x21, 0x1D→0x25）
  - `extraBytes = rec[0x20] & 0xff` → `group+0x1c0`、
    `particleStride = extraBytes + 0x108` → `group+0x1bc`、
    `lifetimeSec = u16(rec+0x22) / 60` → `group+0x1c8`
  - `lifetimeSec == 0` なら `group+0x5c = 0`
  - エレメントの生成:
    - `'dist'` + kind `0x22` → エレメントなし
    - kind `0x3D` → サウンドエレメント（`FUN_004066f0`）
    - `'ring'` + kind `0x24` → 0x24 バイトの Ring オブジェクトを `new` し、
      vtable `0x451e5c`、sides 既定値 8 に設定
    - kind `0x1F` → `FUN_0040b9d0`（ElementA ファクトリ）
    - kind `0x21` → `FUN_0040c360`（ElementB ファクトリ）
    - kind `0x25` → `FUN_0040c890`（ElementC ファクトリ）
    - エレメントチャンクは現在 DAT を優先し、無ければ共有 DAT（`DAT_0045d7c4`）を検索
- type `0x1E`: `blendFlags = rec+4` → `group+0x1cc`
- キーフレームバインド（`0x21–0x2F`, `0x33–0x36`, `0x59–0x5B`）:
  type `0x19` チャンクを現在 DAT から検索し、`rec+8` に `chunk+0x10` を格納
- `0x3A`: `(*(element->vtable+4))(rec+4)` を呼ぶ（エレメント NULL チェックなし）
- `0x4F`: type `0x3E` チャンクを現在 DAT → 共有 DAT で検索し `rec+8` に格納
- `0x55`: type `0x20` チャンクを現在 DAT → 共有 DAT で検索し、テクスチャを
  生成して `group+0x1d4` に保持
- `0x30`: `groundValue = rec+4` → `group+0x1d0`
- `0x72`: `groundValue = rec+4 + (外部値 * 0.25)` → `group+0x1d0`。
  外部値は `group+0x08`（Effect）の `+0x10` から始まる変換文脈チェーンの
  `+0x10 → +0xc → +0x08 → +0x1c` の先にあるポインタが指す float
  （`**(float**)(...+0x1c)`）を読む
- `0x3C`: type 5 子チャンクを現在 DAT から検索し、休眠子グループを生成して
  `rec+8` に格納する。子には `+0x58 = -4.0`、`+0x5c = 1`、`+0x5d = 1` を設定
- `0x44`/`0x53`/`0x6A`: type 5 子チャンクを現在 DAT から検索し、ポインタを
  `rec+8` に格納（子グループ本体はパーティクル生成時に作る）

**list4 の処理（list2 の走査後）:**

- type `0x01`: type 5 子チャンクを現在 DAT から検索し、休眠子グループを生成して
  `rec+8` に格納。子には `+0x58 = -4.0`、`+0x5c = 1`、`+0x5d = 1` を設定
- type `0x05`: `group+0x5e = 1`
- type `0x04` / `0x07`: 処理しない

**末尾のグループ変換初期化（list4 走査後）:**

- `group+0x5d == 0` かつ `group+0x1a0 == 0`（追従対象なし）のとき:
  - `flags = *(DWORD*)(group+0x48)` を読み、`(flags & 3) == 1` なら
    `index = (flags >> 4) & 0x3f`、それ以外は `index = (flags >> 10) & 0x3f`
  - `group+0x08` は Effect（タイムライン）オブジェクト（vtable `0x451eb0`）。
    変換テーブルはその `+0x10` 先の文脈チェーン
    `Effect+0x10 → +0xc → +0x08 → +0x18` から
    `entry = table + index * 0x1a` を求める。
    `0x72` の外部値は同チェーンの `+0x08 → +0x1c` が指す float。
  - 変換スロット行列 `slot = [group+8 → +0x10 → +0xc].+0x0c + 0x28 + entry.byte0 * 0xa8`
    を取る（4×4 行列）。
  - `T = D3DXMatrixTranslation(entry+0x0e, entry+0x12, entry+0x16)` を生成し、
    `D3DXMatrixMultiply(&group+0x60, T, slot)` で `group+0x60 = T * slot` とする。
  - `(flags & 8) == 0` なら `group+0x60` の回転／スケール 12 DWORD
    （`+0x60..+0x8f`）をゼロ化し、対角成分（+0x60/+0x74/+0x88）を 1.0 に設定する。
    平行移動行 `+0x90..+0x9c` は保持される。
  - `groupFlags & 0x20000` なら
    `D3DXMatrixMultiply(&group+0x60, 0x45d694, &group+0x60)` で
    カメラ基底を前乗算する。

**変換テーブルの供給元:** `Effect+0x10` 先の変換文脈ルート（vtable `0x451ecc`）は
`FUN_0040a670` が生成し、`FUN_00408c50` → `FUN_00405950` で対象文脈の
ロード済みチャンクリストから type `0x29` チャンク（`BL=0x29`）を検索する。
見つかれば `FUN_00408c00` が `'tar '` チャンクをラップし、スロット列を
`FUN_00408d60` / `FUN_00408ed0` で構築する。無ければ `FUN_00408b60` の
ゼロ初期化既定テーブルになる。既定対象文脈の `'tar '` チャンクは
`+0x12` の u16 count（93）、`+0x14` に count×0x1e のエントリ列、
`+0x18 + count*0x1e` に変換テーブル 128 エントリ（0x1a バイト刻み）、
変換テーブル + 0xd00 に外部値 float（`-1.04f`）を持つ。エフェクト DAT には
type `0x29` が含まれないため、このデータは対象／モデル文脈側から供給される。

同じ変換テーブル参照は `FUN_00408d10` にも実装されている。呼び出し側が渡した
出力行列ポインタへ、上記と同じ `T * slot` を書き込む（`FUN_0040e580` から
`group+0x60` に対して使われる）。

#### `FUN_0040e580`（list1 `0x11` 変換初期化）

list1 の `0x11`（`rec+4 != 0`）が存在するとき、グループ更新のたびに呼ばれる。
追従対象 NULL かつ `+0x5d == 0` のとき、`FUN_00408d10` で
`group+0x60 = Translation(entry) * TransformSlot(entry.byte0)` を書き込み、
`(flags & 8) == 0` なら線形部を消して平行移動だけ残す。
`groupFlags & 0x20000` なら `0x45d694 * group+0x60` を前乗算する。

### 3.2 グループ更新

#### `FUN_0040e0b0`（毎フレーム更新）

処理順は以下のとおり。

1. list1 を走査し、`0x11`（`rec+4 != 0`）なら `FUN_0040e580` を呼ぶ。
   `groupFlags & 0xF == 0xD` のときは
   `group+0x60 = D3DXMatrixScaling(16,-16,-16) * 0x45d654` を設定する。
2. 既存パーティクルを先頭から `FUN_0040f4b0(group, particle, dt)` で更新する。
   - 戻り値（alive）が 0 なら `FUN_00410090(group, particle)` を呼ぶ。
   - `group+0x5e == 0` のときだけ削除対象としてカウントし、最後に一括 `memmove` する。
3. `group+0x50 -= dt`。
4. `0 <= group+0x58 && group+0x50 < group+0x58` の間、スポーンループを回す:
   - `spawnDt = group+0x58 - group+0x50`
   - `spawnCount` 個の粒子を `FUN_0040e650(group, particle, spawnDt)` で生成する
     （`e650` の末尾で `FUN_0040f4b0(particle, spawnDt)` が呼ばれる）
   - `group+0x5c == 0` または `group+0x54 <= group+0x58` なら
     `group+0x58 -= group+0x54`、そうでなければ
     `group+0x50 = group+0x54 + group+0x50`
5. 終了条件:
   `group+0x5c == 0 && particleCount == 0 && group+0x50 < 0` なら終了。

### 3.3 パーティクル生成

#### `FUN_0040e650`（list2 による生成）

- 粒子をゼロ初期化し、`scale = 1.0`。
- 追従対象 NULL なら `particle[0x00..0x0F]` に `group+0x60` をコピーする
  （この生成時コピーには `0x00800000` の判定はない。同フラグの判定は
  `FUN_0040f4b0` の毎フレーム更新側で行う）。
- `particle[0x40] = group`, `particle[0x41] = group->id`。
- `pos` は 0 から開始する（anchor は生成時に加えない）。
- list2 を走査し、下記の型を処理する。レコードは `rec+0` の type で分岐し、
  `RecChannel` は `(rec[0] >> 13)` の DWORD オフセットとして
  `particle[0x42 + ch]` を指す。
- 走査後に `spawnCounter++` し、末尾で `FUN_0040f4b0(group, particle, spawnDt)` を呼ぶ。

主な list2 処理:

| type | 処理 |
|---|---|
| `0x02/0x0B/0x12` | `ext[ch..ch+2]` に固定 float を設定 |
| `0x03/0x0C/0x13` | `ext[i] += uniform(-rec_i, +rec_i)` |
| `0x06` | 球面配置: `radius = rec+8 + rand*rec+4`, `yaw = rand*2π`, `pitch = rand*(π/2)-π/2`、`pos += (cos(pitch)cos(yaw), sin(pitch), cos(pitch)sin(yaw))*radius` |
| `0x07` | `rad = rec+8 + Rand01()*rec+4`、`yaw = Rand01()*2π`、`pitch = Rand01()*(π/2)-π/2`、`R = Rz(rec+0x18)*Ry(rec+0x1c)`、`v = (cos(pitch)cos(yaw)*rec+0xc, sin(pitch)*rec+0x10, cos(pitch)sin(yaw)*rec+0x14) * rad`、`pos += TransformNormal(v, R)`（チャンネルは変更しない） |
| `0x08/0x41` | 正規化 `pos` を `ext[ch..ch+2]` に加算（`0x41` は `rec+4 * Rand01()`） |
| `0x09/0x0A` | 初期回転（固定／乱数振幅） |
| `0x0F/0x10/0x11` | 初期スケール（固定／各軸乱数／共通乱数） |
| `0x16/0x17/0x18` | 初期色（固定／各成分乱数／RGB 共通乱数） |
| `0x1F` | 螺旋配置。`rad = rec+8 + Rand01()*rec+4`、`angle = (rec+0x2c==0) ? Rand01()*2π : spawnCounter*2π/(rec+0x2c+1)`、`range = rec+0x20 + uniform(-rec+0x24,+rec+0x24)`、`R = Rz(rec+0x18)*Ry(rec+0x1c)`、`rec+0x28==1 && (groupFlags & 0xc)!=0xc` なら `R = R * 0x45d694`、`pos += TransformNormal(v, R)` |
| `0x21–0x2F, 0x33–0x36, 0x59–0x5B` | `ext[ch+1]` にキーフレーム先頭ポインタ（type `0x19` の `+0x10`）を設定 |
| `0x31` | `ext[ch..ch+2]` に `Rand01() * rec+4` を全軸加算 |
| `0x3B` | `(spawnCounter+1) * rec_i` を回転各軸へ加算し、さらに各軸 `+π` |
| `0x3C` | 子へ粒子固定部 0x42 DWORD をコピーし、`FUN_0040e600(child, spawnDt)` を実行 |
| `0x44/0x53/0x6A` | 子グループを生成（`duration = 親の lifetimeSec`、親 `group+0x1c8`）。生成直後に子の loader `FUN_0040d790`（vtable+4）を呼び、`child+0x5c = parent+0x5e` を設定。`0x44` は粒子固定部 0x42 DWORD を子 `+0xa0` へコピーし、`child+0x5d` は 0 のまま、`f8b0` は呼ばない（`child+0x60` は loader の変換テーブル結果）。`0x53`/`0x6A` は子 `+0x5d=1`、`FUN_0040f8b0(parent, child+0x60, arg3=(type==0x6A), arg4=0)` を実行する（`0x53` は `arg3=0`、`0x6A` は `arg3=1`） |
| `0x45/0x47/0x49` | 追従対象ポインタ `group+0x1a0` が非 NULL のときのみ実行（下記） |
| `0x4F` | type `0x3E` 点テーブルの `chunk+0x10` 個のうち `(spawnCounter % count + 2) * 0x10` 番目の XYZ を `pos` に加算 |
| `0x55` | TEXPARAM(`particle[0x37..0x39]`) = `rec+4/+8/+0xc`、TEXCOLOR(`particle[0x33..0x36]`) = `rec+0x20/+0x21/+0x22/+0x23` の各バイト/255 |
| `0x67` | `pos = -ext[ch] * lifetimeSec * 60`（参照元はチャンネルベクトル） |

追従対象レコード（`0x45/0x47/0x49`）の詳細:

- 実行条件は `group+0x1a0 != NULL`。NULL のときは読み飛ばす。
- `0x45`: `group+0x120/+0x124/+0x128` と追従対象 `+0x1ac/+0x1b0/+0x1b4` の和を
  基準にする。`groupFlags & 0xF == 0xD` のときはその値を `pos` に直接代入する。
  それ以外は座標変換した結果を `D3DXMatrixTranslation` で粒子先頭
  `particle[0x00..0x0F]`（グループ変換コピー）へ書き込む。
- `0x47`: `group+0x12c/+0x130/+0x134` を回転各軸へ加算する。
- `0x49`: `group+0x138/+0x13c/+0x140` をスケール各軸へ乗算する。

キーフレームカーソルの重複:

- バインド可能な型（`0x21–0x2F`, `0x33–0x36`, `0x59–0x5B`）は、list2 の
  レコード順に `ext[ch+1]` へポインタを書き込む。
- 同一チャンネルを複数レコードが指す場合、**後から現れるレコードのポインタが
  最終値を上書きする**。カーソルは `ext[ch+1]` に 1 つだけ保持されるため、
  先のレコードのキーフレーム列は評価されない。

#### `FUN_0040e600`（子グループ起動）

子グループへ `spawnCount` 個の粒子を生成し、各粒子に `dt` で
`FUN_0040e650` 経由の初回更新を行う。`FUN_0040e650` からの呼び出しは
`0x3C` 分岐（`0x40f2e9`）のみで、list4 `0x01` は期限切れ処理
`FUN_00410090` から起動される。`0x44`/`0x53`/`0x6A` は即時起動せず、
子グループ自身のスポーンタイマーで起動される。

### 3.4 パーティクル更新

#### `FUN_0040f4b0`（毎フレーム更新）

0. 追従対象 `group+0x1a0 == NULL` かつ `(groupFlags & 0x00800000) == 0` なら、
   `particle[0x00..0x0F]` に `group+0x60` をコピーし直す
   （`0x00800000` はこの毎フレーム更新コピーのみを抑止する）。
1. `oldAge = particle[0x3B]`, `newAge = oldAge + dt`。
2. `lifetime == 0` または `newAge < lifetime` なら:
   `alive = 1`, `ratio = (lifetime == 0) ? 0 : newAge / lifetime`, `dtEff = dt`。
3. 寿命超過なら:
   `alive = 0`, `ratio = 1.0`。
   `lifetime <= oldAge` なら `dtEff = 0`、そうでなければ `dtEff = lifetime - oldAge`。
4. `dtEff != 0` なら更新前の `pos` を `particle[0x3D..0x3F]` に保存する。
5. `fdt = dtEff * 60.0f` として list3 を評価する。
6. `dtEff != 0` なら `particle[0x3D..0x3F] = pos - oldPos`。
7. `particle[0x3B] = newAge`, `particle[0x3C] = ratio` を保存し、`alive` を返す。

list3 の処理:

| type | 処理 |
|---|---|
| `0x02/0x05/0x08` | `ch` のチャンネルベクトル×`fdt` を pos/rot/scale に加算 |
| `0x03/0x06/0x09` | チャンネルベクトルへ `rec` の値×`fdt` を加算 |
| `0x0F–0x21` | `FUN_0040f820(cursor, &particle[type+0x11], oldRatio, newRatio, factor)`。factor は回転 `0x12–0x14` のみ π |
| `0x25` | `ext[ch]` が指す子の `+0xa0` へ粒子固定部 0x42 DWORD をコピー（子の transform には触れない） |
| `0x27/0x28` | UV オフセットへ `rec+4 * fdt` を加算 |
| `0x2C` | チャンネルベクトルを `rec+4^fdt` で指数スケール |
| `0x35–0x37` | `FUN_0040f820` を `particle[type+2]`（0x37–0x39）へ factor 1 で適用 |
| `0x33/0x46` | `ext[ch]` が指す子へ `FUN_0040f8b0(particle, child+0x60, arg3=(type==0x46), arg4=0)`（子ポインタ NULL なら何もしない） |

#### `FUN_00410090`（寿命切れ処理）

引数: `group`, `particle`。`overrun = particle[0x3B] - group+0x1c8`（age - lifetime）。

1. list4 を走査し、type `0x01` の子（`rec+8`）が非 NULL なら:
   - 粒子固定部 0x42 DWORD を `child+0xa0` へコピーする。
   - `FUN_0040e600(child, overrun)` を実行する。
2. `group+0x5e != 0`（list4 `0x05`）なら粒子を再利用する:
   - `ratio` (DWORD `0x3C`) = 0、`age` (DWORD `0x3B`) = 0。
   - 回転各軸（DWORD `0x23..0x25`）から、`rot / 2π` の整数部×2π を減算する
     （整数部は `FUN_0044c55c` で取得）。
   - UV オフセット（DWORD `0x2D/0x2E`）から整数部を減算する。
   - list2 のキーフレームバインド型（`0x21–0x2F`, `0x33–0x36`, `0x59–0x5B`）を走査し、
     `ext[ch+1] = rec+8` にカーソルを再設定する。
   - `FUN_0040f4b0(group, particle, overrun)` を呼ぶ。
3. `group+0x5e == 0` なら再利用せず、呼び出し元 `FUN_0040e0b0` が削除対象にする。

### 3.5 キーフレームと行列

#### `FUN_0040f820`（キーフレーム補間）

`EvalKeyframe` 相当。カーソルは type `0x19` チャンクの `+0x10`（pair 0）を指す。

1. `oldRatio == newRatio` またはカーソル NULL なら何もしない。
2. `curVal = *dest`, `prevTime = oldRatio`, `nextTime = pair1.time`,
   `nextVal = factor * pair1.value`。
3. `newRatio > nextTime` の間、キーを進める:
   `curVal = nextVal`, `prevTime = nextTime`, `nextTime = 次キー time`,
   `nextVal = factor * 次キー value`, `cursor += 8`。
4. `*dest = ((newRatio - prevTime) * (nextVal - curVal)) / (nextTime - prevTime) + curVal`。
   分母 0 の場合は `nextVal` を採用する。

#### `FUN_0040f8b0`（粒子／子グループ行列）

引数: `EAX = particle`、スタックに `group`, `outMatrix`, `arg3`, `arg4`（callee cleanup 16 バイト）。
使用するフィールド:

- particle: `pos`(byte +0x80..0x88 = DWORD `0x20..0x22`)、
  `rot`(+0x8c..0x94 = DWORD `0x23..0x25`)、
  `scale`(+0x98..0xa0 = DWORD `0x26..0x28`)、
  グループ変換コピー(+0x00..0x3f = DWORD `0x00..0x0F`)、
  前フレーム位置差分(+0xf4..0xfc = DWORD `0x3D..0x3F`)
- group: `groupFlags`(+0x1a8)、`anchor`(+0x1ac..0x1b4)、
  `groundValue`(+0x1d0)、`group+0x48` の bit3、`group+0x60` 変換

処理:

1. 回転 `R` を計算する。
   - `groupFlags & 0x200 == 0`: `Rz(rot.z) * Ry(rot.y) * Rx(rot.x)`。
   - `groupFlags & 0x200 != 0`: 別のオイラー式（`z` 回転行列と `y` 回転行列を
     先に組み、スケールとの積算順を `groupFlags & 2` で選ぶ）。
2. スケール行列 `S` を `scale[3]` から作り、`R` と乗算する。
   `groupFlags & 2` なら `R * S`、それ以外は `S * R`。
3. 平行移動 `T = anchor + pos` を計算する。
4. `groupFlags & 0xF == 0xD` のときは、`out.translation = T` を設定して
   `out = out * group+0x60` を実行し、**そのまま return する**
   （カメラ基底・ground 補正は通らない）。
5. 通常経路では、`T = anchor + pos` を点として
   `P_world = TransformCoord(T, particle[0x00..0x0F])` を求める。
   `TransformCoord` は w=1 の点変換なので粒子行列の平行移動成分も含み、
   `P_world = T * M_linear + M_translation` となる。
   `V = normalize(cameraEye - P_world)`、`len = |cameraEye - P_world|` を計算する。
   （`cameraEye = 0x45d6e0`）
6. カメラ／ビルボード分岐:
   - `groupFlags & 0x4000`:
     `0x45d694` をローカル行列にコピーし、成分 1,4,6,9 を 0、成分 5 を 1.0 に
     置き換えて `out` に乗算する。他の `0xc0` 分岐は通らない。
   - `groupFlags & 0xc0 == 0`:
     - `arg3 != 0`: `out` に `0x45d694` を乗算。
     - `arg3 == 0 && (group+0x48 & 8) != 0`: `out` に粒子先頭
       `particle[0x00..0x0F]`（グループ変換コピー）を乗算。
     - それ以外: 何もしない。
   - `groupFlags & 0xc0 == 0xc0`:
     カメラ方向 `V` と定数 0 軸（`0x4518bc == 0.0f`）から外積・正規化を行い、
     正規直交基底を構成して `out` に乗算する。
   - `groupFlags & 0xc0 == 0x40`:
     前フレーム位置差分 `particle[0x3D..0x3F]` は方向ベクトルとして
     `TransformNormal(delta, particle[0x00..0x0F])` で変換・正規化する。
     `TransformNormal` は w=0 なので平行移動成分を無視し、線形部だけを適用する。
     `groupFlags & 1` が立っていればカメラ方向 `V` との外積で、立っていなければ
     定数 0 軸との外積で正規直交基底を構成し、`out` に乗算する。
   - その他の値（例: `0x80`）: 対角 1.0 の単位行列相当を乗算する。
7. `out.translation = P_world` を設定する（`anchor + pos` ではない）。
8. ground 補正（`arg4 != 0 && (groupFlags & 0x200000) == 0`）:
   - `g = group+0x1d0`、`factor = (len + g) / len`。
   - `D3DXMatrixScaling(factor, factor, factor)` を作り、
     `out = Scaling(factor) * out` と左から乗算する
     （`D3DXMatrixMultiply(out, scale, out)`。線形部のみ `factor` 倍、
     平行移動行は `P_world` のまま）。
   - `out.translation -= g * (cameraEye - P_world) / len`
     （正規化済みカメラ方向ベクトル×g を減算）。

#### キーフレームから粒子行列・エフェクトモデルへの対応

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
| `0x1C/0x1D` | `0x2D/0x2E` | `uv.u/v` | 頂点UVオフセット |
| `0x35/0x36/0x37` | `0x37/0x38/0x39` | `texParam.yaw/pitch/roll` | ElementA 2パス目の回転行列 |

処理順序:

1. `FUN_0040f4b0` が list3 のキーフレーム更新（`0x0F–0x21`、`0x35–0x37`）を実行し、
   `particle[type+0x11]`（または `type+2`）へ補間値を書く。
   `FUN_0040f4b0` 内の `FUN_0040f8b0` 呼び出しは `0x33/0x46` の子グループ行列更新だけで、
   粒子自身の描画行列はここでは作らない。
2. `FUN_0040e300` が可視粒子ごとに
   `FUN_0040f8b0(group, particle, particle+0x40, arg3=(groupFlags&1), arg4=1)`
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
4. キーフレームが駆動する Shell の主な行列要素:
   - `m3rz` → `0x14` → `rot.z`（回転行列 `Rz`）
   - `m3sx`/`m2sx`/`p3sx` → `0x15/0x16` → `scale.x/y`（スケール行列 `S`）
   - `s0rx` → `0x35` → `texParam`（ElementA 2パス目の `particleMatrix*view*RotationYawPitchRoll`）
   - `m1ca`/`m0ca`/`h0ca`/`b1ca`/`b0ca`/`s0ca`/`p3ca`/`t1ca`/`y0ca` → アルファ（可視判定・描画色）
   - `b0sv` → `0x1D` → `uv.v`（UVオフセット）
   - `m0cr`/`m0cg`/`y0cr` → 色成分（描画色）
5. キーフレーム値から行列への変換は `FUN_0040f8b0` が担当するため、
   `FUN_0040f820` の補間結果を直接 `D3DXMATRIX` として扱ってはならない。
   粒子行列は「キーフレームで更新されたスカラーフィールド」を入力として
   `e300 → f8b0 → element draw` の順で生成・適用される。

`TransformCoord` と `TransformNormal` の使い分け:
- `TransformCoord`: 位置ベクトル `(v,1)`。`v * M_linear + M_translation`（必要なら w 除算）。
  平行移動成分を含む。`anchor+pos`、`0x45` の追従対象の点、ElementC 頂点など。
- `TransformNormal`: 方向ベクトル `(v,0)`。`v * M_linear` のみ。平行移動成分を含まない。
  `0x07`/`0x1F` の配置ベクトル、`0x40` の前フレーム位置差分など。

使用している D3DX ヘルパ（動的ディスパッチ）:

| アドレス | 実体 |
|---|---|
| `0x42e1cb` | `D3DXMatrixMultiply` |
| `0x42eace` | `D3DXMatrixScaling` |
| `0x42d8f0` / `0x42d8dd` | `D3DXVec3TransformCoord` |
| `0x42d510` (前段 `0x42d4fd`) | `D3DXVec3Normalize` |
| `0x42d9f0` | `D3DXVec3TransformNormal` |
| `0x42ed05` / `0x42ec62` | `D3DXMatrixRotationZ` / `D3DXMatrixRotationY` |
| `0x42eb32` / `0x42eb62` | `D3DXMatrixTranslation`（参照実装 `0x42eb68` で確認） |

### 3.6 子グループと寿命

- `0x3C` / list4 `0x01` の子はロード時に休眠生成され、
  `+0x58 = -4.0`, `+0x5c = 1`, `+0x5d = 1` が設定される。
- スポーン時または期限切れ時に `FUN_0040e600(child, dt)` で起動される。
- `0x44`/`0x53`/`0x6A` の子はパーティクル生成ごとに生成され、
  `duration` に親粒子の `lifetimeSec` を受け取る。
  子の生成直後に loader `FUN_0040d790`（vtable+4）を呼び、
  `child+0x5c = parent+0x5e` を設定する。
- `0x53`/`0x6A` は子の `+0x5d` を立て、
  `FUN_0040f8b0(parent, child+0x60, arg3=(type==0x6A), arg4=0)` で
  親粒子から初期変換を作る（`0x53` は `arg3=0`、`0x6A` は `arg3=1`）。
- `0x44` は `f8b0` を呼ばず、`child+0x5d` は 0 のまま。子の `+0x60` は
  loader が変換テーブルから作った行列を保持し、親粒子の固定部 0x108 バイトを
  `child+0xa0` にコピーする。`child+0x5d == 0` のため list1 `0x11` による
  変換テーブル再初期化の対象になる。
- 更新時の `0x33`/`0x46` も
  `FUN_0040f8b0(parent, child+0x60, arg3=(type==0x46), arg4=0)` を呼ぶ
  （`0x33` は `arg3=0`、`0x46` は `arg3=1`）。
- カメラ基底の二重適用はない。`f8b0` の線形部で粒子行列を掛ける分岐と
  `0x45d694` を掛ける分岐は排他であり、親行列は
  `P_world = TransformCoord(anchor+pos, particleMatrix)` の座標変換に 1 回だけ使われる。

### 3.7 描画

#### `FUN_0040e300`（描画準備・深度ソート）

引数: `this = group`、`param_1 = RenderList*`。
RenderList は `+0x00` に粒子ポインタ配列、`+0x04` に件数、`+0x08` に容量を持つ。

1. `group+0x1b8`（element）が NULL なら何もしない。
2. `group+0x30`（粒子バッファ先頭）から `group+0x1bc`（stride）刻みで、
   `group+0x34`（粒子バッファバイト数）まで走査する。
3. 可視条件を満たす粒子だけを対象にする:
   - `particle+0xb0`（color alpha float）> 0
   - scale のいずれかの成分（`+0x98/+0x9c/+0xa0`）が非 0
   - `particle+0xf0`（ratio、DWORD `0x3C`）< 1.0
4. 対象粒子について `FUN_0040f8b0(group, particle+0x40)` を呼び、
   描画行列を粒子行列領域（byte `+0x40` = DWORD `0x10`）へ構築する。
5. 深度キーを計算する:
   ```
   depth = *(float*)(0x45d6ec) * M[3][0]
         + *(float*)(0x45d6f0) * M[3][1]
         + *(float*)(0x45d6f4) * M[3][2]
   ```
   `M` は粒子行列、`M[3][0..2]` は byte `+0x70/+0x74/+0x78` の平行移動成分。
   `0x45d6ec..0x45d6f4` はカメラ前方向ベクトル。
   計算結果を `particle+0xE8`（DWORD `0x3A`）へ保存する。
6. `RenderList` に粒子ポインタを深度キーの**降順**で挿入する。
   `FUN_004246f0(index, particle)` がバイナリサーチで挿入位置を求め、
   必要なら配列を 2 倍（最低 4 要素）に拡張して `memmove` で挿入する。
   `RenderList` の並び順がそのまま描画順になる（深度キーの大きい粒子が先）。

#### `FUN_0040e460`（グループ描画）

- `blendFlags`（`0x1E`）に応じたブレンド設定:
  - bit1: `BLENDOP` を `ADD`/`REVSUBTRACT`
  - bit2: `DESTBLEND` を `ONE`/`INVSRCALPHA`
  - 既定 `SRCALPHA / ONE`
- `groupFlags` に応じた描画ステート:
  - bit12: `ZWRITEENABLE` 有効／無効
  - 下位ニブル `0xD`: `ZENABLE` 無効、それ以外は `ZENABLE` 有効。
    `CULLMODE` は変更しない
  - `0x100000`: 共有デフォルトテクスチャへ差し替え
  - `0x01000000`: 2 パス目描画を有効化
- 各粒子についてエレメントの vtable+8（1 パス目）を呼ぶ。
- `0x01000000` かつ override テクスチャがある場合、
  `ALPHABLENDENABLE=1`, `DESTBLEND=ONE`, `ZENABLE=0` で vtable+0xc（2 パス目）を呼ぶ。
  2 パス目は ElementA のみ実処理があり、B/C/ring は no-op。

#### エレメント描画

全エレメントで `D3DTS_WORLD` は単位行列のままで、頂点位置は CPU 側で
`particle+0x40` の粒子行列により `D3DXVec3TransformCoord` され world 座標へ変換される。
GPU の固定機能パイプラインは view (`0x45d614`) と projection (`0x45d594`) のみを適用する。

- **ElementA (`FUN_0040bb80`)**:
  FVF `0x152`、ストライド `0x24` の動的頂点バッファを使用する。
  各頂点位置を粒子行列で `Vec3TransformCoord`、法線は 0、
  頂点色は `FUN_00401f70(粒子色, 頂点色)`、
  UV は `vertex.uv + particle[0x2D/0x2E]`。
  次グループへの頂点アドバンスは `cnt * 3` 頂点。

- **ElementA 2 パス目 (`FUN_0040bf00`)**:
  - FVF `0x152`（36 バイト、`D3DTEXVERTEX`）の動的頂点バッファを使用する。
  - 頂点数は `element+8` の値×`particleCount`×3。
  - パーティクルごとに `P_DW_TEXPARAM`（`particle+0xdc/+0xe0/+0xe4`）の
    3 float から `RotationYawPitchRoll` 行列を生成し、
    `particleMatrix * view(0x45d614) * rot` の順で合成する。
  - 基本色は `P_DW_TEXCOLOR`（`particle+0xcc/+0xd0/+0xd4/+0xd8`）から作り、
    アルファは `texColor.a * particleColor.a` を 2 倍して
    `FUN_0044c55c` でバイト化する。
  - 各頂点の色は基本色に頂点アルファを乗算する。アルファ乗算は
    `min(255, (baseAlpha * vertexAlpha) >> 7)`（16bit 積が `0x7f80` 以上で飽和）。
  - 上記合成行列で法線を view 空間へ `TransformNormal` し、正規化後 `+0.5` を
    加えて UV を生成する。
  - 頂点位置も CPU で `Vec3TransformCoord` し、ストライド 0x24 で動的バッファへ
    書き込み、override テクスチャで描画する。
- **ElementB (`FUN_0040c4e0`)**:
  `sel = (int)(lodCount * particle[0x3C])` で LOD を選択し、
  位置を `Vec3TransformCoord`、`count * 6` 頂点 / `count * 2` 三角形で描画する。
- **ElementC (`FUN_0040ca50`)**:
  FVF `0x142`（`SimpleVertex` 24 バイト）の動的頂点バッファを使用し、
  頂点数は `triangleCount * 3 * particleCount`。
  パーティクルごとに `particle+0xBC` 以降の重み（DWORD `0x2F..0x32`）を読み、
  その合計で正規化する。正規化重みでエレメントの複数頂点位置を重み付き合成し、
  各頂点をパーティクル行列 `particle+0x40` で `Vec3TransformCoord` する。
  色はパーティクル RGBA（DWORD `0x29..0x2C`）を `FUN_0044c55c` で変換し、
  頂点色と `FUN_00401f70` で乗算する。UV は頂点 UV に
  パーティクル UV オフセット（DWORD `0x2D/0x2E`）を加算する。
- **Ring (`FUN_0040d160`)**:
  `sides`, `radius[3]`, `ringColor[3]`（`FUN_0040d0f0` で設定）から
  `4*sides + 6` 頂点（FVF `0x42` = XYZ|DIFFUSE、16 バイト）の
  三角形ストリップを生成する。
  - `FUN_0040d0f0`（`ElementCommand`）のペイロード配置:
    `rec+4..+0xc` = radius 3 float、`rec+0x14..+0x1c` = ringColor 3 DWORD、
    `rec+0x24` = sides（byte）。ringColor は R/B バイトを入れ替える。
    `sides` 既定値は 8。
  - パーティクル色は RGBA（`+0xa4/+0xa8/+0xac/+0xb0`）を ARGB にパックし、
    アルファは 2 倍して 0..255 に飽和する。
  - 3 つの ringColor は `FUN_00401f70(パーティクル色, ringColor[i])` で
    乗算され、3 つの半径（inner/middle/outer）に対応するリング頂点色になる。
  - 各リング頂点は `(cos(2π i/sides), sin(2π i/sides), 0)` に半径を掛け、
    パーティクル行列で `Vec3TransformCoord` して生成する。
  - インデックスなしの三角形ストリップとして描画する。

---

## 4. タイムライン処理

### 4.1 `FUN_004103d0`

type 7 タイムラインを実行する。

#### レコード形式と処理ループ

- タイムラインオブジェクト:
  - `this+0x08`: ワールド／文脈オブジェクト
  - `this+0x0c`: 現在のファイル文脈
  - `this+0x10`: 変換文脈チェーンのルート（`EffectGroup` の変換テーブル・`0x72` の参照元）
  - `this+0x18`: 現在のレコードポインタ
  - `this+0x1c`: 残り時間（秒）
  - `this+0x20`: 終了フラグ
- `this+0x20 != 0` なら即 return 1。
- `this+0x1c -= dt` し、`this+0x1c < 0` の間、以下を繰り返す。
  1. `rec = this+0x18`。`op = rec[0]` が 0 なら return 1。
  2. レコード長は `(rec[1] & 0x1f) * 4` バイト。
  3. `rec+4` の u16 が delta フレーム、`rec+6` の u16 がグループ生成時の
     継続／開始フレームとして使われる。
  4. op 処理後、必ず `this+0x1c += u16(rec+4) / 60`、
     `this+0x18 += (rec[1] & 0x1f) * 4` を行う。
  5. `this+0x1c < 0` の間、次のレコードを処理する。
- `0x3D`（`'='`）は後続の `0x3E` まで、`0x69`（`'i'`）は type 0 まで読み飛ばす。
- 未処理 op は delta 加算だけ行って進む。

#### op ごとの処理

| op | 処理 |
|---|---|
| `0x02` | 現在の文脈キーから type 5 チャンクを解決し、`FUN_0040d730(world, chunk, u16(rec+6)/60)` でグループ生成。ワールドのグループリスト（`world+0x18/+0x1c`）へ `FUN_00424b00` で登録。グループの vtable+4（ロード）を呼び、vtable+0xc（`-this+0x1c`）で catch-up 更新する。 |
| `0x3F`（`'?'`） | レコードの **`rec+0x10`** の DWORD を type 5 チャンク ID として現在のファイル文脈から解決する。以降は `0x02` と同じ（`FUN_0040d730(world, chunk, u16(rec+6)/60)`、リスト登録、vtable+4、vtable+0xc(-残り時間)）。 |
| `0x03` | type 7 チャンクを現在文脈→共有文脈（`DAT_0045d7c4`）の順で解決し、`FUN_00410350(world, chunk, 0)` でサブスケジュール生成。ワールドのサブスケジュールリストへ登録し、vtable+4 と vtable+0xc(-残り時間) を呼ぶ。 |
| `0x3B`（`';'`） | `rec+8` の DWORD を type 7 チャンク ID として **共有文脈 `DAT_0045d7c4`** から解決する。`FUN_00410350(world, chunk, parent=this)` でサブスケジュール生成後、リスト登録・vtable+4・vtable+0xc(-残り時間) を実行し、`this+0x1c = 0`、`this+0x20 = 1` として現在のタイムラインを終了する。 |
| `0x57`（`'W'`） | `rec+8` の DWORD を type 7 チャンク ID として `FUN_0040a830(id, 7, &fileCtx, &chunk)` でワールド全体の文脈から解決する。見つかった場合だけ `FUN_00410350(world, chunk, 0)` でサブスケジュール生成し、登録・初期化・catch-up を行う。現在のタイムラインは終了しない。 |
| `0x3C`（`'<'`） | `world+0x15`（target schedule 有効フラグ）が非 0 のときだけ実行。別サブスケジュールを `parent=this` で生成し、現在のタイムラインを終了する。 |
| `0x0A/0x0B/0x4A/0x53/0x60` | 音イベント。音声オブジェクトの vtable+0x30 を呼ぶ。 |
| `0x05` | `FUN_0040ab60(...)` による特殊アクション（WorldAnimation、Palladium エンジンでは対象外）。 |
| `0x3D` / `0x69` | 上記の読み飛ばし。 |
| その他 | 個別処理せず delta 時間のみ加算。 |

#### サブスケジュール生成 `FUN_00410350` / `FUN_004102f0`

- `FUN_00410350(world, chunk, parentTimeline)` は `operator_new(0x24)` で
  0x24 バイトのオブジェクトを確保し、`FUN_004102f0` で初期化する。
- `FUN_004102f0` の初期化内容:
  - vtable `0x451e2c`
  - 親タイムライン／ワールド文脈／チャンクへの参照
  - 親タイムラインの `+0x2c` から開始時刻（`frames / 60`）を計算
  - 親タイムラインの `+0x24` からレコードカーソルを設定
  - `remaining = 0`、`finished = 0`
- 生成後は呼び出し元がワールドのサブスケジュールリストへ登録し、
  vtable+4（初期化）と vtable+0xc（`-this+0x1c` の catch-up 更新）を呼ぶ。
- `parentTimeline` の違い:
  - `0x03` / `0x57`: `parent = 0`（独立したサブスケジュール）
  - `0x3B` / `0x3C`: `parent = this`（親タイムラインの終了を伴う）

#### 参照解決 `FUN_0040a830`

ワールド管理構造体の `+0x20`（ファイル文脈配列）と `+0x24`（件数）を走査し、
各文脈の `+0x0c` が持つチャンクロード済みリスト（`+0x18` 配列、`+0x1c` 件数）から
4CC ID とチャンク種別が一致するものを探す。見つかると文脈の `+0x0c` と
チャンクを出力引数へ返す。

#### カタログ件数について

「`0x55` 未解決 324 件」「op `0x03` 未解決 13,103 件」は、AltanaView の
コード分岐が未解析という意味ではなく、Effect CSV／DAT のカタログ照合で
解決できなかった入力データの件数である。上記のコード経路は op `0x03` を含めて
確定している。内訳（どのファイル・キーが未解決か）は別途のデータ監査項目。

#### `FUN_0040ab60`（op `0x05`、WorldAnimation／Palladium 対象外）

Palladium のチャンネルエフェクトエンジンでは type `0x2B` を実装・表示しない
（`D:\projects\ModelTest` 側で扱う）。以下は AltanaView の参考構造として記載する。
  - `FUN_0040afe0(fileCtx, chunkName[3], param3, param4, param5, slotMap)` で、
    ファイル文脈内の type `0x2B` チャンクを走査し、
    3 文字 ID が一致するチャンクの 4 バイト目（`'0'`〜`'9'`）を
    スロット番号（0..9）として扱う。スロットが未使用なら
    `FUN_00409060(fileCtx, chunk)` でアニメーションオブジェクトを生成し、
    `world+0x2c + slot*0x10` に格納する。
  - 生成されたオブジェクトは vtable `0x451f04` を持ち、フィールドは
    `+0x08 = fileCtx`、`+0x0c = u16(chunk+0x12)`、
    `+0x10 = u16(chunk+0x14)`（件数）、`+0x14 = DWORD(chunk+0x16)`、
    `+0x18 = chunk+0x1a`、`+0x1c = (件数 < 3) ? 0 : ((件数-1)/field14)*0.033333335`。
  - vtable `0x451f04` の内容（16 エントリ）:

    | slot | アドレス | 内容 |
    |---|---|---|
    | `+0x00` | `0x406f40` | デストラクタ（`FUN_00409500` 呼び出し、`param&1` で free） |
    | `+0x04` | `0x409010` | デストラクタ（`FUN_00409030`） |
    | `+0x08` | `0x408ae0` | デストラクタ（`FUN_00408b00`） |
    | `+0x0c` | `0x402950` | `return 0` |
    | `+0x10` | `0x407f10` | `return 1` |
    | `+0x14` | `0x402960` | `return 0` |
    | `+0x18` | `0x408960` | リソース解放系（`FUN_004085d0` 呼び出し、D3D デバイス操作） |
    | `+0x1c` | `0x408830` | デストラクタ（`FUN_00408850`） |
    | `+0x20` | `0x408060` | デストラクタ（`FUN_00408080`） |
    | `+0x24` | `0x407f10` | `return 1` |
    | `+0x28` | `0x402950` | `return 0` |
    | `+0x2c` | `0x402960` | `return 0` |
    | `+0x30` | `0x407f20` | 描画／レンダーステート操作（D3D デバイスと `this+0x20/+0x24/+0x2c` を参照） |
    | `+0x34` | `0x40d580` | デストラクタ |
    | `+0x38` | `0x402950` | `return 0` |
    | `+0x3c` | `0x402950` | `return 0` |

    このうち実処理を持つのは `+0x18` と `+0x30` で、他はデストラクタまたは
    0/1 を返す既定メソッドである。
  - 追加で現在文脈／追加文脈、および `world+0xd5`・`world+0xd9` の状態に応じた
    2 つのスロットへ同様に登録し、`FUN_0040aec0` で適用する。
  - 最後に `world+0x2c` の 10 スロットを走査して不要スロットを解放し、
    `world+0xe0` にアクティブ有無を設定する。
  - `0x407f20`（vtable `+0x30`）の観測内容:
    - `this+0x2c == 0` なら即 return。
    - `this+0x24`（無ければグローバル `0x45d510`）の vtable `+0x14` を呼ぶ。
    - `CreateStateBlock` で状態を保存し、`D3DTS_VIEW = 0x45d614`、
      `D3DTS_PROJECTION = 0x45d594`、`SetLight(0, 0x45d710)` を設定し、
      描画後に状態を復元する。
    - `this+0x20/+0x24/+0x2c` の厳密な型・所有関係と、type `0x2B` チャンクの
      アニメーションデータ解釈・頂点描画は未解析。
  - **Palladium のチャンネルエフェクトエンジンでは type `0x2B` を実装・表示しない**
    （`D:\projects\ModelTest` 側で扱う）。Palladium 側の op `0x05` は時刻送りのみでよい。

---

## 5. ディスパッチとフラグ一覧

### 5.1 list1

`FUN_0040e0b0` が処理するのは `0x11` のみ（`rec+4 != 0` で変換初期化）。
その他の型は AltanaView も処理しない。

### 5.2 list2 の全処理型

`0x01, 0x02, 0x03, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0F, 0x10, 0x11,
0x12, 0x13, 0x16–0x18, 0x1E, 0x1F, 0x21–0x2F, 0x30, 0x31, 0x33–0x36, 0x3A,
0x3B, 0x3C, 0x41, 0x44, 0x45, 0x47, 0x49, 0x4F, 0x53, 0x55, 0x59–0x5B, 0x67,
0x6A, 0x72`

- `0x30`: ロード時に `groundValue = rec+4`（`FUN_0040d790`）
- `0x31`: 生成時に `ext[ch..ch+2] += Rand01() * rec+4`（`FUN_0040e650`）
- `0x32`: **AltanaView は処理しない**（生成・ロード・更新のいずれにも分岐がない）
- `0x55`: 生成時に `TEXPARAM = rec+4/+8/+0xc`、`TEXCOLOR = rec+0x20..+0x23/255`

### 5.3 list3 の全処理型

`0x02, 0x03, 0x05, 0x06, 0x08, 0x09, 0x0F–0x21, 0x25, 0x27, 0x28, 0x2C,
0x33, 0x35–0x37, 0x46`

### 5.4 list4 の処理型

| type | 処理 |
|---|---|
| `0x01` | 子グループ関連付け（休眠生成、期限切れ時に起動） |
| `0x05` | `group+0x5e = 1`（期限切れ粒子のリセット・再利用） |
| `0x04`, `0x07` | 処理しない |

### 5.5 groupFlags

| ビット | 機能 |
|---|---|
| `0x00000001` | `FUN_0040e300` から `f8b0` へ `arg3=1` として渡される |
| `0x00000002` | f8b0 のスケール順を `R*S`（0 なら `S*R`） |
| `0x00000200` | f8b0 のオイラー式を別式へ |
| `0x000000c0` | look-at／軸ビルボード分岐 |
| `0x00001000` | bit12: `ZWRITEENABLE` 有効／無効 |
| `0x00004000` | f8b0 で `0x45d694` の一部成分を置換して乗算 |
| `0x00020000` | グループ変換初期化で `0x45d694` を前乗算 |
| `0x00800000` | `f4b0` の毎フレーム更新における粒子先頭 `0x00..0x0F` へのグループ変換コピーを抑止（`e650` の生成時コピーには適用されない） |
| `0x01000000` | `0x55` override テクスチャよる 2 パス描画 |
| `0x00100000` | 共有デフォルトテクスチャへ差し替え |
| `0x00200000` | f8b0 の ground 補正を無効化 |
| 下位ニブル `0xF` | `0xD` で更新時の `(16, -16, -16)` 分岐、f8b0 の専用分岐、描画で `ZENABLE` 無効 |

---

## 6. オブジェクト関係とライフサイクル

```
Effect
 ├─ groups[]      : type 5 グループ群
 ├─ subEffects[]  : type 7 サブスケジュール群
 └─ sounds[]      : 音イベント
EffectGroup
 ├─ payloadCopy   : type 5 チャンクの所有コピー
 ├─ particles     : 連続パーティクルバッファ
 ├─ element       : EffectElementA/B/C/Ring
 ├─ child groups  : 0x3C/0x44/0x53/0x6A/list4 0x01
 └─ particleState : 親粒子固定部コピー (+0xa0)
```

- グループのレコード参照はすべて `payloadCopy` 上に書き込まれ、
  元 DAT バッファは変更しない。
- パーティクルは連続バッファで管理され、寿命切れ時は
  `group+0x5e` の有無で削除／再利用を分ける。
- 子グループは親とは独立したグループオブジェクトとして生成されるが、
  変換・状態の初期化は親粒子から行う。
- 追従対象ポインタ `group+0x1a0` はスタンドアロンでは NULL であり、
  list2 `0x45/0x47/0x49` は実行されない。

---

## 7. 解析状況（2026-12-25 バッチ解析）

前回「未解析・要確認」としていた 11 項目は、REA による追加解析で
すべてコード経路・条件・主要式を確定した。

| # | 項目 | 確定内容 | 本文 |
|---|---|---|---|
| 1 | `groupFlags & 0xc0` の look-at／軸ビルボード | `0xc0`: カメラ方向と定数 0 軸から正規直交基底を構成。`0x40`: 前フレーム差分をグループ変換で TransformNormal・正規化し、`groupFlags & 1` でカメラ方向または定数 0 軸との外積に分岐。`0x4000`: `0x45d694` の成分 1,4,6,9 を 0、成分5を1にして乗算。`0x80` 等: 単位行列相当 | §3.5 |
| 2 | 下位ニブル `0xD` | `f8b0` では平行移動設定後に `out = out * group+0x60` を実行して即 return（カメラ・ground 補正なし）。`e0b0` では `(16,-16,-16)` の専用初期化 | §3.5 |
| 3 | list2 `0x07` | `rad = rec+8 + Rand01()*rec+4`、yaw/pitch、`R = Rz(rec+0x18)*Ry(rec+0x1c)`、`v` の各成分 `rec+0xc/+0x10/+0x14` と `rad` を乗算して `TransformNormal(v,R)` を `pos` に加算 | §3.3 |
| 4 | `FUN_0040d790` のロード処理 | `group+0x48` は `chunk+0x10`。bit0-1 で変換テーブル index のシフト（`&3==1`→`>>4`、他→`>>10`、6bit）、entry は `index*0x1a`、3 float（+0xe/+0x12/+0x16）から `D3DXMatrixTranslation` を生成。bit3 が 0 なら変換リセット。`0x20000` で固定行列乗算 | §3.1 |
| 5 | タイムライン `0x3F/0x3B/0x57/0x05` | `0x40a830` は文脈配列（`+0x20/+0x24`）とチャンク一覧（`+0x18/+0x1c`）から ID/種別一致を検索。`0x05` は `0x40ab60` → `0x40afe0` で type `0x2B` 3文字 ID チャンクを探し、`0x40aec0`/`0x409060` でアニメーションオブジェクト生成・スロット登録 | §4.1 |
| 6 | ElementC 補間 | 寿命比の A/B 補間ではなく、`particle+0xBC` 以降の重み配列（DWORD `0x2F..0x32`）を正規化し、エレメントの複数頂点位置を重み付き合成。パーティクル行列で TransformCoord、色は `FUN_00401f70`、UV は粒子 UV オフセット加算 | §3.7 |
| 7 | Ring の色・アルファ | `FUN_0040d0f0` が半径3・色3・sides を設定し R/B スワップ。`FUN_0040d160` は粒子色を ARGB 化（アルファ2倍飽和）、3 ringColor と `FUN_00401f70` で乗算、FVF `0x42`・`4*sides+6` 頂点の三角形ストリップ | §3.7 |
| 8 | ElementA 2パス目 | `0x40bf00`。FVF `0x152`、TEXPARAM から回転行列生成、TEXCOLOR から基本色、アルファ `2 * texA * particleA`、頂点アルファは `>>7` 飽和、法線正規化＋0.5 で UV 生成 | §3.7 |
| 9 | `0x72` 外部項 | `group+8 → +0x10 → +0xc → +8 → +0x1c` の先のポインタが指す float を読み、`rec+4 + value*0.25` を `groundValue` に設定 | §3.1 |
| 10 | `0x45/0x47/0x49` | 追従対象 `group+0x1a0 != NULL` のときのみ実行。`0x45`: `group+0x120..128` と target+0x1ac..1b4 の和（`0xD` は直接、他は変換）。`0x47`: `group+0x12c..134` を回転加算。`0x49`: `group+0x138..140` をスケール乗算 | §3.3 |
| 11 | キーフレーム重複 | list2 レコード順に `ext[ch+1]` を上書きするため、同一チャンネルでは後勝ち。先のレコードのキーフレーム列は評価されない | §3.3 |

### 7.1 残る確認事項

構造上の未確定は解消済みである。残るのは実行時の値と表示結果の確認のみ。

- タイムライン op `0x02/0x03/0x3F/0x3B/0x57/0x3C` とサブスケジュール生成
  (`FUN_00410350` / `FUN_004102f0`) は §4.1 で確定した。
  カタログ件数（`0x55` 324 件、op `0x03` 13,103 件）はデータ照合の残数であり、
  コード分岐の未解析ではない。
- type `0x2B`（WorldAnimation、`0x407f20`）は Palladium のチャンネルエフェクト
  エンジンでは実装・表示しない（`D:\projects\ModelTest` 側で扱う）。§4.1 の
  WorldAnimation 記述は参考情報であり、Palladium 実装の未解決項目ではない。
- `0x72` の外部値は、AltanaView 既定文脈の実行時メモリで `owner+0x1c` が
  `-1.04f` を指すことを確認した（変換テーブル index 21 は
  `slotIndex=0, translation=(0,-0.65,0)`）。式と参照経路は §3.1 で確定している。
  別の人物／対象文脈では値が変わる可能性があるため、環境差の確認は残る。
- `0xc0` / `0x40` の基底を構成する外積・列順はコード上で確定しているが、
  表示上の軸符号の最終確認は AltanaView の実機画像で行う。
- 視覚的な最終確認（Shell の 3 スクエア回転など）は AltanaView との
  同刻スクリーンショット比較で行う。

### 7.2 シェル（ROM\10\56.DAT）ID別解析結果

対象は `tgt0` タイムライン（chunk offset `0x15e0`）から生成される
type 5 グループと、そのサウンド／子グループである。timeline の
`0x02` は `u16(rec+6)` を duration（フレーム）としてグループ生成、
`0x0B` はサウンド、`0x03` はサブスケジュール生成を示す。
`0x01` / `0x20` は AltanaView の個別処理対象外（delta 加算のみ）。

| # | ID | タイムライン | type 5 グループ / エレメント | 主な list2 | 主な list3 | AltanaView 処理・備考 |
|---|---|---|---|---|---|---|
| ① | `mah1` | `0x02` arg 10 | `0x150`、`groupFlags=0x1`、`headerFlags=0x08005552`、kind `0x0B`、エレメント `maho`（type `0x1F`、ElementA）、extra `0x1C`、lifetime 70/60 | `01, 45, 72, 09, 0F, 12, 16, 2D` | `0E, 08, 09, 1B` | type1 ロード、ElementA、`0x72` ground、`0x45` は追従対象が NULL のため不実行、`0x12` はチャンネル加算、list3 `0x08/09` は積分、`0x1B` はキーフレーム、`0x0E` は AltanaView も未処理 |
| ② | `3068` | `0x0B` delta 2 arg 0 | サウンドイベント（type `0x3D` チャンク ID `3068`） | - | - | 音声オブジェクトの vtable+0x30 を呼ぶ。Palladium では `SpawnSoundElement` が type `0x3D` を解決し、`InitSoundElement` で再生情報を構築する |
| ③ | `yur1` | `0x02` arg 10 | `0xB30`、`groupFlags=0x1`、`headerFlags=0x08805552`、kind `0x0B`、ElementA `maho`、extra `0x28`、lifetime 140/60 | `01, 72, 09, 0F, 16, 26, 27, 28, 6A` | `0E, 14, 15, 16, 46` | `0x6A` で子 `yur0` を生成。子は `0x900`、`groupFlags=0x800001`、kind `0x0E`、ElementB `yura`（type `0x21`）、extra `0x44`、lifetime 32/60。`0x26/27/28` はキーフレームバインド（`m3rz`/`m3sx`）、`0x46` は子変換更新、list3 `0x0E` は未処理 |
| ④ | `tam2` | `0x02` arg 10 | `0x780`、`groupFlags=0x0`、`headerFlags=0x08805552`、kind `0x0B`、ElementA `maho`、extra `0x28`、lifetime 140/60 | `01, 72, 09, 0F, 16, 26, 27, 28, 6A` | `0E, 14, 15, 16, 46` | `0x6A` で子 `tam1`（`0x600`、kind `0x0B`、ElementA `tama`、`groupFlags=0x1`、extra `0x1C`、lifetime 140/60）を生成。`0x26/27/28` は `m3rz`/`m3sx` キーフレーム、`0x46` は子変換、list3 `0x0E` は未処理 |
| ⑤ | `mah3` | `0x02` arg 10 | `0x480`、`groupFlags=0x1`、`headerFlags=0x08805552`、kind `0x0B`、ElementA `maho`、extra `0x28`、lifetime 140/60 | `01, 72, 09, 0F, 16, 26, 27, 28, 6A` | `0E, 14, 15, 16, 46` | `0x6A` で子 `mah2`（`0x2B0`、kind `0x0B`、ElementA `maho`、`groupFlags=0x1`、extra `0x5C`、lifetime 80/60）を生成。子は `0x4F`（`s1pt`）、`0x02/08`、`0x0B`、`0x27/28/2A/2B` キーフレーム、`0x2D` を持つ。list3 `0x0E` は未処理 |
| ⑥ | `hou0` | `0x02` delta 32 arg 10 | `0xE10`、`groupFlags=0x1`、`headerFlags=0x08005552`、kind `0x0B`、ElementA `po`（id `po `）、extra `0x1C`、lifetime 16/60 | `01, 72, 09, 0F, 12, 16, 2D` | `0E, 08, 09, 1B` | ElementA の短寿命グループ。`0x12` はチャンネル加算、list3 `0x08/09` は積分、`0x1B` はキーフレーム、`0x0E` は未処理 |
| ⑦ | `bar1` | `0x02` delta 18 arg 10 | `0x1150`、`groupFlags=0x1`、`headerFlags=0x08005552`、kind `0x0B`、ElementA `s1ed`、extra `0x0C`、lifetime 40/60 | `01, 72, 09, 0F, 16, 2D` | `0E, 1B` | ElementA。`0x1B` はキーフレーム、`0x0E` は未処理 |
| ⑧ | `sf00` | `0x02` delta 0 arg 10 | `0x20`、`groupFlags=0x1`、`headerFlags=0x00000002`、kind `0x57`、エレメントなし、extra 0、lifetime 8/60 | `01, 09, 0F, 16` | `60` | kind `0x57` はエレメント非生成。list3 `0x60` は AltanaView の list3 処理型に含まれず未処理。描画エレメントなし |
| ⑨ | `hou1` | `0x02` delta 4 arg 10 | `0xCB0`、`groupFlags=0x1`、`headerFlags=0x08005552`、kind `0x0B`、ElementA `po `、extra `0x1C`、lifetime 16/60 | `01, 72, 09, 0F, 12, 16, 2D` | `0E, 08, 09, 1B` | ⑥と同じ構造（色・添加値が `hou0` と異なる）。list3 `0x0E` は未処理 |
| ⑩ | `bar0` | `0x02` delta 18 arg 10 | `0x1400`、`groupFlags=0x1`、`headerFlags=0x08005552`、kind `0x0B`、ElementA `s1`（id `s1  `）、extra `0x18`、lifetime 120/60 | `01, 72, 09, 0F, 16, 2D, 2F` | `0E, 1B, 1D` | `0x2F` は `b0sv` キーフレーム、list3 `0x1B/0x1D` はキーフレーム、`0x0E` は未処理 |
| ⑪ | `spe0` | `0x02` delta 10 arg 10 | `0x1290`、`groupFlags=0x01000001`、`headerFlags=0x08005552`、kind `0x0B`、ElementA `s1ns`、extra `0x18`、lifetime 100/60 | `01, 72, 09, 0F, 16, 2D, 55, 59` | `0E, 1B, 35` | `0x55` は override テクスチャ `kori`、`0x59` は `s0rx` キーフレーム、`0x01000000` で ElementA の 2 パス描画。list3 `0x35` は TEXPARAM キーフレーム、`0x0E` は未処理 |
| ⑫ | `pik3` | `0x02` delta 79 arg 90 | `0xF70`、`groupFlags=0x00800001`、`headerFlags=0x08805552`、kind `0x0B`、ElementA `pik1`、extra `0x34`、lifetime 40/60 | `01, 02, 08, 1F, 41, 72, 09, 3B, 0F, 16, 27, 28, 2D` | `0E, 02, 15, 16, 1B` | `0x00800000` は f4b0 の粒子先頭コピーのみ抑止。`0x1F` は螺旋配置、`0x41` は方向加算、`0x27/28` は `p3sx` キーフレーム、`0x3B` は回転加算、`0x2D` は UV。`0x0E` は未処理。list1 `0x04` も AltanaView は処理しない（list1 は `0x11` のみ） |

補足:

- 上記グループの list2/list3 のうち、AltanaView が処理する型は §3.3/§3.4 と
  §5.2/§5.3 の一覧に一致する。list3 `0x0E`（`mah1`/`yur1`/`tam2`/`mah3`/
  `hou0`/`bar1`/`sf00`/`hou1`/`bar0`/`spe0`/`pik3`）と list3 `0x60`（`sf00`）、
  list1 `0x04`（`pik3`/`yur0`）は AltanaView も個別処理しない。
- `sf00` は kind `0x57` のためエレメントを生成せず、描画対象を持たない。
- 子グループは `0x6A` で生成され、`yur0` のみ ElementB（`yura`、kind `0x0E`）、
  `tam1`/`mah2` は ElementA（`tama`/`maho`、kind `0x0B`）である。
- 各グループの list1 `0x11` は `rec+4 != 0` のため、グループ更新ごとに
  `FUN_0040e580` 相当の変換初期化対象になる。

---

## 8. 関数アドレス索引

| アドレス | 役割 |
|---|---|
| `0x401f70` | 色乗算 |
| `0x4066f0` | サウンドエレメント生成 |
| `0x408d10` | 変換テーブル参照（3 float → `D3DXMatrixTranslation` 生成・乗算） |
| `0x409060` | ワールドアニメーションオブジェクト生成 |
| `0x40a830` | タイムライン参照解決（文脈・チャンク検索） |
| `0x40ab60` | タイムライン特殊アクション（ワールド） |
| `0x40aec0` | ワールドアクション適用ヘルパ |
| `0x40afe0` | type `0x2B` チャンク検索・スロット登録 |
| `0x40b9d0` | ElementA ファクトリ |
| `0x40bb80` | ElementA Draw |
| `0x40bf00` | ElementA 2 パス目 Draw |
| `0x40c2c0` | ElementA デストラクタ |
| `0x40c360` | ElementB ファクトリ |
| `0x40c4e0` | ElementB Draw |
| `0x40c840` | ElementB デストラクタ |
| `0x40c890` | ElementC ファクトリ |
| `0x40ca50` | ElementC Draw |
| `0x40d090` | ElementC デストラクタ |
| `0x40d0f0` | Ring ElementCommand |
| `0x40d160` | Ring Draw |
| `0x40d580` | Ring デストラクタ |
| `0x40d5a0` | グループコンストラクタ（vtable `0x451e44`） |
| `0x40d730` | 子グループ生成（list4 `0x01` / `0x3C`） |
| `0x40d790` | グループロード／コンパイル |
| `0x40e0b0` | グループ更新 |
| `0x40e300` | 描画準備（行列・深度ソート） |
| `0x40e460` | グループ描画 |
| `0x40e580` | list1 `0x11` 変換初期化 |
| `0x40e600` | 子グループ起動 |
| `0x40e650` | パーティクル生成 |
| `0x40f4b0` | パーティクル毎フレーム更新 |
| `0x40f820` | キーフレーム補間 |
| `0x40f8b0` | 粒子／子グループ行列構築 |
| `0x410090` | 寿命切れ処理 |
| `0x410350` | サブスケジュール生成 |
| `0x4103d0` | タイムライン更新 |
| `0x44c55c` | float→byte 変換 |
| `0x428130` | ElementCommand no-op |
| `0x40b540` | 2 パス目 no-op |
| `0x42e1cb` / `0x42eace` | `D3DXMatrixMultiply` / `D3DXMatrixScaling` |
| `0x42d8f0` / `0x42d8dd` | `D3DXVec3TransformCoord` |
| `0x42d510` / `0x42d4fd` | `D3DXVec3Normalize` |
| `0x42d9f0` | `D3DXVec3TransformNormal` |
| `0x42ed05` / `0x42ec62` | `D3DXMatrixRotationZ` / `D3DXMatrixRotationY` |
| `0x42eb32` / `0x42eb62` | `D3DXMatrixTranslation`（out + x,y,z） |
| `0x451e44` | EffectGroup vtable |
| `0x451f04` | ワールドアニメーション vtable |
| `0x451e8c` | ElementA vtable |
| `0x451e7c` | ElementB vtable |
| `0x451e6c` | ElementC vtable |
| `0x451e5c` | Ring vtable |
| `0x45d694` | 実行時カメラ基底行列 |
| `0x45d6e0` | 実行時カメラ位置 |
| `0x45d6ec..0x45d6f4` | 実行時カメラ前方向ベクトル（深度キーの内積に使用） |
| `0x4518bc` | 0.0f 定数（カメラ基底構成用） |
