# Palladium 汎用チャンネルエフェクトエンジン 機能設計書

- 日付: 2026-12-25
- 状態: Draft
- 入力設計書: `superpowers/specs/2026-12-24-palladium-channel-engine-design.md`
- 関連文書: `05-channel-engine-structure-design.md`
- 対象: `D:\projects\Palladium`（Win32 / C++ / Direct3D 9）
- 参考実装: `AltanaView.exe`（UPX 展開版、解析リファレンス）
- 正参照: `altanaview-effect-structure-design.md`（AltanaView 実装解析）

本書は入力設計書に基づく**目標仕様**を記述する。実装状態や未実装箇所は
設計書本文には含めず、実装計画・レビュー側で管理する。

---

## 1. 目的と適用範囲

### 1.1 目的

FFXI エフェクト DAT の type 5 グループと type 7 タイムラインを、
AltanaView と同じ「汎用チャンネル・プログラム」として解釈・実行する。
固定マッピングによる特定エフェクト対応を廃止し、DAT の list2/list3/list4 と
タイムラインの記述どおりに動作するエンジンを Palladium に組み込む。

検証の代表例は `ROM\10\56.DAT`（ホワイトマジック「シェル」、`10/56,Shell`）とする。

### 1.2 対象範囲

- type 5 グループのロードとコンパイル（レコード参照解決、子グループ生成）
- list2 によるパーティクル生成時初期化
- list3 によるパーティクル毎フレーム更新（チャンネル、キーフレーム、子グループ変換）
- list4 による子グループ関連付けと粒子再利用
- グループのタイマー、スポーン、子グループ更新、終了判定
- パーティクル行列の構築と描画ステート
- ElementA/B/C と `ring` の描画
- type 7 タイムラインの op 実行とスケジュール選択
- 共有 DAT（`ROM\0\0.DAT` 相当）のフォールバック

### 1.3 対象外

- エフェクトパネル等の UI の新規変更（既存 UI は維持）
- AltanaView が個別処理しないレコード型の独自解釈
- ffxitool5 のバグ・クラッシュ挙動の再現
- 音声エンジンの再設計（既存の音イベント処理は維持）
- `effect_renew.txt` / `effect.txt` の読み込み方式の変更
- 他タブ（PC/NPC/モーション等）への波及

### 1.4 制約

- MSVC 2022 / Win32 x86 / Direct3D 9 / DirectSound 8。`build.bat` と `.vcxproj` を維持する。
- 描画ループは 33ms 周期で `UpdateEffectFrame` を 2 回呼ぶ既存方式を維持する。
- パーティクルは最大 1024/グループ、子グループは最大 256/親、再帰深さは最大 8。
- 乱数は既存の `rand()` / `Rand01()` を使い、分布の同等性を目標とする
  （乱数消費順の完全一致は保証しない）。
- DAT の読み込みバッファは読み取り専用として扱い、グループ側で所有コピーを持つ。

---

## 2. 機能一覧

| ID | 機能名 | 概要 | AltanaView 相当 | 入力設計書参照 |
|---|---|---|---|---|
| F-01 | エフェクト・スケジュール選択 | エフェクト番号・スケジュールを解決してロードし、既定スケジュール `main` を選ぶ | AltanaView.ini `Schedule=0` ／ `ChooseDefaultSchedule` | §5.9 |
| F-02 | チャンク解決・共有 DAT | 現在 DAT を優先し、対象チャンクのみ共有 DAT へフォールバックする | `FindChunk` 系 | §5.4 |
| F-03 | グループコンパイル | type 5 チャンクを所有コピー化し、list1〜4 の参照・エレメント・子グループを解決する | `FUN_0040d5a0`, `FUN_0040d790` | §5.4 |
| F-04 | パーティクル生成 | list2 レコードに従って位置・回転・スケール・色・UV・チャンネル・子グループを初期化する | `FUN_0040e650` | §5.5 |
| F-05 | パーティクル毎フレーム更新 | list3 レコードと寿命処理を実行し、位置差分・寿命比を更新する | `FUN_0040f4b0` | §5.6 |
| F-06 | キーフレーム補間 | チャンネルカーソルを進めながらキーフレーム曲線を評価する | `FUN_0040f820` | §5.6 |
| F-07 | パーティクル行列構築 | 回転・スケール・平行移動・カメラ基底・ground 補正から描画行列を作る | `FUN_0040f8b0` | §5.6 |
| F-08 | グループ更新・スポーン管理 | 既存粒子更新、期限切れ処理、タイマー、スポーンループ、終了判定を行う | `FUN_0040e0b0` | §5.7 |
| F-09 | 子グループ連携・寿命 | 子グループの生成・休眠・起動、親粒子状態のコピー、子変換更新を行う | `FUN_0040e600`, `FUN_00410090` | §5.4–5.7 |
| F-10 | 描画ステート・2パス描画 | ブレンド、Z、上書きテクスチャ、2パス描画を制御する | `FUN_0040e460` | §5.8 |
| F-11 | エレメント描画 | ElementA/B/C と `ring` をパーティクル行列・色・UV で描画する | `FUN_0040bb80`, `FUN_0040c4e0`, `FUN_0040ca50` | §5.8 |
| F-12 | タイムライン実行 | type 7 の op を順に実行し、delta とサブスケジュールを管理する | `FUN_004103d0` | §5.9 |
| F-13 | 粒子期限切れ・再利用 | 寿命超過粒子の子起動、list4 `0x05` によるリセット・再利用、削除を行う | `FUN_00410090` | §5.6–5.7 |
| F-14 | DX9 3D 描画パイプライン | AltanaView 準拠の固定機能 D3D9 パイプライン（RH view/projection、CPU world 変換、深度ソート）で描画する | `FUN_0040bb80` ほか | §5.8 |

---

## 3. 機能詳細

### F-01 エフェクト・スケジュール選択

- **入力**: エフェクト番号（キー操作、パネル選択）、スケジュール名。
- **処理**:
  1. `LoadEffect` で現在 DAT を開き、`main` チャンク・タイムライン・各テーブルを解決する。
  2. `EnumerateSchedules` で type 7 タイムラインのスケジュールを列挙する。
  3. エフェクト切替時は前のエフェクトのスケジュール選択を引き継がず、
     `ChooseDefaultSchedule` で `main` を優先して既定スケジュールを選ぶ。
  4. パネルからエフェクトを選んだ場合も同様に `main` を既定にする。
- **出力**: カレントの `Effect`、選択中スケジュール、タイトル文字列。
- **関連**: 入力設計書 §5.9。

### F-02 チャンク解決・共有 DAT フォールバック

