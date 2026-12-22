# ffxitool5 (Palladium.cpp) 再構築・Direct3D 9 対応 機能設計書

- 日付: 2026-12-22（レビュー指摘反映版）
- 状態: **Draft（再レビュー完了・ユーザー承認待ち）**
- 関連: `01-basic-design.md`, `03-detailed-design.md`

---

## 1. 機能一覧

| ID | 機能名 | 元関数（アドレス） | 状態 |
|---|---|---|---|
| F-01 | 起動・初期化 | `WinMain` (0x406350) | 実装済み・一部検証済み |
| F-02 | ウィンドウ・キー入力 | `WndProc` (0x406120) | 実装済み・未検証 |
| F-03 | FFXI データフォルダ解決 | `InitFFXIDataFolder` (0x401000) | 実装済み・一部検証済み |
| F-04 | VTABLE/FTABLE 参照・DAT 解決 | `_GetFileNameFromIDsub` (0x4010D0), `GetFIDFromID` (0x401280), `GetFileNameFromID` (0x4012E0) | 実装済み・タイトルで動作確認 |
| F-05 | DAT ファイル読み込み・チャンク探索 | `FFXIFile::LoadFile` (0x401360), `Load` (0x401440), `FindChunk` (0x402D00) | 実装済み・タイトルで動作確認 |
| F-06 | エフェクト読み込み・タイトル更新 | `LoadEffect` (0x405E30) | 4CC 修正済み・一部検証済み |
| F-07 | テクスチャキャッシュ登録・生成 | `RegisterTextureChunk` (0x402DF0), `CreatTex` (0x401580) | 実装済み・未検証（Levels 差分あり） |
| F-08 | main チャンク解析 | `FindMainChunk` (0x403AC0), `SetupMainChunk` (0x403A70) | 実装済み・一部検証済み |
| F-09 | エフェクトグループ解析 | `ParseEffectGroupChunk` (0x4041B0), `LoadEffectGroup` (0x4046D0) | 実装済み・**kind 割り当てにバグ** |
| F-10 | エレメント生成・設定 | `EffectElementA/B/C::Setup` | 実装済み・**A/C 割り当て逆転（要修正）** |
| F-11 | タイムライン処理 | `UpdateEffectFrame` (0x4057A0) | 実装済み・計測ログ確認（符号差あり） |
| F-12 | パーティクル生成・更新 | `UpdateParticleSystem` (0x404750), `UpdateParticle` (0x403880) | 実装済み・一部不一致 |
| F-13 | エフェクト描画 | `RenderFrame` (0x405AB0), `DrawEffectFrame` (0x4058F0), `DrawEffectGroup` (0x405610), `DrawParticleSprite` (0x4050B0) | 実装済み・**オリジナルと描画不一致（HUD 含む）** |
| F-14 | エレメント描画 | `EffectElementA/B/C::Draw` | 実装済み・**描画不一致（kind 割り当て原因候補）** |
| F-15 | サウンド再生 | `InitSoundDS`, `LoadSe`, `ImgLoad`, `WaveBuffer` | 実装済み・未検証 |
| F-16 | 終了・解放 | `FreeEffect` (0x405990), `FreeGroupData` (0x403A00), `CleanUpD3D`, `CleanUpDS` | 実装済み・未検証（元との差分あり） |
| F-17 | HUD 表示・effect.txt 読み込み | `WinMain`, `RenderFrame` | 実装済み・HUD 仕様不一致 |
| F-18 | デバッグログ表示 | `LogAppend`（再構築ヘルパー）, `DebugPrintf` (0x402D70), `RenderFrame` | 実装済み・一時 DBG 残留 |
| F-19 | メインループ・フレーム進行 | `WinMain` (0x406350) | 実装済み・一部検証済み |

---

## 2. 機能詳細

### F-01 起動・初期化

- **入力**: コマンドライン（未使用）、レジストリ、`effect.txt`、`ffxitool.ini`
- **処理**:
  1. `InitFFXIDataFolder` で FFXI フォルダ取得
  2. `CreateFontA(12, 0, 0, 0, 0, 0, 0, 0, 1 /*DEFAULT_CHARSET*/, 0, 0, 0, 0x30, "Arial")`
  3. ウィンドウクラス `Palladium`、初期タイトル `FFXIエフェクトビュア` で
     640×480 ウィンドウ作成（`hIcon = LoadIconA(hInstance,"main")`、
     `hCursor = IDC_ARROW`、`hbrBackground = GetStockObject(BLACK_BRUSH)`、メニューなし）
  4. `InitD3D` で D3D9 デバイス作成（HAL HW → HAL SW → REF の順にフォールバック）
  5. フォント生成:
     - 元: `FUN_0041398A(g_pD3DDevice, HFONT, &g_pFont)`（`GetObjectA` で `LOGFONTA` を取得し D3DX8 フォント生成）
     - 再構築: `D3DXCreateFontIndirectA(g_pD3DDevice, &D3DXFONT_DESCA, &g_pFont)`（Height=12, Weight=FW_NORMAL, MipLevels=1, CharSet=DEFAULT_CHARSET, Quality=DEFAULT_QUALITY, Pitch=0x30, FaceName="Arial"）
  6. `InitSoundDS` で DirectSound8 初期化
  7. `effect.txt` を開き、`*EFFECT INFO` セクションの `番号,名前` 行を
     `g_effectNames` に格納（詳細は F-17）
  8. `LoadEffect()` で `g_effectNo`（初期値 0xB20 = 2848）を読み込む
  9. F-19 のメインループへ入る
- **D3D 失敗時メッセージ**:
  - 元: `Direct3D8の初期化に失敗・・(- -)`（0x430444）
  - 再構築: `Direct3D9の初期化に失敗・・(- -)`
- **DS 失敗時メッセージ**: `DirectSound8の初期化に失敗・・(- -)`
- **`ffxitool.ini` 副作用**: `InitD3D` が `GetPrivateProfileIntA("GENERIC","LEVEL",1,".\\ffxitool.ini")` で読み取り、同じ値を `WritePrivateProfileStringA` で書き戻す。**値はデバイス種別に使用されない**（元実装は常に HAL HW→SW→REF フォールバック）。
- **現状**: ビルド・起動・タイトル表示確認済み

### F-02 ウィンドウ・キー入力（WndProc）