- **入力**: チャンク ID、チャンク種別、現在 DAT と共有 DAT。
- **処理**:
  - `FindChunkFallback` は現在 DAT を先に検索し、見つからない場合のみ
    共有 DAT（`g_sharedFile`）を検索する。
  - フォールバック対象は、エレメントチャンク、list2 `0x4F`（type `0x3E` 点テーブル）、
    list2 `0x55`（type `0x20` テクスチャ）、タイムライン op `0x03`（type 7 サブスケジュール）。
  - キーフレームバインド、タイムライン op `0x02` のグループ本体、
    `0x44`/`0x53`/`0x6A` の子グループ参照、`0x3C` 子、list4 `0x01` 子は
    現在 DAT のみを検索する。
  - 共有 DAT 由来のエレメントは、生成元ファイルの `pdat`/`dwSize` を保持する。
- **出力**: チャンクポインタと、実際に使用したファイル。
- **エラー**: 見つからない場合は `NULL` を返し、呼び出し側は処理をスキップしてログを残す。

### F-03 グループコンパイル

- **入力**: type 5 チャンク（または `0x3C`/`0x44`/`0x53`/`0x6A` が参照する子チャンク）。
- **処理**:
  1. type 5 チャンクを `FindChunk` で取得する。
  2. `chunk+0x90..end` を所有コピー `payloadCopy` に複製し、
     `chunk+0x80..0x8C` のリストオフセットをコピー基準へ読み替える。
  3. グループヘッダから実行パラメータを設定する:
     - スポーン周期 `(u16(chunk+0x76)+1)/60` 秒
     - スポーン個数 `chunk[0x78]+1`
     - `flag79 = (chunk[0x79] == 0x10)`。ただし `lifetime == 0` のときは 0 にクリアする
     - type 1 レコードから `groupFlags`、`anchor` を取得する。
  4. list2 type 1 の kind からエレメントを生成する:
     - `0x0B` → ElementA（type `0x1F`）
     - `0x0E` → ElementB（type `0x21`）
     - `0x1D` → ElementC（type `0x25`）
     - `0x3D` → サウンドエレメント
     - `'dist'` + `0x22` → エレメントなし
     - `'ring'` + `0x24` → ring エレメント
     - その他の kind → エレメントなし（1 回だけログ）
  5. 参照レコードを解決してコピー側にポインタを格納する:
     - キーフレームバインド: list2 `0x21–0x2F`, `0x33–0x36`, `0x59–0x5B`
       （`0x20` は含まない）。type `0x19` チャンクの `+0x10` を指す。
     - `0x4F`: type `0x3E` 点テーブル（共有 DAT フォールバックあり）
     - `0x55`: type `0x20` テクスチャ（共有 DAT フォールバックあり）
     - `0x44`/`0x53`/`0x6A`: 子 type 5 チャンク（ポインタを `rec+8` に格納）
     - `0x3C`: type 5 子チャンク。初期化時に休眠子グループを生成する（F-09）
     - list4 `0x01`: 現在 DAT 内の type 5 子チャンク。初期化時に休眠子グループを生成する
     - list4 `0x05`: `persistParticles`（寿命超過粒子のリセット・再利用）を有効にする
     - list4 `0x04`/`0x07`: AltanaView も処理しないため無視する
     - `0x3A`: エレメントの仮想メソッド（`ElementCommand`）へ `rec+4` を渡す。
       AltanaView は `(*(element->vtable+4))(rec+4)` を NULL チェックなしで呼ぶ。
       Palladium は防御のためエレメント NULL 時はスキップする。
       実処理は ring のみで、ElementA/B/C は no-op
     - list1 は更新側で `0x11` のみ処理し、それ以外の型は読み飛ばす
  6. パーティクルレイアウトを type 1 レコードから確定する:
     `extraBytes = rec[0x20] & 0xff`、`particleStride = 0x108 + extraBytes`、
     `lifetimeSec = u16(rec+0x22) / 60`。
  7. 描画・補正用の設定を list2 から取得する:
     - `0x1E`: `blendFlags = *(DWORD*)(rec+4)`
     - `0x30`: `groundValue = rec+4`
     - `0x72`: `groundValue = rec+4 + (*externalValue) * 0.25`。
       `externalValue` は AltanaView 準拠の文脈チェーン
       `EffectGroup::runContext`（Effect）→ `Effect::transformRoot`（`+0x10`）→
       `AltanaTransformRoot::transformContext`（`+0x0c`）→
       `AltanaTransformContext::owner`（`+0x08`）の
       `externalValue`（`+0x1c`）が指す float である（構造設計書 §3.8）。
       Palladium は AltanaView 既定文脈と同等の組み込みコンテキストを接続し、
       既定外部値 `-1.04f` を使う（Shell の `rec+4=-1.0` では `groundValue=-1.26`）。
       スタンドアロンでも外部項を 0 にはしない。
  8. グループ変換 `group+0x60` の初期化（`FUN_0040d790` 末尾 / `FUN_0040e580`）:
     - 追従対象が NULL かつ `transformFromParent == false` のとき:
       AltanaView 準拠の文脈チェーンから
       `entry = entries + index * 0x1a` と
       `slot = (D3DXMATRIX*)(slotsBase + 0x28 + entry.byte0 * 0xa8)` を求め、
       `T = D3DXMatrixTranslation(entry+0x0e, entry+0x12, entry+0x16)`、
       `group+0x60 = T * slot` とする。
       `chunk+0x10 & 8 == 0` なら線形部 12 DWORD を消して対角を 1.0 にし、
       平行移動行だけ残す（bit3 は変換リセット抑止および f8b0 の粒子先頭変換乗算条件）。
       `groupFlags & 0x20000` なら `group+0x60 = 0x45d694 * group+0x60` を前乗算する。
     - 変換テーブル・スロット列・外部値は `LoadEffect` / `SetupMainChunk` で接続する
       組み込み AltanaView 既定コンテキスト（構造設計書 §3.8）から取得する。
       変換テーブルの実体は AltanaView 対象文脈の type `0x29` `'tar '` チャンクで、
       エフェクト DAT には含まれない。同じ対象文脈では全エフェクト DAT が同じ
       テーブル・スロット・外部値を使う。
       Shell の index 21 は `entry=(slotIndex 0, translation=(0,-0.65,0))`、
       bit3=0 なので `group+0x60` は平行移動 `(0,-0.65,0)` になる。
     - `FUN_0040e580` は list1 `0x11`（`rec+4 != 0`）のとき、
       グループ更新のたびに同じ変換初期化を行う。

#### `groupFlags` の機能

| ビット | 機能 |
|---|---|
| `0x00000001` | 描画時の `viewBasis`（e300 から arg3=1）。`0xc0 == 0` のときカメラ基底を掛ける |
| `0x00000002` | f8b0 のスケール／回転積算順を `R*S` に切り替える（0 なら `S*R`） |
| `0x00000200` | f8b0 のオイラー角式を別式に切り替える |
| `0x000000c0` | `0xc0`: カメラ方向と定数 0 軸から正規直交基底を構成、`0x40`: 前フレーム位置差分による基底、`0x80` 等: 単位行列相当（Shell は 0） |
| `0x00001000` | bit12: `ZWRITEENABLE` 有効／無効の描画ステート |
| `0x00004000` | f8b0 が `0x45d694` の成分 1,4,6,9 を 0、成分 5 を 1.0 に置換して掛ける分岐 |
| `0x00020000` | 変換初期化時に `0x45d694` を前乗算する |
| `0x00800000` | `f4b0` の毎フレーム更新における粒子先頭 `0x00..0x0F` へのグループ変換コピーを抑止する。生成時コピー（`e650`）には適用されない（`yur0`/`pik3`） |
| `0x01000000` | `0x55` override テクスチャによる 2 パス描画を有効化（`spe0`） |
| `0x00100000` | 共有デフォルトテクスチャへ差し替え（Shell 未使用。1x1 白テクスチャまたは NULL を既定として扱う設計決定） |
| `0x00200000` | f8b0 の ground 補正を無効化する |
| 下位ニブル `0xF` | `0xD` で更新時のグループ変換 `(16, -16, -16)` 分岐、f8b0 の専用分岐、描画で `ZENABLE` 無効。Shell は 1 または 0 |

- **出力**: 描画・更新可能な `EffectGroup`。
- **エラー**: 不正レコード長、範囲外参照、欠損 ID はスキップしてログに残す。

### F-04 パーティクル生成（list2）

- **入力**: グループ、スポーン時刻差分 `spawnDt`。
- **処理**:
  - パーティクルバッファをゼロ初期化し、`scale = 1.0` とする。
  - `particle[0x00..0x0F]` にグループ変換 `group+0x60` をコピーする
    （追従対象が NULL のとき。生成時コピーは `groupFlags & 0x00800000` で抑止されず、
    同フラグは `ParticleFrameUpdate` の毎フレーム更新コピーのみを抑止する）。
  - `particle[0x40] = group`、`particle[0x41] = group->id` を設定する。
  - 位置 `pos` は 0 から開始する（anchor は行列構築時に加算する）。
  - list2 を先頭から走査し、種別ごとに初期化する。主要な型は下表のとおり。

  | list2 type | 機能 |
  |---|---|
  | `0x02/0x0B/0x12` | チャンネルベクトルへ固定値を設定 |
  | `0x03/0x0C/0x13` | チャンネルベクトルへ `uniform(-rec_i, +rec_i)` を加算 |
  | `0x06` | 球面配置（radius/yaw/pitch、roll なし）で `pos` に加算 |
  | `0x07` | 方向・速度ベクトルを `Rz*Ry` で回転して `pos` に加算（チャンネルは変更しない） |
  | `0x08/0x41` | 正規化した `pos` 方向をチャンネルベクトルへ加算（`0x08` は `rec+4`、`0x41` は `rec+4 * Rand01()`） |
  | `0x09/0x0A` | 初期回転（固定／各軸 `uniform(-amp, +amp)` 加算） |
  | `0x0F/0x10/0x11` | 初期スケール（固定／各軸 `+= rand * rec_i`／共通 `+= rand * rec+4`） |
  | `0x16–0x18` | 初期色（固定／各成分 `+= rand * byte/255`／RGB 共通 `+= rand * byte/255`） |
  | `0x1F` | 螺旋配置（角度、範囲、`Rz*Ry`、条件付きカメラ基底） |
  | `0x21–0x2F/0x33–0x36/0x59–0x5B` | キーフレームカーソルを初期化 |
  | `0x31` | チャンネルベクトルへ `Rand01() * rec+4` を全軸加算（pos ではない） |
  | `0x3B` | `(spawnCounter + 1) * rec_i` を回転各軸に加算し、さらに各軸 `+π` |
  | `0x3C` | 子グループへ粒子固定部 0x42 DWORD をコピーし、`FUN_0040e600(child, spawnDt)` で起動する |
  | `0x44/0x53/0x6A` | 子グループを生成し、`duration = 親の lifetimeSec`、`child+0x5c = parent+0x5e` とする。`0x44` は粒子 0x42 DWORD を子の `+0xa0` へコピーし、`child+0x5d` は 0 のまま、`f8b0` を呼ばない（`child+0x60` は loader の変換テーブル結果）。`0x53`/`0x6A` は子の `+0x5d=1` とし、`f8b0` で初期変換を作る（`0x6A` は arg3=1、`0x53` は arg3=0、arg4=0） |
  | `0x45/0x47/0x49` | 追従対象が非 NULL のときのみ実行（スタンドアロンではスキップ） |
  | `0x4F` | 点テーブルから `(spawnCounter % count + 2) * 0x10` の XYZ を `pos` に加算 |
  | `0x55` | 上書きテクスチャの色・パラメータを設定 |
  | `0x67` | `pos = -ext[ch] * lifetimeSec * 60`（参照元はチャンネルベクトル） |

  - キーフレームバインド（`0x21–0x2F/0x33–0x36/0x59–0x5B`）は list2 のレコード順に
    `ext[ch+1]` を上書きするため、同一チャンネルでは後勝ちとなる。
  - list2 走査後に `spawnCounter++` し、末尾で生成粒子を `spawnDt` で
    `FUN_0040f4b0` により 1 回更新する。
- **出力**: バッファへ追加された 1 パーティクル。
- **関連**: 入力設計書 §5.5。

### F-05 パーティクル毎フレーム更新（list3）