- **入力**: `WM_KEYDOWN`, `WM_DESTROY`, `WM_SIZE`, `WM_CREATE`, `WM_COMMAND`
- **キー割り当て**:
  | キー | 動作 |
  |---|---|
  | `k` | エフェクト番号 +1（元は最大 1001 回 `LoadEffect` を試行。`iVar3=1000` から `if (iVar3<0) break` のため） |
  | `m` | エフェクト番号 -1（同上、最大 1001 回） |
  | `Space` | 現在のエフェクトを再読み込み |
  | `1`〜`8` | 固定番号へジャンプ（0xAF1, 0xB80, 0xC33, 0xC60, 0xCC3, 0x113C, 0x1330, 0xD4E） |
  | `9` | 0xC44C |
  | `0` | 0xD66 |
  | `Q` | 0xBF8 |
  | `W` | 0xCED |
  | `E` | 0x13AE |
  | `R` | 0x13F8 |
- **処理**: 固定番号ジャンプは `g_effectNo` 設定 → `LoadEffect()`。
  `WM_DESTROY` は `PostQuitMessage(0)`。`WM_SIZE` は `DefWindowProcA`。
  `WM_CREATE` / `WM_COMMAND` は 0 を返す。その他は `DefWindowProcA`。
- **実装差**: 再構築版の `k`/`m` は `for (i=0; i<1000; i++)` で 1000 回（元は 1001 回）。
- **現状**: 実装済み、キー操作の実機検証は未実施

### F-03 FFXI データフォルダ解決（InitFFXIDataFolder）