- **入力**: グループ、パーティクル、`dt`。
- **処理**:
  1. 寿命と積分時間を計算する:
     - `oldAge = particle[0x3B]`、`newAge = oldAge + dt`。
     - `lifetime == 0` または `newAge < lifetime` のとき:
       `alive = 1`、`ratio = (lifetime == 0) ? 0 : newAge / lifetime`、`dtEff = dt`。
     - それ以外（寿命超過）のとき:
       `alive = 0`、`ratio = 1.0`。`lifetime <= oldAge` なら `dtEff = 0`、
       そうでなければ `dtEff = lifetime - oldAge`。
  2. `dtEff != 0` なら更新前の `pos` を `particle[0x3D..0x3F]` に退避する。
  3. `fdt = dtEff * 60.0f` を定義し、list3 を走査して種別ごとに処理する:
     - `0x02/0x05/0x08`: チャンネルベクトル×`fdt` を pos/rot/scale へ加算
     - `0x03/0x06/0x09`: チャンネルベクトルへ値×`fdt` を加算
     - `0x0F–0x21`: `particle[type+0x11]` へキーフレーム補間（回転 `0x12–0x14` は factor π）
     - `0x25`: 親粒子固定部を子グループの状態へコピー
     - `0x27/0x28`: UV オフセットへ値×`fdt` を加算
     - `0x2C`: チャンネルベクトルへ指数スケール `rec^fdt` を適用
     - `0x35–0x37`: `particle[type+2]`（0x37–0x39）へキーフレーム補間（factor 1）
     - `0x33/0x46`: `ext[ch]` が指す子グループへ親粒子の行列を適用
       （`BuildParticleMatrix`、`0x33` は arg3=0、`0x46` は arg3=1、arg4=0。
       子ポインタ NULL なら何もしない）
  4. `dtEff != 0` なら `particle[0x3D..0x3F] = pos - oldPos` を保存する。
  5. `particle[0x3B] = newAge`、`particle[0x3C] = ratio` を保存し、`alive` を返す。
- **出力**: 更新後のパーティクル状態と生存フラグ。
- **描画行列との関係**: `ParticleFrameUpdate`（`FUN_0040f4b0` 相当）は
  粒子自身の描画行列を構築しない。`FUN_0040f8b0` 相当の呼び出しは
  `0x33/0x46` の子グループ変換更新のみである。粒子自身の行列は描画準備
  （F-07 / F-10 / F-14、`FUN_0040e300` 相当）で
  `BuildParticleMatrix(g, p, arg3=groupFlags&1, arg4=1)` により `particle+0x40`
  へ構築される。
- **エラー**: 未知の list3 型は読み飛ばす（ログは 1 回のみ）。

### F-06 キーフレーム補間

- **入力**: カーソル `ext[ch+1]`、対象フィールド、`oldRatio`、`newRatio`、倍率 `factor`。
- **処理**:
  1. `oldRatio == newRatio` またはカーソル NULL なら何もしない。
  2. カーソルはキーフレームチャンク `+0x10`（pair 0、ベース）を指す。
     最初の実キーは `cursor+8`（pair 1）とする。
  3. 初期値は現在の対象フィールド値を使い、pair 1 へ向けて補間する。
  4. `newRatio > nextTime` の間、キーを進めてカーソルを更新する。
  5. 区間内は線形補間する。分母が 0 の場合は次の値を使用する。
  6. 回転チャンネル `0x12–0x14` は `factor = π` を掛ける。
  7. キーフレームカーソルはパーティクルごとに保持する（共有しない）。
- **出力**: 補間結果（粒子のスカラーフィールドへ書き込まれる）。
- **行列・エレメントとの対応**:
  `FUN_0040f820` 自体は `D3DXMATRIX` を作らず、`FUN_0040f4b0` の list3 処理で
  粒子のスカラーフィールドを更新する。その値が描画準備 `FUN_0040e300` の
  `FUN_0040f8b0` で `D3DXMATRIX` に変換され、エレメント描画へ適用される。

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
  1. `FUN_0040f4b0` が list3 のキーフレーム更新を実行し、
     `particle[type+0x11]`（`0x0F–0x21`）または `particle[type+2]`
     （`0x35–0x37`）へ補間値を書く。粒子自身の描画行列はここでは作らない
     （`FUN_0040f8b0` の呼び出しは `0x33/0x46` の子グループ変換更新のみ）。
  2. `FUN_0040e300` が可視粒子ごとに
     `FUN_0040f8b0(group, particle, particle+0x40, arg3=groupFlags&1, arg4=1)`
     を呼び、キーフレーム更新後の `pos/rot/scale` から `D3DXMATRIX` を構築する。
  3. `FUN_0040e460` が粒子行列 `particle+0x40` を使ってエレメント Draw を呼び、
     各エレメントは `D3DXVec3TransformCoord(vertex, particle+0x40)` で頂点を
     CPU 変換する（`D3DTS_WORLD` は単位行列）。
  4. キーフレーム値から行列への変換は `FUN_0040f8b0`（F-07）が担当するため、
     `EvalKeyframe` の結果を直接 `D3DXMATRIX` として扱ってはならない。

### F-07 パーティクル行列構築

- **入力**: グループ、パーティクル、`arg3`（カメラ基底）、`arg4`（ground 補正）。
  入力となる `pos/rot/scale` は F-05 / F-06 でキーフレーム更新された粒子フィールドである。
- **呼び出し**: 描画準備 `FUN_0040e300` が可視粒子ごとに
  `BuildParticleMatrix(g, p, arg3=(groupFlags & 1), arg4=1)` を呼び、
  `particle+0x40` に構築する。`FUN_0040f4b0` は `0x33/0x46` の子変換更新で
  同じ関数を使うだけで、粒子自身の描画行列は構築しない。
- **処理**:
  - 回転は既定 `Rz(rot.z) * Ry(rot.y) * Rx(rot.x)`。
    `groupFlags & 0x200` のときは別のオイラー式を用いる。
  - スケールは `groupFlags & 0x2` のとき `R * S`、それ以外は `S * R`。
  - `T = anchor + pos` を点として
    `P_world = TransformCoord(T, particle[0x00..0x0F])` を計算する。
    `TransformCoord` は w=1 の点変換なので粒子行列の平行移動を含み、
    `P_world = T * M_linear + M_translation` となる。
  - カメラ／ビルボード／固定行列分岐:
    - `groupFlags & 0x4000`: `0x45d694` をローカル行列へコピーし、成分 1,4,6,9 を 0、
      成分 5 を 1.0 に置換して掛ける。他の `0xc0` 分岐は通らない。
    - `groupFlags & 0xc0 == 0`:
      - `arg3 != 0`: 固定行列 `0x45d694` を掛ける。
      - `arg3 == 0 && (group->headerFlags & 8) != 0`: 粒子先頭 `0x00..0x0F` を掛ける。
      - それ以外: 何もしない。
    - `groupFlags & 0xc0 == 0xc0`: カメラ方向 `V` と定数 0 軸（`0x4518bc`）から
      外積・正規化で正規直交基底を構成して掛ける。
    - `groupFlags & 0xc0 == 0x40`: 前フレーム位置差分 `particle[0x3D..0x3F]` を
      方向ベクトルとして `TransformNormal` で変換・正規化する
      （w=0、平行移動成分を含めない）。`groupFlags & 1` が立っていれば `V` との外積、
      立っていなければ定数 0 軸との外積で正規直交基底を構成して掛ける。
    - その他の値（`0x80` 等）: 単位行列相当を掛ける。
  - 出力の平行移動 `out.translation` には `anchor + pos` ではなく `P_world` を設定する。
  - ground 補正は `arg4 != 0` かつ `(groupFlags & 0x200000) == 0` のとき行う:
    `C = camera eye`、`P = P_world`、`len = |C - P|`、
    `g = groundValue`（group+0x1d0）、`factor = (len + g) / len`。
    `out = Scaling(factor, factor, factor) * out` を左から乗算し
    （線形部のみ `factor` 倍、平行移動行は `P_world` のまま）、
    その後 `translation -= g * normalize(C - P)` とする。
  - `groupFlags & 0xF == 0xD` のときは `out.translation = anchor + pos` を設定後に
    `group+0x60` を掛けて即 return する（`TransformCoord`・カメラ基底・ground 補正は通らない）。
- **出力**: 4×4 描画行列。
- **写像**: AltanaView のカメラは RH の view / projection で、
  `0x45d694` は `B = diag(1,-1,-1) * V^T`（`B * V = diag(1,-1,-1)`）である。
  `0x45d654` は view の逆行列で、下位ニブル `0xD` は view 空間（画面空間）描画になる。
  Palladium のカメラ・基底・座標変換は F-14 と構造設計書 §6.2〜§6.3 に従う。

### F-08 グループ更新・スポーン管理

- **入力**: グループ、`dt`。
- **処理順**:
  1. list1 の `0x11`（`rec+4 != 0`）なら `FUN_0040e580` 相当の変換初期化を実行する。
     `groupFlags & 0xF == 0xD` のときは
     `group+0x60 = Scaling(16,-16,-16) * 0x45d654` を設定する。
  2. 既存パーティクルを順に `ParticleFrameUpdate(dt)` で更新する。
  3. 生存フラグが 0 の粒子について F-13 の期限切れ処理を行い、
     `persistParticles` でない粒子を削除対象とする。削除は合算して最後に 1 回詰める。
  4. `group+0x50 -= dt` とする。
  5. `0 <= group+0x58 && group+0x50 < group+0x58` の間、以下を繰り返す:
     - `spawnDt = group+0x58 - group+0x50`
     - `spawnBatchCount` 個の粒子を `SpawnParticle` で生成する
     - `group+0x5c == 0` または `group+0x54 <= group+0x58` なら
       `group+0x58 -= group+0x54`、それ以外は `group+0x50 = group+0x54 + group+0x50`
  6. 終了条件 `noAutoEnd == false && particleCount == 0 && group+0x50 < 0` を満たすと
     グループを終了する。
  7. 子グループへ同じ `dt` で再帰的に更新をかける。
- **出力**: グループと子グループの更新結果、終了フラグ。
- **関連**: タイマー初期値は `+0x50 = +0x58 = duration`、`+0x54 = spawnPeriod`、
  `+0x4c = spawnCount`、`+0x5c = flag79`。`lifetime == 0` のとき `flag79` は 0 にクリアされる。

### F-09 子グループ連携・寿命

- **入力**: 親グループ、子チャンク、親パーティクル状態。
- **処理**:
  - `0x44`/`0x53`/`0x6A`: 生成時に子グループを作り、持続時間を親粒子の
    `lifetimeSec`、`child+0x5c` を親の `+0x5e` にする。
    `0x44` は `f8b0` を呼ばず、`child+0x5d` は 0 のまま、粒子固定部 0x42 DWORD を
    子の `+0xa0` へコピーする（`child+0x60` は loader の変換テーブル結果。
    `child+0x5d == 0` のため list1 `0x11` による変換テーブル再初期化の対象になる）。
    `0x53`/`0x6A` は子の `+0x5d=1` とし、`f8b0` で初期変換を作る
    （`0x6A` は arg3=1、`0x53` は arg3=0、arg4=0）。
  - `0x3C` と list4 `0x01`: ロード時に休眠子グループを作る
    （`duration=0`、`noAutoEnd=true`、`transformFromParent=true`）。
    スポーン時の `0x3C` は粒子固定部 0x42 DWORD を子へコピーし、
    `FUN_0040e600(child, spawnDt)` で起動する。
  - 期限切れ時（`FUN_00410090`）に list4 `0x01` の子へ親粒子固定部をコピーし、
    `FUN_0040e600(child, overrun)` で子を起動する。
  - `list3 0x25` は親粒子固定部を子の状態領域へコピーする（AltanaView は
    子の `transform` 自体は変更しない）。
  - `list3 0x33/0x46` は子の変換を親粒子行列から更新する
    （`0x33` は arg3=0、`0x46` は arg3=1）。親行列は子の
    `P_world = TransformCoord(anchor+pos, particleMatrix)` に 1 回だけ適用され、
    `f8b0` の線形部で「粒子行列を掛ける分岐」と「カメラ基底を掛ける分岐」は
    排他なので、`0x46`/`0x6A` のカメラ基底は二重適用されない。
  - 子は親が所有し、親の破棄時に再帰破棄する。スケジュール終了後は解放せず保持し、
    エフェクト再読み込み時に解放する。

### F-10 描画ステート・2パス描画

- **入力**: グループ、パーティクル配列。
- **処理**:
  1. 描画前に AltanaView 互換の RH view / projection を
     `D3DTS_VIEW` / `D3DTS_PROJECTION` に設定し、`D3DTS_WORLD` は単位行列のまま
     にする（F-14）。
  2. `blendFlags` がある場合、`D3DRS_BLENDOP` を bit1 で `ADD`/`REVSUBTRACT`、
     `D3DRS_DESTBLEND` を bit2 で `ONE`/`INVSRCALPHA` に設定する。
     既定は `SRCALPHA / ONE`。
  3. `groupFlags` に従い描画ステートを設定する:
     - bit12 (`0x1000`): `ZWRITEENABLE` 有効／無効
     - 下位ニブル `0xF`: `0xD` なら `ZENABLE` 無効、それ以外は `ZENABLE` 有効
     - `CULLMODE` は変更しない
     - `0x100000`: 共有デフォルトテクスチャへ差し替え（Shell 未使用。
       1x1 白テクスチャまたは NULL を既定として扱う設計決定）
  4. 可視条件（alpha > 0、scale のいずれかの成分が非 0、寿命比 < 1）を満たす
     パーティクルについて、`FUN_0040e300` で構築済みの粒子行列と、
     キーフレーム更新済みの色・UV オフセットをエレメント描画へ渡す。
  5. `groupFlags & 0x01000000` かつ override テクスチャがある場合、
     `ALPHABLENDENABLE=1`、`DESTBLEND=ONE`、`ZWRITEENABLE=FALSE`、
     `ZENABLE=FALSE` でもう一度描画する（2 パス目）。
     2 パス目は ElementA のみが対応し、ElementB/C/Ring は no-op。
  6. テクスチャキャッシュは既存の `RegisterTextureChunk` を利用する。
  7. 深度ソート `FUN_0040e300` により粒子の描画順を決める。
     深度キーは粒子行列の平行移動とカメラ前方向の内積で、降順に並べる。