- **入力**: レジストリ `HKLM\SOFTWARE\PlayOnline\InstallFolder\0001`
- **処理**:
  1. レジストリから文字列取得（32bit プロセスでは WOW6432Node にリダイレクトされ得る）
  2. 取得できない場合はメッセージボックス表示後、カレントディレクトリを使用
  3. 末尾に `\` がなければ追加
- **出力**: `g_ffxiDir[512]`
- **現状**: 実装済み、実行環境で FFXI フォルダ取得＆DAT 読み込みを確認

### F-04 VTABLE/FTABLE 参照・DAT 解決

- **入力**: ファイル番号 `dwID`
- **処理**:
  - `_GetFileNameFromIDsub(dwV, dwID)`:
    - `dwV` は 1〜5（ROM1〜ROM5）、それ以外は 0 を返す
    - ROM1: `VTABLE.DAT` / `FTABLE.DAT`
    - ROM2〜5: `ROMn\VTABLE<n>.DAT` / `ROMn\FTABLE<n>.DAT`
    - `VTABLE` の `dwID` バイト目を読み、0 なら失敗（`dwRead != 1` / `dwID >= dwSize` でも失敗）
    - `FTABLE` の `dwID*2` バイト目から WORD `f` を読み、
      `MAKELONG(f, v)` を返す（HIWORD=v=ROM 番号、LOWORD=f=ファイル番号）
  - `GetFIDFromID`: ROM5 → ROM4 → ROM3 → ROM2 → ROM1 の順で探索
  - `GetFileNameFromID`:
    - `dir = LOWORD(id) >> 7`（`/ 0x80`）、`file = LOWORD(id) & 0x7F`（`% 0x80`）
    - ver==1: `%sROM\%d\%d.DAT`
    - ver>=2: `%sROM%d\%d\%d.DAT`
- **出力**: DAT ファイルパス
- **エラー**: 見つからない場合は 0 / FALSE
- **現状**: 実装済み、`ROM\10\56.DAT` の解決を確認

### F-05 DAT ファイル読み込み・チャンク探索

- **FFXIFile::LoadFile**:
  - ファイルを `new BYTE[size]` に全読み込み（元実装は `ReadFile` の戻り値・読み取りバイト数を検査しない）
  - ファイル時刻を `GetFileTime` → `FileTimeToLocalFileTime` → `FileTimeToSystemTime` で保存
- **FFXIFile::Load(fno)**:
  - 既存バッファ解放 → `GetFileNameFromID` → `LoadFile`
- **FFXIFile::FindChunk(id, type)**:
  - 先頭から `DATHEAD` を読み、`id` と `type & 0x7f` を照合
  - `type < 0` は型ワイルドカード（型を問わず id 一致で返す）
  - `next`（19bit）×16 バイトで次のチャンクへ移動
  - `next==0` または `p >= pdat + dwSize` で終了
- **現状**: 実装済み、`main` チャンク取得を確認

### F-06 エフェクト読み込み（LoadEffect）

- **入力**: `g_effectNo`
- **処理**:
  1. 既存 `g_pEffect` を `FreeEffect` → `delete`
  2. テクスチャキャッシュ全 `Release`、カウント 0
  3. `g_debugLog[0] = 0`
  4. `g_effectFile.Load(g_effectNo)`
  5. DAT 先頭チャンクを検証: `type & 0x7f == 1`、`next != 0`、`next*16 <= dwSize`
  6. 全チャンクを走査し、`type & 0x7f == 0x20` を
     `RegisterTextureChunk(chunk + 0x10)` に渡す
  7. 元: `operator_new(0xc2c)` の後、先頭 DWORD のみ 0 クリア。
     再構築: `new Effect` + `ZeroMemory`（差分として明記）
  8. `FindMainChunk(effect, &g_effectFile, MAKEFOURCC('m','a','i','n'))`
  9. 成功時: `effect.txt` の名前一覧から `g_effectNo` を検索し、名前をコピー。
     名前が見つからなければ **DAT ファイル先頭 4 バイト（4CC）を名前として補完**
     （元の fallback）。タイトル `FFXITool5 %s [%d] %s %s` を設定
- **失敗時**: `FFXITool5 [%d] %s %s`（名前なし）を設定
- **現状**: `main` 4CC 修正済み。タイトルはオリジナルと一致。
  テクスチャ登録・キャッシュ寿命は未検証

### F-07 テクスチャキャッシュ登録・生成

- **RegisterTextureChunk(payload)** (payload = chunk+0x10):
  - payload+1 から 16 バイトの ID を `g_texCache[g_texCount].id` にコピー
  - `CreatTex(payload + 0x11)` を呼び、結果をキャッシュに保存
  - 失敗時は登録しない
  - 元は件数上限なし。再構築版は `MAX_TEXTURES=4096` チェックを追加
- **CreatTex(dat)**:
  - `xx = *(UINT*)(dat+4)`（幅）、`yy = *(UINT*)(dat+8)`（高さ）
  - `*(DWORD*)(dat+0x28)` のタグで分岐:
    - `'DXT3'`: `D3DFMT_DXT3`、`(w/4)*(h/4)*16` バイトを `dat+0x28+12` からコピー
    - `'DXT1'`: `D3DFMT_DXT1`、`(w/4)*(h/4)*8` バイトを `dat+0x28+12` からコピー
    - その他: `D3DFMT_A8R8G8B8` で作成し、パレット `dat+0x28`（DWORD[256]）と
      インデックス `dat+0x28+0x400` から変換。**行を上下反転**して書き込む
      `pp[(yy-jy-1)*xx+jx] = pal[idx[jy*xx+jx]]`
  - **Levels**: 元 D3D8 は `0`（全ミップレベル生成）、再構築版 D3D9 は `1`
    （トップレベルのみ）。差分として明記（ミップフィルタ使用時に影響）
  - Pool は `D3DPOOL_MANAGED`
- **現状**: 実装済み。ただし計測ログではエレメントの `tex` が NULL のケースがあり、
  kind 割り当て修正後のキャッシュ ID 照合結果の検証が必要

### F-08 main チャンク解析

- **FindMainChunk**:
  - ルートチャンク（type 1、next>0、next*16 <= size）を検証
  - チャンク列を走査し、`type & 0x7f == 7` かつ `id == 0x6E69616D` を探索
  - 見つかれば `effect->file = file` を保存し `SetupMainChunk`
- **SetupMainChunk**:
  - `mainChunk = chunk`
  - `table04 = chunk + *(DWORD*)(chunk+0x20)`（保存されるが以降未使用）
  - `timeline = chunk + *(DWORD*)(chunk+0x24)`
  - `table0c = chunk + *(DWORD*)(chunk+0x28)`（保存されるが以降未使用）
  - `mainValue = *(int*)(chunk+0x2c)`
  - `eventTime=0, frame=0, groupCount=0, subCount=0, soundCount=0`
- **現状**: 実装済み。4CC 修正後、2848 で `main` 検出を確認

### F-09 エフェクトグループ解析

- **CreateEffectGroup(effect, duration, id)**:
  - `EffectGroup` (0x2430 相当) を生成し `effect->groups[]` に追加
    （元は主要フィールドのみ初期化: `chunk` / `particleCount` / `duration` /
    `particleLife` / `element` / `spawnCounter`。table 類のゼロクリアは
    `ParseEffectGroupChunk` 側で実施）
  - `duration` を設定し `LoadEffectGroup` 実行
- **LoadEffectGroup(group, file, id)**:
  - ファイル先頭チャンク検証: `pdat != 0`、`type & 0x7f == 1`、`next != 0`、`next*16 <= dwSize`
  - `FindChunk(id, 5)` で type 5 チャンク取得
  - `group->file = file`、`ParseEffectGroupChunk(group, chunk)`
- **ParseEffectGroupChunk(group, chunk)**:
  - 4 つのサブテーブルポインタを設定:
    - `list1 = chunk + *(DWORD*)(chunk+0x80)`
    - `list2 = chunk + *(DWORD*)(chunk+0x84)`
    - `list3 = chunk + *(DWORD*)(chunk+0x88)`
    - `list4 = chunk + *(DWORD*)(chunk+0x8c)`
  - 各リストを `type`（byte0）, `size = (byte1 & 0x1f) * 4` で走査し、
    `table1[256]`〜`table4[256]` に記録
  - 元はテーブル使用フラグ配列 `0x43f3d0 / 0x43f7d0 / 0x43fbd0 / 0x43ffd0`
    （256 エントリ）も更新するが write-only で挙動には未使用
  - **`list2` の `type == 1` レコードのクラス割り当て（原始資料で確定）**:
    | `rec[0x21]` | `FindChunk` の型 | 参照チャンク | 生成クラス | vtable | ctor | サイズ | Setup / Draw |
    |---|---|---|---|---|---|---|---|
    | `0x0B` | `0x1F` | type 0x1F | **EffectElementA** | `0x430204` | `0x403C40` | `0x4C` | `0x403C80` / `0x403E20` |
    | `0x0E` | `0x21` | type 0x21 | **EffectElementB** | `0x4301DC` | `0x402F60` | `0x50` | `0x402FA0` / `0x403030` |
    | `0x1D` | `0x25` | type 0x25 | **EffectElementC** | `0x4301EC` | インライン（`0x4043A5` 付近） | `0x48` | `0x403580` / `0x403650` |
    - 参照 ID は `*(DWORD*)(rec+0x0c)`、`FindChunk(id, type)` で取得
    - `group->particleLife = *(USHORT*)(rec+0x22)`
    - 見つからない場合はデバッグログへ追記
    - **現行再構築ソースは `0x0B → EffectElementC`、`0x1D → EffectElementA` と逆転しており要修正**
      （描画されない直接原因候補）
  - `list2` の `type` 0x21〜0x2F, 0x33〜0x36, 0x39:
    - `*(DWORD*)(rec+8)` の ID で type 0x19 チャンクを探索し、
      `table5[type] = chunk + 0x10`（キーフレームデータ）
  - 未知 type は `g_debugLog` に `%4.4s:[n] type%02X Unknown. Doesnt work` を追記
- **現状**: 実装済み。計測ログで複数グループ生成を確認。
  **kind 割り当ての逆転が描画不一致の主因候補**

### F-10 エレメント生成・設定

3 種類のエレメントクラス。

#### EffectElementA（vtable 0x430204、kind 0x0B、type 0x1F、サイズ 0x4C、ctor 0x403C40）
- **メンバ（元オフセット）**:
  - 共通: +0x00 vptr, +0x08 color, +0x0c uvU, +0x10 uvV
  - +0x14 `m_pVB`（IDirect3DVertexBuffer9*）、+0x18〜+0x24 `m_textures[4]`（元の実体は 4 枠）、
    +0x28 `m_field28`、+0x2c `m_vertexCount`、+0x30 `m_numTex`、
    +0x34 `m_numGroups`、+0x38 `m_counts[4]`、+0x48 `m_vertices`（チャンク内ポインタ）
  - 元の実体は +0x18〜+0x24 の 4 枠。`m_numTex > 4` のとき Setup は +0x28 以降を
    上書きする（元の無検査バグ）。再構築版の `m_textures[8]` は再構築クラス独自の
    レイアウト（8 枠上限）
- **Setup (0x403C80)**:
  - `m_field28 = *(DWORD*)(chunk+0x10)`
  - `m_numTex = (signed char)*(chunk+0x14)`、`m_numGroups = (signed char)*(chunk+0x15)`
  - `m_vertexCount = *(short*)(chunk+0x16) * 3`
  - カウント配列 `m_counts[4]`: `chunk+0x16` から short を読む
  - カウント合計 ×3 が `m_vertexCount` と不一致なら
    `%4.4s: data missmatch. l=%d tnum=%d colnum=%d numVer=%d \r\n` をログへ追記
  - テクスチャ ID: `chunk+0x1e` から 16 バイト × `m_numTex` 本をキャッシュ照合
    - 元は `m_numTex` 本ぶん無制限に書き込み。再構築版は 8 本上限（差分）
  - 頂点配列: `chunk+0x1e+m_numTex*0x10`
  - `CreateVertexBuffer(m_vertexCount*0x24, FVF=0x152)` にコピー（Lock/Unlock）
- **Draw (0x403E20)**:
  - `SetFVF(0x152)`
  - 一時バッファ `m_vertexCount+0x32` 頂点を確保
  - 色が既定値 `0x80808080` 以外なら全頂点に色乗算・UV オフセット
  - テクスチャグループ: `SetTexture(0, m_textures[i])` →
    `DrawPrimitiveUP(TRIANGLELIST, m_counts[i], temp+v*3, 0x24)`、
    `v += 1 + m_counts[i]`（**1 頂点分のギャップを空けて次へ**）
  - 全テクスチャ描画後 `m_numGroups != 0` なら `SetTexture(0, NULL)` し、
    残りグループ `m_counts[drawnGroups+k]` を同様に描画
  - 元のバッファは `D3DFVF_TEXVERTEX` 36 バイト、`m_vertices` はチャンク内
    非所有ポインタ。Setup で作った VB は描画で未使用

#### EffectElementB（vtable 0x4301DC、kind 0x0E、type 0x21、サイズ 0x50、ctor 0x402F60）
- **メンバ**: +0x18 `m_pTex`、+0x28 `w28`、+0x2a `numLod`、+0x2c `w2c`、+0x2e `w2e`、+0x4c `m_chunk`
- **Setup (0x402FA0)**:
  - `chunk`, `w28 = WORD(chunk+0x10)`, `numLod = WORD(chunk+0x12)`,
    `w2c = WORD(chunk+0x14)`, `w2e = WORD(chunk+0x16)`
  - テクスチャ ID: `chunk+0x18` の 16 バイト
- **Draw (0x403030)**:
  - `SetTexture(0, tex)`, `SetFVF(0x142)`
  - `block = chunk + 0x28`、`numLod > 0` のとき:
    - `while ((float)sel / (float)numLod < t)`:
      `c = *(short*)(block+2)`、`sel++`、`block += 4 + c*0x90`、
      `if (numLod <= sel) return TRUE`（早期終了）
    - 選択ブロックの `count = *(short*)(block+2)`、頂点 `count*6`
    - **全頂点 `count*6` に無条件で** `color = MulColorARGB(color, m_color)`、
      `u += m_uvU`、`v += m_uvV`
    - `DrawPrimitiveUP(TRIANGLELIST, count*2, raw, 0x18)`
  - `chunk==0` なら FALSE、`numLod<=0` なら何も描画せず TRUE を返す

#### EffectElementC（vtable 0x4301EC、kind 0x1D、type 0x25、サイズ 0x48、インライン ctor）
- **メンバ**: +0x14 `m_pTex`、+0x24 `m_chunk`、+0x28 `w28`、+0x2a `w2a`、
  +0x2c `w2c`、+0x2e `w2e`、+0x30 `m_colors`、+0x34 `m_indices`、
  +0x38 `m_uvs`、+0x3c `m_triCount`、+0x40 `m_posA`、+0x44 `m_posB`
  - 再構築側は `m_chunkSize` を追加したが現状未使用（実際のガードは
    `g_effectFile` の `pdat〜pdat+dwSize` を使用）
- **Setup (0x403580)**:
  - `w28 = WORD(chunk+0x10)`, `w2a = WORD(chunk+0x12)`,
    `w2c = WORD(chunk+0x14)`, `w2e = WORD(chunk+0x16)`
  - `m_indices = chunk + 0x10 + (short)*(DWORD*)(chunk+0x18)`
  - `m_triCount = *(WORD*)(chunk+0x1a)`
  - `m_colors = chunk + 0x10 + (short)*(DWORD*)(chunk+0x1c)`
  - `m_uvs = chunk + 0x10 + *(short*)(chunk+0x1e)`
  - テクスチャ ID: `chunk+0x20` の 16 バイト（キャッシュ照合）
  - `m_posA = chunk+0x30`
  - `m_posB = chunk + (m_w2c+3)*16`
- **Draw (0x403650)**:
  - `SetTexture(0, tex)`, `SetFVF(0x142)`
  - `m_triCount*3` 頂点:
    - `idx = m_indices[i]`
    - `pos = lerp(m_posA[idx*3], m_posB[idx*3], t)`
    - `uv = m_uvs[i*2] + m_uvU/V`
    - `color = MulColorARGB(m_colors[i], m_color)`
  - `DrawPrimitiveUP(TRIANGLELIST, m_triCount, buf, 0x18)`
  - 再構築版の追加ガード: `g_effectFile` 全体（pdat〜pdat+dwSize）を範囲として
    範囲外のインデックス/ポインタをスキップし、その頂点はゼロのまま残す
    （`m_triCount` 全三角形は描画される）
- **現状**: 現行ソースでは kind 0x0B の type 0x1F チャンクが誤ってこのクラスに
  渡されていたため、`tri=0` / `tex=NULL` が多発。kind 割り当て修正が必要

### F-11 タイムライン処理（UpdateEffectFrame）

- **入力**: `Effect` の `timeline` ポインタ、`eventTime`, `frame`
- **処理**:
  - `if (*timeline != 0)`（ループではない）:
    - `delta = *(short*)(rec+4)`, `arg = *(short*)(rec+6)`
    - `eventTime <= frame` の間:
      - byte0: 2=グループ生成、3=サブエフェクト生成、0x0A/0x0B/0x4A/0x53/0x60=サウンド生成（0x0A/0x4A/0x53/0x60 は新しいデータ形式で同じレコード構造）
      - byte1: **符号付き char** をそのまま ×4（`(signed char)rec[1] * 4`）。
        サブチャンクリストの `(byte1 & 0x1f)*4` とは別物
      - short +4: 時間加算値、short +6: 引数（duration / maxTime）、dword +8: ID / 4CC
      - レコードごとに `eventTime += delta`、`timeline` を進める
    - `frame++`
  - 各グループを `UpdateParticleSystem`
  - サブエフェクトを再帰 `UpdateEffectFrame`
  - サウンドは `chunk != 0 && curTime < maxTime` なら `curTime++`
- **呼び出し頻度**: メインループで **1 描画につき 2 回**呼ばれる（F-19）
- **実装差**: 再構築版は `(unsigned char)rec[1] * 4`（0x80 以上で差）
- **現状**: 計測ログで `tgt0` サブエフェクト生成、グループ生成を確認

### F-12 パーティクル生成・更新（UpdateParticleSystem / UpdateParticle）

- **早期終了**: `!chunk || !list2 || *list2 == 0` なら FALSE
- **生成条件**:
  - `curFrame < duration`
  - `curFrame % (*(WORD*)(chunk+0x76)+1) == 0`
  - `*(BYTE*)(chunk+0x78)+1` 個を生成
  - 生成後 `curFrame++`（生成有無に関わらず `curFrame < duration` のブロック内で加算）
- **初期化パラメータ**: `table2[type]` のレコードから
  - 位置（type 1 の +0x14/+0x18/+0x1C）
  - 位置速度（type 2/3）、回転速度（0x0B/0x0C）、スケール速度（0x12/0x13）
  - 回転初期値（0x09/0x0A）、スケール初期値（0x0F/0x10/0x11、既定 1.0）
  - 基本速度 type 8（固定） / type 0x41（ランダム加算）。type 7 が無い場合は
    基準位置からの方向を正規化して速度を加算
  - type 6: `rec+4`（乱数半径）・`rec+8`（基準半径）を読み、
    `r = rec[8] + rand()*RAND_SCALE*rec[4]` を作り、`(r, 0, 0)` を
    `D3DXMatrixRotationYawPitchRoll`（乱数 3 角）で回転して `D3DXVec3TransformCoord`、
    結果を位置に加算。**乱数消費は 4 回**（r 用 1 回 + 角 3 回）
  - type 7: `rec+0xc / +0x10 / +0x14`（各軸スケール）を読み、
    `(1,0,0)` を乱数回転 → 成分ごとに乗算
    `(dir.x*rec+0xc, dir.y*rec+0x10, dir.z*rec+0x14)` → `D3DXVec3Normalize` →
    `pos += dir*(particleLife+1)*speed`、`dpos -= dir*speed`。
    Ghidra decompile の `local_100 * local_dc` はスタック変数の誤表示であり、
    基準位置 Y を掛ける処理は存在しない
  - type 0x1F（螺旋）: `rec+4` / `+8` / `+0xc` / `+0x10` / `+0x14` / `+0x20` / `+0x24` / `+0x2c` を読む。
    **元は `rec+0x10` の項に 0.0f（0x4301fc）を乗算しており、Y には加算されない**。
    再構築版は `f14` をそのまま加算しており不一致
  - UV 速度（table3 0x27/0x28）
  - 乱数は `rand() * 3.0518509e-5f`（0x4301C0）。`srand` は呼ばれず、
    デフォルトシードからの**呼び出し順に依存**
- **更新 (UpdateParticle)**:
  - `age < particleLife` の間:
    - `table3[2]` があれば位置 += 速度
    - `table3[5]` があれば回転 += 回転速度
    - `table3[8]` があればスケール += スケール速度
    - `table3[0x27]/[0x28]` があれば UV += UV 速度
    - `age++`
  - 寿命切れは削除。元は `_memmove(..., (count - i)*4)` で 1 要素多くコピー
    （再構築版は `count-i-1`）
- **現状**: 計測ログでパーティクル生成・更新を確認。type 6/7/0x1F は未修正

### F-13 エフェクト描画

- **メインループ**: F-19 参照（`UpdateEffectFrame` ×2 → `RenderFrame`）。
- **RenderFrame** (0x405AB0):
  - `!g_bD3DReady` なら早期 return
  - `GetClientRect(g_hwndMain, &rc)` 後、`rc.top += (rc.bottom-rc.top)/3`
    （**エフェクトなしメッセージ用**の矩形）
  - エフェクトなし: Clear(0xff000000) → BeginScene → EndScene →
    フォント `DrawTextA(msg, -1, &rc, DT_CENTER(1), 0xFFFFFFFF)` → Present
  - エフェクトあり:
    - カメラ: eye=(0, 0.05, -5), at=(0,0,0), up=(0,-1,0)
    - `D3DXMatrixLookAtLH` → View
    - `D3DXMatrixPerspectiveFovLH(fov=0.7853981, aspect=1.3333334, near=1, far=20)` → Projection
    - World = Identity（元は `D3DXMatrixRotationYawPitchRoll(&w,0,0,0)` で結果は単位行列）
    - `LightEnable(0,FALSE)`、SetRenderState 群:
      - `D3DRS_LIGHTING(0x89)=0`
      - `D3DRS_SRCBLEND(0x13)=5`（SRCALPHA）
      - `D3DRS_DESTBLEND(0x14)=6`（INVSRCALPHA）
      - `D3DRS_CULLMODE(0x16)=1`（NONE）
      - `D3DRS_ZENABLE(7)=0`
      - `D3DRS_SHADEMODE(9)=3`（元 D3D8 の PHONG。D3D9 では GOURAUD/無効化を検討）
      - `0x28(=40)=1`（元 D3D8 の EDGEANTIALIAS。D3D9 では無効値・削除方針）
    - Clear(0xff2a172d) → BeginScene → DrawEffectFrame → EndScene
    - HUD デバッグログ: **固定矩形 `{left=0, top=0, right=320, bottom=480}`、
      Format `0`（左寄せ）、色 `0xFFFFFF00`**。
      元 D3DX8 はフォント `Begin`(vtable+0x14)/`DrawText`(+0x18)/`End`(+0x20) を
      EndScene の後に呼ぶ。再構築版 D3DX9 は `DrawTextA` を BeginScene 内で呼ぶ
    - Present
- **DrawEffectFrame** (0x4058F0):
  - groups: `DrawEffectGroup`
  - subEffects: 再帰
  - sounds: `chunk != 0 && started == 0 && wave != NULL` なら `wave->Play()`、`started=1`
- **DrawEffectGroup** (0x405610):
  - 描画ステート設定:
    - `D3DRS_BLENDOP(0xab)=1(ADD)`
    - `D3DRS_ALPHABLENDENABLE(0x1b)=1`
    - `D3DRS_SRCBLEND(0x13)=5(SRCALPHA)`
    - `D3DRS_DESTBLEND(0x14)=2(ONE)`
    - ステージ 0:
      - `D3DTSS_COLOROP(1)=6(MODULATE4X)`
      - `D3DTSS_COLORARG1(2)=2(TEXTURE)`、`D3DTSS_COLORARG2(3)=0(D3D8 の DIFFUSE)`
      - `D3DTSS_ALPHAOP(4)=6(MODULATE4X)`
      - `D3DTSS_ALPHAARG1(5)=2(TEXTURE)`、`D3DTSS_ALPHAARG2(6)=0(D3D8 の DIFFUSE)`
      - `0x10=2` / `0x11=2`（D3D8 の `MAGFILTER`/`MINFILTER`=LINEAR。
        **D3D9 では `SetSamplerState(D3DSAMP_MAGFILTER/MINFILTER, D3DTEXF_LINEAR)` に移行必要**）
    - `D3DTA_DIFFUSE=0x00000000` / `D3DTA_CURRENT=0x00000001` は D3D8・D3D9 で共通。
      元バイナリの 0 はそのまま D3DTA_DIFFUSE であり値変換は不要
  - パーティクルごとに `BLENDOP=ADD`, `SRCBLEND=SRCALPHA`, `DESTBLEND=ONE`,
    `ZWRITEENABLE=0`, `ZENABLE=0` を設定して `DrawParticleSprite`
- **DrawParticleSprite** (0x4050B0):
  - `age < particleLife` の間:
    - `t = age / (particleLife+1)`
    - `table2[0x1E]+4` のマスク:
      - bit1 (`mask & 2`): `BLENDOP` = REVSUBTRACT(3) / それ以外 ADD(1)
      - bit2 (`mask & 4`): `DESTBLEND` = INVSRCALPHA(6) / それ以外 ONE(2)
    - 位置（0x21〜0x23）、回転（0x24〜0x26）、スケール（0x27〜0x29）、
      色（0x2A〜0x2D）、UV（0x2E〜0x2F）を `table5` のキーフレームから補間
    - 色キーフレームのチャネル対応:
      - 0x2A=Blue (`SetBlue` 0x402E90), 0x2B=Green (`SetGreen` 0x402EC0),
        0x2C=Red (`SetRed` 0x402EF0), 0x2D=Alpha (`SetAlpha` 0x402E60)
    - `table2[0x16]+4` の ARGB: `SwapRedBlue`（RGB のみ入れ替え、アルファは旧値保持）→
      `SetAlpha((c>>24)/255.0f)`
    - `SetBlue/SetGreen/SetRed/SetAlpha` は正規化 float（0..1）を受け取り、
      `f * 255.0f` してから int 切り捨て（`__ftol2` 相当）で該当バイトを置換する
      （元 0x402E90/0x402EC0/0x402EF0/0x402E60、定数 0x4301c8=255.0f）
    - UV: 初期値は `p->uv[0..1]`、キーフレームがあれば上書き
    - ワールド行列（テンプレートは `Translation(0,0,0)` から）:
      `Scale(sx,sy,sz) * RotY(rot[1]) * RotX(rot[0]) * RotZ(rot[2]) * Translation(pos)`
      （元 asm 0x40543F〜0x405552、D3DX8 関数実体で確認）
    - `SetTransform(D3DTS_WORLD, &matWorld)` → `element->Draw(t)`
  - 補間関数 `InterpKeyframe` (0x403940): `(time, value)` float ペア列を走査、
    `t` を [0,1] にクランプ、`t == *p` で打ち切り、`*p <= t <= p[2]` で
    `(t-p[0])*(p[3]-p[1])/(p[2]-p[0])+p[1]`、終端は time==1.0f、返り値は直前値
- **現状**: 背景・HUD は描画されるが、**エフェクト本体（2848 の緑色シェル）が
  描画されない**。kind 割り当て逆転が直接原因候補。再構築版はワールド行列を
  `RotX→RotY` の誤順で実装しており不一致（要修正）。HUD は矩形/Format が不一致
  （色 `0xFFFFFF00` は一致）

### F-14 エレメント描画
F-10 の各 `Draw` を参照。
- 現状の描画未達の最大因は **ParseEffectGroupChunk の kind 割り当て逆転**
  （0x0B→A, 0x1D→C が正）。現行ソースでは type 0x1F チャンクが ElementC 用
  Setup/Draw に渡され、`tri=0` / `tex=NULL` になっている。
- 現行ソースの範囲ガードは `EffectElementC::Draw` のみ、`g_effectFile` 全体を
  範囲とし、無効頂点はゼロのまま全三角形描画。他の配列にはガードなし。

### F-15 サウンド再生

#### (a) SE 要素生成・検索・ロード
- **SpawnSoundElement** (0x403BE0):
  - 0x20 バイト（`SoundElement`）確保、`[2]` (+0x08) = maxTime（タイムライン short+6）
  - `effect+0x824` 配列に追加（count +0xC24、上限チェックなし）
  - `ParseSoundElement(s, effect->file, id)` 呼び出し
- **ParseSoundElement** (0x403800):
  - ルート検証: `pdat != 0`, `size != 0`, `next != 0`, `next*16 <= size`,
    `(flags & 0x7f) == 1`（**再構築版は `next*16 <= size` の検証が欠落**）
  - `FindChunk(id, 0x3D)`。見つからなければ `chunk=0` のまま列に残る
- **InitSoundElement** (0x403790):
  - `chunk`, `curTime=0`、`soundNo = *(DWORD*)(chunk+0x18)`
  - `LoadSe(no, fname)` 成功時のみ `ImgLoad(fname)` し、結果を `wave` (+0x18) に格納
  - `started` (+0x1c) = 0
- **再生タイミング**: `DrawEffectFrame` の初回描画時に `started==0 && wave!=NULL`
  なら `Play()` し `started=1`。`UpdateEffectFrame` の `curTime/maxTime` は
  カウントのみで再生/停止判定には未使用（元実装も同様）

#### (b) .spw ヘッダ解析（WaveBuffer::Init 0x402410）
- `BGMStream`:
  - raw=+0x0C, size=+0x10, no=+0x14, sample=+0x18, loop=+0x1C,
    nazoLow=+0x20, nazoHigh=+0x24, sps=+0x28, nani1=+0x2C, nani2=+0x2D,
    channel=+0x2E, bps=+0x2F
- `SeWave`:
  - size=+0x08, raw=+0x0C, no=+0x10, sample=+0x14, loop=+0x18,
    nazoLow=+0x1C, nazoHigh=+0x20, sps=+0x24, nani1=0x7F,
    channel=+0x2A, nani2=+0x2B, bps=+0x2C
- `wavefmt`: wFormatTag=PCM, nChannels=channel, wBitsPerSample=16,
  nSamplesPerSec=`(nazoLow+nazoHigh) & 0x7fffffff`, nBlockAlign=channel*16/8,
  nAvgBytesPerSec=nSamplesPerSec*nBlockAlign
- 元はヘッダの `+0x2C` 等を**符号付き char** として int 化（再構築版は unsigned char）。
  元は `g_pDSD==NULL`・`QueryInterface` 失敗・`CreateSoundBuffer` 失敗のチェックなし
  （再構築版はガード追加）
- `InitPlayback()` 仮想呼び出し:
  - ADPCM (0x4026A0): `buffersize = nBlockAlign << 15`, `sampleperwrite = 0x400`
  - PCM (0x4027E0): `buffersize = nBlockAlign << 16`, `sampleperwrite = 0x8000`
- `CreateSoundBuffer`（`DSBCAPS_GETCURRENTPOSITION2 | LOCSOFTWARE | CTRLPAN |
  STICKYFOCUS | CTRLPOSITIONNOTIFY`）
- `CreateEvent("DSNEvent%x")`、`IDirectSoundNotify` 取得、
  位置 0 と `buffersize/2` に `SetNotificationPositions(2, ...)`
- `FirstFill()`、`ResetEvent`、スレッド作成

#### (c) バッファ・通知・スレッド
- **WaveBufferADPCM** (vtable 0x430128, 0x178 バイト):
  - `FirstFill` (0x4026C0): `ReadData` → `Lock(0, buffersize/2)` →
    各サンプル `decodeADPCM` またはゼロ埋め → `Unlock`
  - `ReadData` (0x401CE0): 0x30 + next*channels*9 から最大
    `sampleperwrite*channels*9` バイト読み込み、loop 対応
  - `ThreadProc` (0x401FB0): 通知待ち→ResetEvent→ReadData→Lock(前半/後半交互)→
    デコード→Unlock→idle 管理（`idle==2` で `Stop`、`5 < idle` で終了）→通知待ちループ
  - `SaveWaveData` (0x4029C0): vtable スロット 5、現コードから未参照
- **WaveBufferPCM** (vtable 0x430140, 0x168 バイト):
  - `FirstFill` (0x402800): `ReadData` → `Lock(0, buffersize/2)` →
    コピー＋ゼロ埋め → `Unlock`
  - `ReadData` (0x401E50): 0x30 + next*nBlockAlign から読み込み、loop 対応
  - `ThreadProc` (0x402180): PCM 版
  - `SaveWaveData` (0x402AF0): vtable スロット 5、未参照
- **decodeADPCM** (0x401A10):
  - Filter0 `{0x0000, 0x00F0, 0x01CC, 0x0188, 0x01E8}`
  - Filter1 `{0x0000, 0x0000, -0x00D0, -0x00DC, -0x00F0}`
  - 8 ブロック/フレーム、チャンネル別状態 `m_preR/m_prepreR/m_preL/m_prepreL`
  - 状態リセットは独立関数ではなく、`FirstFill_ADPCM` (0x4026C0) と
    `SaveWaveData_ADPCM` (0x4029C0) 内にインライン展開（`+0x168..+0x174` を 0 クリア）。
    なお `0x402CE0` は WaveBuffer の deleting destructor（vtable[0]）であり
    `decodeADPCMReset` ではない
  - クランプ `> 0x7fff → 0x7fff`, `< -0x8000 → -0x8000`
- **LoadSe** (0x4028F0):
  - `for i=5..0`: i==0 は `sound\win\se\seNNN\seNNNNNN.spw`、
    それ以外は `sound%d\win\se\seNNN\seNNNNNN.spw`
  - `CreateFileA(fname, 0, SHARE_READ|SHARE_WRITE, OPEN_EXISTING)` で存在確認
- **ImgLoad** (0x402BC0):
  - 0x30 バイト読込、`raw = header[0x0c]` で ADPCM(0) / PCM(1) を生成し `Init`
  - サイズ < 0x31、raw が 0/1 以外は NULL

#### (d) 破棄
- **CrearImg** (0x401920): `Stop` → abort=1 → `SetEvent`/`WaitForSingleObject(5000)` →
  abort=0 → Event CloseHandle → `TerminateThread` + CloseHandle → Notify/Buffer Release
- **Play** (0x4019F0): `IDirectSoundBuffer::Play(0, 0, DSBPLAY_LOOPING)`。
  Ghidra 名 `StopSound` は誤命名
- **InitSoundDS / CleanUpDS** (0x4014A0 / 0x401540):
  `DirectSoundCreate8(NULL,&g_pDSD,NULL)` → `SetCooperativeLevel(DSSCL_NORMAL)` →
  primary buffer 作成 / 逆順 Release

### F-16 終了・解放

- **FreeGroupData** (0x403A00): パーティクル解放、`element->ReleaseChild()` + `delete element`
- **FreeEffect** (0x405990): groups（FreeGroupData → delete）、
  subEffects（再帰）、sounds（`wave->CrearImg()` + delete）
  - 元実装はグループごとに `FreeMainChunkData` を 2 回呼ぶ等の細部がある
- **元 WinMain の終了処理**: テクスチャキャッシュ全 Release → font Release →
  `DeleteObject(hFont)` → `CleanUpD3D` → `CleanUpDS` のみ。
  **`FreeEffect(g_pEffect)` と `delete g_pEffect` は元に存在しない**（OS 任せ）
- **再構築版**: 音声スレッド停止のため終了時に `FreeEffect(g_pEffect)` + delete を追加
  （意図的差分として明記）
- **CleanUpD3D** (0x4018D0): device → D3D9 の順に Release
- **CleanUpDS** (0x401540): primary buffer → DirectSound8 の順に Release
- **現状**: 実装済み、終了時の解放検証は未実施

### F-17 HUD 表示・effect.txt

- **effect.txt 読み込み**:
  - 行頭 `/` はコメントとしてスキップ
  - 行頭 `*` の行で `strncmp(line+1, "EFFECT INFO", 0xB) == 0`（大文字小文字区別）を検出
  - その後 `番号,名前` 行を `atol` とカンマ位置から解析
  - CR/LF を除去し、名前を最大 63 文字で切り詰め
  - 元: 基底 0x45641C、stride 0x48、上限 `0x48000` バイト = **4096 件**、
    最初の `no == 0` スロットに格納
  - 再構築版: `g_effectNames[1024]`、`_strnicmp`（大文字小文字無視）、
    カンマ必須（元はカンマなし行も空名で登録され得る）。差分として明記
- **HUD テキスト**:
  - エフェクトあり: `g_debugLog` を固定矩形 `{0,0,320,480}`、Format `0`（左寄せ）、
    色 `0xFFFFFF00` で描画（元は D3DX8 フォント `Begin/End`、EndScene 後。
    再構築版は D3DX9 `DrawTextA` を BeginScene 内）
  - エフェクトなし: `この番号のエフェクトはありません。` を
    `GetClientRect` 矩形の `top += height/3`、Format `1 (DT_CENTER)`、白で描画
- **現状**: スクリーンショットで HUD 表示を確認。**現行実装のデバッグログ描画は
  1/3 矩形 + `DT_CENTER` になっており元と不一致（要修正）**

### F-18 デバッグログ

- `LogAppend` は**再構築版のヘルパー**。元は各所で
  `lstrlenA(g_debugLog) + _sprintf` を直接呼び、4096 バイト超の上限チェックなし。
  再構築版は範囲チェック付き
- `DebugPrintf` (0x402D70) は `wvsprintfA` + `OutputDebugStringA`（末尾改行補完）。
  元と一致
- 解析中の未知 type・エレメント未発見などを記録
- **現状**: 実装済み。切り分け用の一時的な `DBG()` 出力（`dbg_render.txt` への
  絶対パス書き込み）が現在ソースに残っており、承認後に除去する

### F-19 メインループ・フレーム進行

- `WinMain` (0x406350) の `LoadEffect()` 後:
  ```
  dwTime = timeGetTime();
  while (TRUE) {
      while (!PeekMessageA(&msg, NULL, 0, 0, 0)) {
          now = timeGetTime();
          if (now < dwTime) {
              Sleep(2);
          } else {
              if (g_pEffect) {
                  UpdateEffectFrame(g_pEffect);
                  UpdateEffectFrame(g_pEffect);   // 1 描画につき 2 回
              }
              RenderFrame();
              dwTime += 0x21;                     // 33ms ≒ 30fps
              Sleep(1);
          }
      }
      if (!GetMessageA(&msg, NULL, 0, 0)) break;
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
  }
  ```
- `WM_QUIT` でループ離脱。
- **現状**: 実装済み。起動・タイトル確認済み。この 33ms×Update 2 回の仕様が
  タイムライン・パーティクルの進行速度を決める

---

## 3. エラー処理・境界条件

| 条件 | 動作 | 状態 |
|---|---|---|
| FFXI フォルダ未検出 | メッセージボックス後、カレントディレクトリ使用 | 実装済み |
| VTABLE/FTABLE 未存在・範囲外 | 探索失敗として 0 を返す | 実装済み |
| DAT ルートチャンク不正 | `LoadEffect` 失敗扱い | 実装済み |
| main チャンク未検出 | 効果なし扱い（メッセージ表示） | 実装済み |
| 画像チャンクのテクスチャ生成失敗 | キャッシュ未登録、要素のテクスチャは NULL | 実装済み |
| 未知のサブチャンク type | `g_debugLog` に追記して継続 | 実装済み |
| エレメント参照チャンク未検出 | デバッグログ追記、エレメントなし | 実装済み |
| `EffectElementC::Draw` の範囲外インデックス/ポインタ | **再構築版のみ**: `g_effectFile` 全体（pdat〜pdat+dwSize）に対する範囲ガードで該当頂点をスキップ（ゼロのまま全三角形は描画）。元は無検査でアクセス違反 | 実装済み・要方針承認 |
| パーティクル配列/グループ等の上限超過 | 元は全て無検査。再構築版もパーティクル 1024・groups/subeffects/sounds 256 は未検査。テクスチャキャッシュ 4096・ElementA テクスチャ 8 本は再構築版で上限あり | 要方針 |
| D3D 初期化失敗 | メッセージボックス、rendering 停止 | 実装済み |
| DS 初期化失敗 | メッセージボックス、サウンド無効 | 実装済み |
| Spw ファイル未存在 | `LoadSe` 失敗、サウンドエレメントは wave=NULL | 実装済み |
| `ParseSoundElement` ルート検証 | 元は `next*16 <= size` も検証。再構築版は欠落 | 要修正 |

---

## 4. 未検証・要確認項目

1. **kind 割り当て**: `0x0B → EffectElementA`、`0x1D → EffectElementC`（実装のみ現状逆。本設計書の割り当てが正）— 描画未達の主因候補
2. **メインループ**: 33ms・UpdateEffectFrame ×2 の一致
3. **HUD**: デバッグログの固定矩形 {0,0,320,480}・Format 0・色、メッセージの 1/3 矩形・DT_CENTER、元の EndScene 後フォント描画との差
4. **エフェクト名表**: 元 4096 件に統一（Task 5 で 4096 件化）、大文字小文字区別の `strncmp` に統一（解消済み）
5. **D3D8→D3D9 差分**: Levels 0→1、`D3DRS` 40（EDGEANTIALIAS）、`D3DSHADEMODE` PHONG、sampler state 移行、フォント生成、メッセージ文字列、`hDeviceWindow`（`D3DTA_DIFFUSE=0` は共通で差分なし）
6. **終了時 FreeEffect**: 再構築側追加の明記
7. **符号付き char**: タイムラインレコード長、spw ヘッダ
8. **乱数消費順**: `rand()` と srand なし、type 6/7 の消費回数
9. **境界ガードの適用範囲**: `EffectElementC::Draw` のみ / `g_effectFile` 全体 / ゼロ頂点描画
10. **ワールド行列順**: 元は `Translation(0,0,0) → Scale → RotY → RotX → RotZ → Translation(pos)` で確定済み（再構築実装の `RotX→RotY` 修正待ち）
11. **パーティクル type 6/7/0x1F**: 元の式は逆アセンブリで確定済み（再構築実装の修正待ち）
12. **テクスチャキャッシュ**: type 0x20 テクスチャ登録・ID 照合
13. **サウンド**: SE 再生・ADPCM デコード・スレッド終了
14. **キー操作**: `k`/`m`（1001 回）/`Space`/`1-0`/`Q-R`
15. **終了処理**: FreeEffect/CleanUpD3D/CleanUpDS の実行確認