- **出力**: D3D9 への描画。

### F-11 エレメント描画

- **入力**: パーティクル行列、寿命比、色乗算値、UV オフセット、上書きテクスチャ、
  テクスチャ色・パラメータ。
- **処理**:
  - **色乗算**: 各成分 `min(255, (a * b) >> 7)`（`0x80` が等倍）。
  - **パーティクル色→バイト**: `f <= 0 → 0`、`f >= 1 → 255`、
    それ以外は `(int)(f * 255 + 0.5)`。
  - **共通座標変換**: 頂点位置は CPU 側で
    `D3DXVec3TransformCoord(vertex, particleMatrix)` により world 座標へ変換し、
    `D3DTS_WORLD` は単位行列のまま固定機能の view / projection へ渡す。
  - **ElementA (`0x1F`)**: FVF `0x152`、ストライド `0x24` の頂点を
    テクスチャグループ単位で描画する。頂点位置を `TransformCoord`、法線は 0、
    頂点色は `FUN_00401f70(粒子色, 頂点色)`、UV は頂点 UV＋粒子 UV オフセット。
    次グループへの頂点送りは `cnt * 3` 頂点。
    2 パス目は `particleMatrix * view * RotationYawPitchRoll(TEXPARAM)` で
    法線を view 空間へ変換し、正規化・`+0.5` で UV を生成する。
  - **ElementB (`0x21`)**: LOD は `(int)(lodCount * particleRatio)`。
    `count * 6` 頂点 / `count * 2` 三角形で描画し、位置を `TransformCoord`。
    override の 2 パス目は存在しない。
  - **ElementC (`0x25`)**: 24 バイトの `SimpleVertex` を使い、
    `particle[0x2F..0x32]` の重みを正規化して複数頂点位置を重み付き合成し、
    `TransformCoord` で world 座標へ変換する（寿命比 A/B 補間ではない）。
  - **ring (`0x24`)**: FVF `0x42` の三角形ストリップ。`sides` / `radius[3]` /
    `ringColor[3]` から頂点を作り、`TransformCoord` で world 座標へ変換する。
- **関連**: 入力設計書 §5.8。

### F-12 タイムライン実行

- **入力**: `Effect` のタイムライン、`dt`。
- **処理**:
  - 毎フレーム先頭で残り時間 `Effect+0x1c` を `dt` 減算し、
    負の間レコードを処理して `delta/60` を加算する。
  - レコード形式と処理ループ:
    - タイムライン状態: カーソル `Effect+0x18`、残り時間 `Effect+0x1c`、
      終了フラグ `Effect+0x20`、ワールド／文脈 `Effect+0x08`、
      現在ファイル文脈 `Effect+0x0c`、変換文脈チェーンルート `Effect+0x10`。
    - `Effect+0x20 != 0` なら即 return。
    - `Effect+0x1c -= dt` し、負の間レコードを処理する。
    - レコードヘッダ: `rec[0]` = op、`rec[1] & 0x1f` = DWORD 長、
      `rec+4` (u16) = delta フレーム、`rec+6` (u16) = グループ生成時の
      継続／開始フレーム。
    - 各 op 処理後、`Effect+0x1c += u16(rec+4) / 60`、
      カーソル `+= (rec[1] & 0x1f) * 4`。
    - `op == 0` なら即 return。`0x3D` は `0x3E` まで、
      `0x69` は type 0 まで読み飛ばす。
  - op ごとの処理:

  | op | 機能 |
  |---|---|
  | `0x02` | 現在の文脈キーから type 5 チャンクを解決し、`SpawnGroup(world, chunk, u16(rec+6)/60)` でグループ生成。ワールドのグループリストへ登録し、グループの vtable+4（ロード）→ vtable+0xc（`-残り時間`）で初期化・catch-up する。 |
  | `0x3F` | `rec+0x10` の DWORD を type 5 チャンク ID として現在のファイル文脈から解決する。以降は `0x02` と同じ（グループ生成・登録・vtable+4 → vtable+0xc(-残り時間)）。 |
  | `0x03` | type 7 チャンクを現在文脈→共有文脈の順で解決し、`CreateSubSchedule(world, chunk, parent=0)` でサブスケジュール生成。登録・vtable+4・vtable+0xc(-残り時間) を行う。 |
  | `0x3B` | `rec+8` の DWORD を type 7 チャンク ID として **共有文脈**から解決する。`CreateSubSchedule(world, chunk, parent=this)` で生成・登録・初期化・catch-up 後、`Effect+0x1c = 0`、`Effect+0x20 = 1` として現在のタイムラインを終了する。 |
  | `0x57` | `rec+8` の DWORD を type 7 チャンク ID として `ResolveRuntimeChunk(id, 7, &fileCtx, &chunk)` でワールド全体の文脈から解決する。見つかった場合のみ `CreateSubSchedule(world, chunk, parent=0)` で生成・登録・初期化・catch-up する。現在のタイムラインは終了しない。 |
  | `0x3C` | `targetScheduleEnabled`（`world+0x15`）が非 0 のときだけ、`parent=this` の別サブスケジュールを生成して現在のタイムラインを終了する。 |
  | `0x0A/0x0B/0x4A/0x53/0x60` | 音イベント。既存の Palladium 音声処理を呼ぶ。 |
  | `0x05` | AltanaView の `FUN_0040ab60` に相当する特殊アクション。type `0x2B`（WorldAnimation）は Palladium エンジンでは表示対象外（`D:\projects\ModelTest` 側で扱う）なので、時刻送りのみとする。 |
  | `0x3D` | 後続の `0x3E` まで読み飛ばす（`0x3E` 自体に個別処理はない）。 |
  | `0x69` | type 0 まで読み飛ばす（次の op 0 で終了する）。 |
  | その他 | 個別処理せず delta 時間のみ加算して進む。 |

  - サブスケジュール生成:
    - AltanaView `FUN_00410350` / `FUN_004102f0` 相当。
    - 0x24 バイトのサブスケジュールオブジェクト（vtable `0x451e2c`）を生成し、
      親タイムライン／ワールド文脈／チャンク、親の `+0x2c` からの開始時刻、
      親の `+0x24` からのレコードカーソル、`remaining = 0`、`finished = 0` を設定する。
    - ワールドのサブスケジュールリストへ登録し、vtable+4（初期化）→
      vtable+0xc（`-残り時間`）で catch-up する。
    - `parent=0`: `0x03` / `0x57`、`parent=this`: `0x3B` / `0x3C`。
  - 参照解決 `ResolveRuntimeChunk` はワールドの文脈配列（`+0x20/+0x24`）を走査し、
    各文脈の `+0x0c` のチャンクロード済みリスト（`+0x18/+0x1c`）から
    4CC ID とチャンク種別が一致するものを返す。
  - グループ／サブスケジュール生成直後の catch-up は、`Effect+0x1c` の
    負の残り時間を dt として 1 回更新をかける。
  - Shell `main` の `0x03 tgt0`（delta=59）は、`tgt0` を先に生成してから
    59 フレーム待つ。
  - 位置引数の単位はフレーム（1/60 秒）とする。
  - 「`0x55` 未解決 324 件」「op `0x03` 未解決 13,103 件」はコード分岐ではなく
    入力カタログの照合で残ったデータ件数であり、上記 op 処理の実装には影響しない。

### F-13 期限切れ粒子・再利用

- **入力**: 寿命超過したパーティクルと `overrun = age - lifetime`。
- **処理**:
  1. list4 `0x01` の子がある場合、粒子固定部 0x42 DWORD を子の `+0xa0` へコピーし、
     `FUN_0040e600(child, overrun)` で子を起動する。
  2. `persistParticles`（list4 `0x05`）が有効なら、以下のリセット後に
     粒子を再利用する:
     - `ratio = 0`、`age = 0`
     - 回転各軸（`0x23..0x25`）から `rot / 2π` の整数部×2π を減算
       （整数部は `FUN_0044c55c` で取得）
     - UV オフセット（`0x2D/0x2E`）から整数部を減算
     - list2 のキーフレームバインドを走査し、`ext[ch+1] = rec+8` にカーソルを再設定
     - `FUN_0040f4b0(group, particle, overrun)` を呼ぶ
  3. `persistParticles` が無効なら粒子を削除対象とし、まとめて詰める。
- **出力**: 残存または再利用された粒子、起動された子グループ。

### F-14 DX9 3D 描画パイプライン

- **入力**: 描画対象のグループ、パーティクル、カメラ状態。
- **処理**:
  1. **固定機能パイプライン**: Direct3D 9 の固定機能 T&L を使用し、
     シェーダは使わない。頂点は FVF 付きの動的 VB または
     `DrawPrimitiveUP` で提出する。
     - ElementA: FVF `0x152`（36 バイト）。
     - ElementC: 24 バイトの `SimpleVertex`。
     - Ring: FVF `0x42`（16 バイト）。
  2. **カメラ設定**: 描画前に `D3DTS_VIEW` と `D3DTS_PROJECTION` を
     AltanaView 互換の RH 行列に設定する。
     - projection: `fovY = 1.0 rad`、`aspect = 1.21875`（取得時）、
       `near = 0.125`、`far = 64`、`_34 = -1`、`_33 = -1.001957`、
       `_43 = -0.125245`。
     - view: eye `(2.252995, -1.49013, 0.678575)`、
       forward `(-0.938802, 0.20173, -0.279194)` を満たす RH ビュー。
     - `D3DTS_WORLD` は粒子ごとに設定せず、単位行列のままにする。
  3. **座標変換**: 各頂点位置を CPU 側で
     `D3DXVec3TransformCoord(vertex, particleMatrix)` により world 座標へ変換し、
     GPU では view → projection のみを適用する。
     法線・前フレーム差分などの方向ベクトルは `D3DXVec3TransformNormal` を使う。
  4. **深度ソート**: `FUN_0040e300` 相当で RenderList を構築し、
     `dot(particleMatrix.M[3][0..2], cameraForward)` の降順で描画する。
  5. **状態管理**: 描画前後で `CreateStateBlock` により状態を保存・復元する。
     グループごとに Z / ブレンド / テクスチャステージ / フィルタを設定する。
     2 パス目は `ALPHABLENDENABLE=1`、`DESTBLEND=ONE`、`ZWRITEENABLE=FALSE`、
     `ZENABLE=FALSE` で描画する。AltanaView は固定機能ライト `0x45d710` も
     設定する（`SetLight(0, 0x45d710)`）。
  6. **ビルボードと画面空間分岐**:
     - カメラ基底 `0x45d694` は `B = diag(1,-1,-1) * V^T` として適用する。
       ビルボードは view 適用後に `local * diag(1,-1,-1)` となる。
     - 下位ニブル `0xD` は `Scaling(16,-16,-16) * view^{-1}` を使い、
       view 適用後に画面空間へ落とす。
- **出力**: AltanaView と同じ 3D 投影・深度順・画面位置で描画されたフレーム。
- **関連**: 入力設計書 §5.8、構造設計書 §6.2〜§6.4。

---

## 4. 画面反映とタイミングの機能要件

1. **フレーム進行**: 33ms ごとに `UpdateEffectFrame` を 2 回呼ぶ。
   位置引数はフレーム単位（1/60 秒）。
2. **グループ更新順**: 「既存粒子更新 → 期限切れ処理・削除 → タイマー減算 →
   スポーン → 子グループ更新」の順を守る。
3. **スポーン**: 予定時刻を超えた分は `spawnDt` を渡して即時に 1 回更新する。
4. **描画可視条件**: alpha > 0、スケール非 0、寿命比 < 1。
5. **スケジュール**: 既定は `main`。エフェクト切替時に前の選択を引き継がない。
6. **描画の見え方**: AltanaView と同じ形状・枚数・回転方向・画面平面性・
   透明/加算の見え方を満たすこと。

---

## 5. エラー処理・境界条件

| 条件 | 振る舞い |
|---|---|
| レコード長 0 またはファイル範囲外 | 読み飛ばしてログに残す |
| 参照チャンク／ID が存在しない | 該当処理をスキップし、ログに残す |
| 未知のレコード型 | AltanaView と同様に読み飛ばす（ログは 1 回） |
| キーフレーム区間の分母 0 | 次の値を採用する（0 除算を避ける） |
| 粒子／子グループ上限超過 | 追加をスキップして 1 回ログを出す |
| `lifetime == 0` | 寿命切れにせず、`ratio = 0` として扱う |
| `noAutoEnd == true` | 粒子数 0・時間超過でも自動終了しない |
| `persistParticles == true` | 寿命超過粒子を削除せずリセットして再利用する |
| DAT バッファの書き換え | 行わない（`payloadCopy` 側のみ書き換える） |

---

## 6. 非機能要件

- 既存の `tools\verify_window.ps1` と `tools\verify_panel.ps1` が通ること。
- 既存のテクスチャキャッシュ、サウンド、パネル、スケジュール選択 UI を壊さないこと。
- Shell の既存描画（緑のシェル）自体が消えないこと（反目標）。
- 新しい外部ライブラリやデバッグ専用依存を持ち込まないこと。
- 起動・終了・エフェクト再読み込みでメモリリークやダングリング参照を起こさないこと
  （子グループは親所有で再帰解放）。
- DAT の読み込みバッファを直接書き換えて破壊しないこと。

---

## 7. 検証・受け入れ条件

1. **ビルド**: `build.bat` / MSBuild Release|Win32 が成功する。
2. **既存検証**: `tools\verify_window.ps1`、`tools\verify_panel.ps1` が成功する。
   Shell の既存描画（緑のシェル）が消えないことも確認する。
3. **単体テスト**: キーフレーム、チャンク解決、グループロード、粒子生成、
   毎フレーム更新、行列、子グループのテストが成功する。
   `m2sx` のキーフレーム補間値を t=0.0/0.5/1.0 で期待値と照合する。
4. **カタログ走査**: `List\Effect\*.csv` の全キー（3,304 キー、DAT 存在 3,226）を走査し、
   - AltanaView が個別処理する型に未実装がないこと
   - AltanaView が処理しない型（list2 `0x19`/`0x1D`/`0x32`/`0x56`/`0x82`、
     list3 `0x0E`/`0x0D`/`0x0B`、未処理タイムライン op など）が読み飛ばされること
   を確認する。
5. **代表エフェクト比較**: `10/9`（ケアル）、`11/17`（ファイア）、`10/56`（シェル）、
   および `ring` / `0x67` / list4 `0x01` / タイムライン `0x05`・`0x57` を含む効果を
   各 1 件比較する。
6. **Shell 同刻比較**:
   - AltanaView は `AltanaView.ini` の `[Graphics] Alpha=1` に変更し、
     スケジュール `main`（`Schedule=0`）で Play を押す。撮影後に `Alpha=0` へ復元する。
   - Palladium は `main` 固定で再生し、タイトルだけでなく選択中スケジュールが
     `main` であることを確認する。
   - タイミングは Play クリック／キー入力時刻ではなく、実際の描画開始
     （最初の変化）を基準に揃える。AltanaView の約 0.3 秒の UI 遅延を考慮する。
   - 期待する見え方:
     - 約 0.4〜0.8 秒: 3 つの魔法陣が重なって回転する。
     - 約 1.2〜2.0 秒: 大きさの異なる 3 つの半透明スクエアが Z 軸周りに回転し、
       上下に白いオーブ、周囲に星が出る。
     - 3.2 秒以降: フェードと残存火花。
   - 形状・枚数・回転方向・透明/加算の見え方まで一致することを合格条件とする。
   - 比較画像は `screenshots/shell_sync_contact.png` と `screenshots/shell_sync_*.png`
     に保存する。
7. **クラッシュ耐性**: 境界外参照・0 長レコード・欠損 ID を含む DAT でも
   例外なく継続する。

---

## 8. 未解決事項（分類）

AltanaView の解析状況と Palladium の実装・検証状況を分離して記録する。

### 8.1 AltanaView 解析上の未確定

構造上の未確定はなし。汎用チャンネルエフェクトエンジンに必要な AltanaView の
構造・条件・式は本設計書と AltanaView 構造設計書で確定済み。type `0x2B` は対象外。
カタログ件数（`0x55` 324 件、op `0x03` 13,103 件）はデータ照合の残数で、
コード分岐の未解析ではない。変換テーブル・スロット・`0x72` 外部値は
エフェクト DAT ではなく AltanaView 対象文脈の type `0x29` `'tar '` チャンクから
供給され、既定文脈の entry 21 `(0,-0.65,0)`、外部値 `-1.04f`、カバー範囲
（index 0..49、max slotIndex 82 < count 93）を確認済み（構造設計書 §3.8）。
残るのは `0xc0`/`0x40` 基底の表示上の軸符号、Shell 同刻画像など表示上の確認のみ
（AltanaView 構造設計書 §7.1）。

### 8.2 Palladium 実装待ち（設計は確定済み）

- `groupFlags & 0xc0`、下位ニブル `0xD`、`0x4000` のビルボード／行列分岐。
- タイムラインの catch-up（負の残り時間を渡す）。
- ElementC の `particle[0x2F..0x32]` 重み付き補間。
- AltanaView 準拠文脈チェーンの接続: `EffectGroup::runContext`（Effect）→
  `Effect::transformRoot`（`+0x10`）→ `transformContext`（`+0x0c`）→
  `owner`（`+0x08`）→ `entries`（`+0x18`）/`externalValue`（`+0x1c`）、
  `slotsBase`（`+0x0c`）を接続し、`T * TransformSlot`、bit3、`0x20000` 前乗算、
  `0x72` 外部値を実行する。既定データは構造設計書 §3.8。
- `0x07` の spawn 配置（Shell 未使用のため実装・比較未実施）。
- F-14 の DX9 3D 描画パイプライン（カメラ、CPU world 変換、固定機能頂点提出、
  深度ソート、Z ステート）。

### 8.3 Palladium 設計判断

- `0x72` 外部項: AltanaView 既定文脈の `owner->externalValue`（既定 `-1.04f`）を使用し、
  `groundValue = rec+4 + (*externalValue) * 0.25` とする。外部値 0 にはしない。
- `FollowTarget` 非 NULL 時: スタンドアロンでは対象なし。NULL 固定／no-op の扱い。
- AltanaView 準拠文脈の所有権: 組み込み既定
  `AltanaTransformRoot` / `AltanaTransformContext` / `AltanaTransformTableOwner`
  と組み込みデータはプロセス寿命の静的データとし、`Effect` は参照のみ持つ。
  サブスケジュール／子グループは `Effect::transformRoot` / `EffectGroup::runContext`
  を継承する。旧 `RuntimeContext` / `FileContext` はチャンク解決専用に分離する。

### 8.4 実機検証待ち（設計上の未解決ではない）

- Shell 同刻比較の再実施（UI 遅延・スケジュール既定値修正後）。
- `0xc0`/`0x40` 基底の表示上の軸符号確認（AltanaView 実機画像）。
- ring の AltanaView との画像比較。

### 8.5 整理済み

- `0x3C` 子の追従は List 構造＋`particleState` で表現し、起動タイミングは F-09 で定義済み。
- タイムライン op `0x3F/0x3B/0x57` は F-12 で確定。
- WorldAnimation / op `0x05` は type `0x2B` であり Palladium エンジン対象外。
- Shell `mah2` の list2 キーフレームバインドは `0x2B`（ch3、`m0cg`）と
  `0x2D`（ch0、`m0ca`）であり、同一チャンネル重複は存在しない
  （AltanaView 構造設計書 §7.2・56.DAT 実データ確認）。
