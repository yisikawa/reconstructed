# ffxitool5 (Palladium.cpp) 再構築・Direct3D 9 対応 詳細設計書

- 日付: 2026-12-22（レビュー指摘反映版）
- 状態: **Draft（再レビュー完了・ユーザー承認待ち）**
- 関連: `01-basic-design.md`, `02-functional-design.md`
- 対象ソース: `reconstructed/Palladium.cpp`

---

## 1. データ構造詳細

### 1.1 DATHEAD（チャンクヘッダ 16 バイト）

```c
struct DATHEAD {
    DWORD id;                    // +0x00 チャンク ID（4CC、リトルエンディアン）
    unsigned long type : 7;      // +0x04 bit0-6   チャンク種別
    long next : 19;              // +0x04 bit7-25  次チャンクまでの 16 バイト単位
    long is_shadow : 1;          // +0x04 bit26
    long is_extracted : 1;       // +0x04 bit27
    long ver_num : 3;            // +0x04 bit28-30
    long is_virtual : 1;         // +0x04 bit31
    BYTE padding[8];             // +0x08..0x0f（実データでは 0）
};
// チャンクデータは chunk + 0x10 から始まる
```

- 4CC は `MAKEFOURCC('m','a','i','n') = 0x6E69616D` のように
  リトルエンディアン DWORD として扱う。
- MSVC のマルチキャラクタリテラル `'main'` は `0x6D61696E` になるため使用しない。
- 走査時の `next` は `(*(DWORD*)(p+4) >> 7) & 0x7ffff`、`type` は `flags & 0x7f`。

### 1.2 D3DTEXVERTEX（36 バイト、FVF 0x152）

```c
#pragma pack(push, 1)
struct D3DTEXVERTEX {
    float x, y, z;     // +0x00 位置
    float hx, hy, hz;  // +0x0c 法線
    DWORD color;       // +0x18 ARGB
    float tu, tv;      // +0x1c UV
};
#pragma pack(pop)
#define D3DFVF_TEXVERTEX (D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_NORMAL|D3DFVF_TEX1) // 0x152
```

### 1.3 SimpleVertex（24 バイト、FVF 0x142）

```c
struct SimpleVertex {
    float x, y, z;   // +0x00
    DWORD color;     // +0x0c ARGB
    float u, v;      // +0x10
};
#define FVF_SIMPLE (D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1) // 0x142
```

### 1.4 FFXIFile（0x11c バイト相当）

| オフセット | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x000 | BYTE* | `pData` | チャンク走査カーソル |
| +0x004 | char[256] | `filename` | DAT ファイルパス |
| +0x104 | SYSTEMTIME | `filetime` | ファイル更新時刻 |
| +0x114 | BYTE* | `pdat` | ファイル全体のバッファ |
| +0x118 | DWORD | `dwSize` | ファイルサイズ |

- `LoadFile()` (0x401360): `pData`/`pdat` をクリアし、ファイルを全読み込み、
  FILETIME をローカル時刻→SYSTEMTIME に変換して保存。
  元実装は `ReadFile` の読み取りバイト数を検証しない。
- `Load(fno)` (0x401440): `GetFileNameFromID` で `filename` を生成し `LoadFile()`。
- `FindChunk(id, type)` (0x402D00): `pdat` から `DATHEAD` を走査。
  - `id` 一致、かつ `type < 0`（型ワイルドカード）または `(flags & 0x7f) == type`
  - `next = (flags >> 7) & 0x7ffff`、次チャンクは `p + next*16`
  - `next == 0` または `p >= pdat + dwSize` で終了

### 1.5 Effect（0xc2c バイト相当）

| オフセット | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x000 | BYTE* | `mainChunk` | `main` チャンク先頭 |
| +0x004 | BYTE* | `table04` | `main + *(DWORD*)(main+0x20)`（保存のみ・未使用） |
| +0x008 | BYTE* | `timeline` | `main + *(DWORD*)(main+0x24)` |
| +0x00c | BYTE* | `table0c` | `main + *(DWORD*)(main+0x28)`（保存のみ・未使用） |
| +0x010 | int | `eventTime` | タイムラインの累積時刻 |
| +0x014 | int | `mainValue` | `*(int*)(main+0x2c)`（保存のみ） |
| +0x018 | FFXIFile* | `file` | 読み込み元ファイル |
| +0x01c | EffectGroup*[256] | `groups` | グループ配列 |
| +0x41c | int | `groupCount` | グループ数 |
| +0x420 | Effect*[256] | `subEffects` | サブエフェクト配列 |
| +0x820 | int | `subCount` | サブエフェクト数 |
| +0x824 | SoundElement*[256] | `sounds` | サウンドエレメント配列 |
| +0xc24 | int | `soundCount` | サウンドエレメント数 |
| +0xc28 | int | `frame` | フレームカウンタ |

- 生成方法の差分: 元 `LoadEffect` と `SpawnSubEffect` は `operator new(0xc2c)` 後に
  先頭 DWORD のみ 0 クリア。再構築版は `new Effect` + `ZeroMemory`。挙動に影響しない想定だが
  「元と同一」ではない。

### 1.6 EffectGroup（0x2430 バイト相当）

| オフセット | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x000 | BYTE* | `chunk` | type 5 チャンク先頭 |
| +0x004 | BYTE* | `list1` | `chunk + *(DWORD*)(chunk+0x80)` |
| +0x008 | BYTE* | `list2` | `chunk + *(DWORD*)(chunk+0x84)` |
| +0x00c | BYTE* | `list3` | `chunk + *(DWORD*)(chunk+0x88)` |
| +0x010 | BYTE* | `list4` | `chunk + *(DWORD*)(chunk+0x8c)` |
| +0x014 | int | `curFrame` | 生成経過フレーム |
| +0x018 | int | `duration` | タイムライン short+6 の値 |
| +0x01c | int | `particleLife` | type-1 レコード ushort+0x22 |
| +0x020 | FFXIFile* | `file` | 読み込み元ファイル |
| +0x024 | Particle*[1024] | `particles` | パーティクル配列（+0x1024 まで） |
| +0x1024 | int | `particleCount` | パーティクル数 |
| +0x1028 | int | `spawnCounter` | 生成累計（螺旋用） |
| +0x102c | EffectElement* | `element` | 描画エレメント |
| +0x1030 | BYTE*[256] | `table1` | list1 の type→レコード |
| +0x1430 | BYTE*[256] | `table2` | list2 の type→レコード |
| +0x1830 | BYTE*[256] | `table3` | list3 の type→レコード |
| +0x1c30 | BYTE*[256] | `table4` | list4 の type→レコード |
| +0x2030 | BYTE*[256] | `table5` | type→キーフレームデータ（type 0x19 の payload） |

- 元 `ParseEffectGroupChunk` は上記のほかにグローバルな使用フラグ配列
  `0x43f3d0 / 0x43f7d0 / 0x43fbd0 / 0x43ffd0`（各 256 エントリ）を更新するが、
  書き込み専用で描画・更新には使われない。
- 添字の注意: 再構築実装では `table1..table4` は `[256]` のまま、`table5` の
  添字範囲は実装側で注意する必要がある（type 値は 0x3A 未満）。

### 1.7 Particle（0x5c = 92 バイト）

| インデックス | 型 | フィールド | 説明 |
|---|---|---|---|
| [0] | int | `age` | 年齢カウンタ |
| [1..3] | float[3] | `pos` | 位置 |
| [4..6] | float[3] | `rot` | 回転 (X,Y,Z) |
| [7..9] | float[3] | `scale` | スケール（既定 1.0） |
| [10..11] | float[2] | `uv` | UV オフセット |
| [12..14] | float[3] | `dpos` | 位置速度 |
| [15..17] | float[3] | `drot` | 回転速度 |
| [18..20] | float[3] | `dscale` | スケール速度 |
| [21..22] | float[2] | `duv` | UV 速度 |

### 1.8 SoundElement（0x20 バイト）

| オフセット | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x00 | BYTE* | `chunk` | type 0x3d チャンク |
| +0x04 | int | `curTime` | 経過時間（フレーム数） |
| +0x08 | int | `maxTime` | タイムライン short+6 |
| +0x0c | int | `field0c` | 未使用 |
| +0x10 | FFXIFile* | `file` | 読み込み元ファイル |
| +0x14 | DWORD | `soundNo` | チャンク +0x18 の SE 番号 |
| +0x18 | WaveBuffer* | `wave` | サウンドオブジェクト |
| +0x1c | int | `started` | 初回再生済みフラグ |

### 1.9 テクスチャキャッシュ（0x4413d8 相当、4096 件）

| オフセット（元） | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x00 | char[16] | `id` | 画像 ID（payload+1 から 16 バイト） |
| +0x10 | BYTE | `used` | 使用フラグ（0 固定） |
| +0x11 | IDirect3DTexture9* | `pTex` | 生成テクスチャ |

エントリサイズは元バイナリで 0x15（21）バイト。本再構築では
構造体で表現し、`g_texCount` (0x49e420) で件数管理。
元実装は件数上限チェックなし。再構築版は `MAX_TEXTURES = 4096` チェックを追加。

### 1.10 エレメントクラス（EffectElementA / B / C）

共通メンバ（先頭）：

| オフセット | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x00 | vptr | - | クラス vtable |
| +0x08 | DWORD | `m_color` | ARGB 色（既定 `0x80808080`） |
| +0x0c | float | `m_uvU` | UV オフセット U |
| +0x10 | float | `m_uvV` | UV オフセット V |

クラス対応表（逆アセンブリで確定）:

| クラス | vtable | ctor | `Setup` | `Draw` | オブジェクトサイズ | kind | 参照チャンク型 |
|---|---|---|---|---|---|---|---|
| `EffectElementA` | `0x430204` | `0x403C40` | `0x403C80` | `0x403E20` | `0x4C` | `0x0B` | `0x1F` |
| `EffectElementB` | `0x4301DC` | `0x402F60` | `0x402FA0` | `0x403030` | `0x50` | `0x0E` | `0x21` |
| `EffectElementC` | `0x4301EC` | インライン（`0x4041B0` 内） | `0x403580` | `0x403650` | `0x48` | `0x1D` | `0x25` |

- Ghidra 注釈名は A=`EffectTexClass0B_Ctor`/`BuildMeshVertexBuffer`/`DrawMeshIndexed`、
  B=`SetupElementChunk_A`/`DrawMesh_LOD`、C=`SetupElementChunk_B`/`DrawTexturedTriangles`
  となっており、**A/B/C のクラス名と Ghidra 注釈名・kind の対応に注意**。
- 再構築版は C のクラスに `m_chunkSize` を追加したが現状未使用（実際のガードは
  `g_effectFile` の `pdat〜pdat+dwSize` を使用）。元にはないフィールド。
- 本節のオフセットは**元バイナリ（MSVC ビルド）のレイアウト**。再構築クラスは別レイアウト
  （例: 再構築 `EffectElementA` の `m_field28` は +0x18）。+0x14 は共通ではなく、
  A=`m_pVB`、B=未使用（`ReleaseChild` 0x404060 が解放）、C=`m_pTex`。

#### EffectElementA メンバ

| オフセット | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x14 | IDirect3DVertexBuffer9* | `m_pVB` | Setup で作成（Draw では未使用） |
| +0x18〜+0x24 | テクスチャ[4] | `m_textures` | キャッシュ照合結果。元の実体は 4 枠で、書込ループは `m_numTex` 本ぶん上限なし（5 本以上は +0x28 以降を破壊する元の無検査バグ）。再構築は 8 枠上限の別レイアウト |
| +0x28 | DWORD | `m_field28` | `chunk+0x10` |
| +0x2c | int | `m_vertexCount` | `*(short*)(chunk+0x16) * 3` |
| +0x30 | int | `m_numTex` | `(signed char)*(chunk+0x14)` |
| +0x34 | int | `m_numGroups` | `(signed char)*(chunk+0x15)` |
| +0x38 | int[4] | `m_counts` | グループ別カウント（short 値） |
| +0x48 | D3DTEXVERTEX* | `m_vertices` | チャンク内頂点列（非所有ポインタ） |

#### EffectElementB メンバ

| オフセット | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x18 | テクスチャ | `m_pTex` | キャッシュ照合結果 |
| +0x28 | WORD | `m_w28` | `chunk+0x10` |
| +0x2a | WORD | `m_numLod` | `chunk+0x12` |
| +0x2c | WORD | `m_w2c` | `chunk+0x14` |
| +0x2e | WORD | `m_w2e` | `chunk+0x16` |
| +0x4c | BYTE* | `m_chunk` | type 0x21 チャンク先頭 |

#### EffectElementC メンバ

| オフセット | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x14 | テクスチャ | `m_pTex` | キャッシュ照合結果 |
| +0x24 | BYTE* | `m_chunk` | type 0x25 チャンク先頭 |
| +0x28 | WORD | `m_w28` | `short *(chunk+0x10)` |
| +0x2a | WORD | `m_w2a` | `*(WORD*)(chunk+0x12)` |
| +0x2c | WORD | `m_w2c` | `(short)*(chunk+0x14)` |
| +0x2e | WORD | `m_w2e` | `*(WORD*)(chunk+0x16)` |
| +0x30 | DWORD* | `m_colors` | `chunk + 0x10 + (short)*(chunk+0x1c)` |
| +0x34 | WORD* | `m_indices` | `chunk + 0x10 + (short)*(chunk+0x18)` |
| +0x38 | float* | `m_uvs` | `chunk + 0x10 + *(short*)(chunk+0x1e)` |
| +0x3c | WORD | `m_triCount` | `*(WORD*)(chunk+0x1a)` |
| +0x40 | float* | `m_posA` | `chunk + 0x30` |
| +0x44 | float* | `m_posB` | `chunk + (m_w2c + 3) * 16` |

### 1.11 WaveBuffer（サウンド）

元クラスは vtable 0x430128（ADPCM, 0x178 バイト）/ 0x430140（PCM, 0x168 バイト）。
`+0x168..+0x174` の ADPCM 状態は **ADPCM のみ**。

| オフセット（元） | 型 | フィールド | 説明 |
|---|---|---|---|
| +0x00 | vptr | - | `~WaveBuffer` |
| +0x04 | int | `m_raw` | 0=ADPCM, 1=PCM |
| +0x08 | int | `m_size` | ファイル内データサイズ |
| +0x0c | int | `m_no` | 番号 |
| +0x10 | int | `m_channel` | チャンネル数 |
| +0x14 | int | `m_sample` | サンプル数 |
| +0x18 | int | `m_loop` | ループ位置 |
| +0x1c | int | `m_nazoLow` | サンプルレート下位 |
| +0x20 | int | `m_nazoHigh` | サンプルレート上位 |
| +0x24 | int | `m_nani2` | 予備 |
| +0x28 | int | `m_sps` | 予備 |
| +0x2c | int | `m_nani1` | 予備 |
| +0x30 | int | `m_bps` | 予備 |
| +0x34 | WAVEFORMATEX | `m_wavefmt` | PCM 形式情報 |
| +0x46 | char[256] | `m_filename` | spw パス |
| +0x148 | IDirectSoundBuffer* | `m_pDSB` | サウンドバッファ |
| +0x14c | HANDLE | `m_hEvent` | 位置通知イベント |
| +0x150 | HANDLE | `m_hThread` | ストリームスレッド |
| +0x154 | int | `m_next` | 次読み込み位置 |
| +0x158 | int | `m_buffersize` | バッファサイズ |
| +0x15c | int | `m_sampleperwrite` | 1 回の書き込みサンプル数 |
| +0x160 | IDirectSoundNotify* | `m_lpDSN` | 通知インターフェース |
| +0x164 | int | `m_abort` | スレッド終了要求 |
| +0x168..+0x174 | int[4] | `m_preR/prepreR/preL/prepreL` | ADPCM 状態（ADPCM のみ） |

vtable スロット（元）:
0: deleting dtor / 1: InitPlayback / 2: FirstFill / 3: ReadData /
4: ThreadProc / 5: SaveWaveData

- `SaveWaveData` は vtable スロット 5 に存在するが、現コードからは未参照。
- `.spw` ヘッダのフィールド読み取りは元実装で**符号付き char** を int 化する箇所があり
  （`nani1` 等）、再構築版の unsigned char と差が出る。
- 再生・停止呼び出し: `0x4019F0` は `IDirectSoundBuffer::Play(0, 0, DSBPLAY_LOOPING)`。
  Ghidra 名 `StopSound` は誤命名（`0x401920 CrearImg` が実質停止・破棄処理）。

---

## 2. 関数詳細（ユーザーコード 0x401000〜0x40671D、0x406720 未満）

### 2.1 ファイルアクセス

#### `InitFFXIDataFolder` (0x401000)
```
g_ffxiDir[0] = 0
RegOpenKeyExA(HKLM, "SOFTWARE\\PlayOnline\\InstallFolder", KEY_READ)
 → RegQueryValueExA("0001") → g_ffxiDir (512 bytes)
失敗 → MessageBoxA(案内) → GetCurrentDirectoryA(512, g_ffxiDir)
末尾が '\\' でなければ lstrcatA("\\")
```

#### `_GetFileNameFromIDsub(dwV, dwID)` (0x4010D0)
```
if (dwV == 0 || dwV > 5) return 0;
fname = g_ffxiDir + (dwV==1 ? "VTABLE.DAT" : "ROM{dwV}\\VTABLE{dwV}.DAT")
hFile = CreateFileA(fname, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING)
dwSize = GetFileSize(hFile)
SetFilePointer(dwID); ReadFile(1 byte → v); CloseHandle
if (dwRead != 1 || dwID >= dwSize || v == 0) return 0;

fname = g_ffxiDir + (dwV==1 ? "FTABLE.DAT" : "ROM{dwV}\\FTABLE{dwV}.DAT")
hFile = CreateFileA(...)
SetFilePointer(dwID * 2); ReadFile(2 bytes → f); CloseHandle
if (dwRead != 2) return 0;
return MAKELONG(f, v);  // HIWORD=v (ROM番号), LOWORD=f (ファイル番号)
```
- ROM1 のみ `ROM\` サブディレクトリなしの `VTABLE.DAT` / `FTABLE.DAT`。

#### `GetFIDFromID(dwID)` (0x401280)
```
for (v = 5; v >= 1; --v) {
    id = _GetFileNameFromIDsub(v, dwID);
    if (id != 0) return id;
}
return 0;
```

#### `GetFileNameFromID(filename, dwID)` (0x4012E0)
```
id = GetFIDFromID(dwID);
if (!id) return FALSE;
no = LOWORD(id); ver = HIWORD(id);
if (ver == 1) wsprintfA(filename, "%sROM\\%d\\%d.DAT", g_ffxiDir, no/0x80, no%0x80);
else          wsprintfA(filename, "%sROM%d\\%d\\%d.DAT", g_ffxiDir, ver, no/0x80, no%0x80);
return TRUE;
```

#### `FFXIFile::LoadFile` (0x401360)
```
pData = NULL;
if (pdat) delete[] pdat; pdat = NULL;
dwSize = 0; pData = NULL;
hFile = CreateFileA(filename, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE)
if INVALID return false;
size = GetFileSize(hFile); dwSize = size; pdat = new BYTE[size];
ReadFile(hFile, pdat, dwSize);            // 読み取りバイト数は未検証
GetFileTime → FileTimeToLocalFileTime → FileTimeToSystemTime(&filetime)
CloseHandle; return true;
```

#### `FFXIFile::Load(fno)` (0x401440)
```
dwSize = 0; if (pdat) delete[] pdat; pdat = NULL; pData = NULL;
if (!GetFileNameFromID(filename, fno)) return false;
return LoadFile();
```

#### `FFXIFile::FindChunk(id, type)` (0x402D00)
```
if (!pdat) return NULL;
p = pdat;
while (p) {
    h = (DATHEAD*)p;
    if (h->id == id && (type < 0 || (h->type & 0x7f) == type)) return h;
    next = (*(DWORD*)(p+4) >> 7) & 0x7ffff;
    if (next == 0) return NULL;
    p += next * 16;
    if (p >= pdat + dwSize) return NULL;
}
```

### 2.2 グラフィックス基盤

#### `InitD3D(hwnd)` (0x401740)
```
if (g_bSetupOK) return TRUE;
if (g_pD3D) return FALSE;
g_pD3D = Direct3DCreate9(D3D_SDK_VERSION);
GetAdapterDisplayMode(D3DADAPTER_DEFAULT, &dm);
ZeroMemory(&pp, sizeof(pp));
pp.Windowed = TRUE;
pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
pp.BackBufferFormat = dm.Format;
pp.EnableAutoDepthStencil = TRUE;
pp.AutoDepthStencilFormat = D3DFMT_D16;
pp.BackBufferCount = 1;
pp.hDeviceWindow = hwnd;
// 元: D3DPRESENT_PARAMETERS の hDeviceWindow 設定（D3D8→D3D9 で型のみ変更）
flgSoft = GetPrivateProfileIntA("GENERIC","LEVEL",1,".\\ffxitool.ini");
wsprintfA(buff,"%d",flgSoft);
WritePrivateProfileStringA("GENERIC","LEVEL",buff,".\\ffxitool.ini");
CreateDevice(HAL, HW) → 失敗なら HAL, SW → 失敗なら REF, SW
// 元 D3D8 も同じ 3 段フォールバック（HAL+HW → HAL+SW → REF+SW）
GetDeviceCaps(&g_d3dCaps);
g_bSetupOK = TRUE; return TRUE;
```
- `ini` の `LEVEL` は読み書きされるがデバイス選択には**使われない**（元実装も同様）。
- `Direct3DCreate9` 失敗は元・再構築とも検査して FALSE を返す（GetAdapterDisplayMode 失敗も同様）。

#### `CreatTex(dat)` (0x401580)
```
xx = *(UINT*)(dat+4); yy = *(UINT*)(dat+8);
if (*(DWORD*)(dat+0x28) == 'DXT3') {
    CreateTexture(xx, yy, 1, 0, D3DFMT_DXT3, MANAGED, &pTex, NULL)
    LockRect(0,&rc,NULL,0); CopyMemory(rc.pBits, dat+0x28+12, (xx/4)*(yy/4)*16); UnlockRect
    return pTex;
}
if (*(DWORD*)(dat+0x28) == 'DXT1') {
    CreateTexture(xx, yy, 1, 0, D3DFMT_DXT1, MANAGED, &pTex, NULL)
    LockRect; CopyMemory(rc.pBits, dat+0x28+12, (xx/4)*(yy/4)*8); UnlockRect
    return pTex;
}
CreateTexture(xx, yy, 1, 0, D3DFMT_A8R8G8B8, MANAGED, &pTex, NULL)
LockRect;
pal = (DWORD*)(dat+0x28);
idx = (BYTE*)(dat+0x28+0x400);
for (jy=0; jy<yy; jy++)
  for (jx=0; jx<xx; jx++)
    pp[(yy-jy-1)*xx+jx] = pal[idx[jy*xx+jx]];   // 行を上下反転
UnlockRect; return pTex;
```
- **Levels**: 元 D3D8 は `0`（全ミップレベル生成）、再構築版 D3D9 は `1`（トップのみ）。
  挙動差として残る（ミップフィルタ使用時）。
- Texture フォーマット TAG 比較は元・再構築とも `'DXT3'`/`'DXT1'` マルチキャラクタ
  リテラル（値は `0x44585433`/`0x44585431`）。`MAKEFOURCC('D','X','T','3')` は
  `0x33545844` で別値になるため**変更しないこと**（§1.1 の multichar 回避原則の例外。
  `'main'` のみ `MAKEFOURCC` が必要）。

#### `RegisterTextureChunk(payload)` (0x402DF0)
```
// 元実装に件数上限チェックなし。再構築版は以下を追加:
if (g_texCount >= MAX_TEXTURES) return FALSE;
e = g_texCache[g_texCount];
memcpy(e.id, payload + 1, 16);
e.used = 0;
e.pTex = CreatTex((LPSTR)(payload + 0x11));
if (!e.pTex) return FALSE;
g_texCount++;
return TRUE;
```

### 2.3 エフェクトデータ解析

#### `FindMainChunk(e, file, id)` (0x403AC0)
```
if (!file->pdat || file->dwSize == 0) return FALSE;
p = file->pdat;
flags = *(DWORD*)(p+4);
next = (flags >> 7) & 0x7ffff;
if (next == 0 || file->dwSize < next*16 || (flags & 0x7f) != 1) return FALSE;
file->pData = p;
loop:
    chunkFlags = *(DWORD*)(p+4); chunkId = *(DWORD*)p;
    if ((chunkFlags & 0x7f) == 7 && chunkId == id) {
        e->file = file;
        return SetupMainChunk(e, p);
    }
    nxt = (*(DWORD*)(file->pData+4) >> 7) & 0x7ffff;
    if (nxt == 0) return FALSE;
    p2 = file->pData + nxt*16;
    if (p2 >= file->pdat + file->dwSize) return FALSE;
    file->pData = p2; p = p2;
```

#### `SetupMainChunk(e, chunk)` (0x403A70)
```
e->mainChunk = chunk;
e->table04 = chunk + *(DWORD*)(chunk + 0x20);   // 保存のみ・未使用
e->timeline = chunk + *(DWORD*)(chunk + 0x24);
e->table0c = chunk + *(DWORD*)(chunk + 0x28);   // 保存のみ・未使用
e->mainValue = *(int*)(chunk + 0x2c);           // 保存のみ
e->eventTime = 0; e->frame = 0;
e->groupCount = 0; e->subCount = 0; e->soundCount = 0;
return TRUE;
```

#### `ParseEffectGroupChunk(g, chunk)` (0x4041B0)
- 詳細は機能設計 F-09 のとおり。実装上の注意:
  - 4 リストのポインタは `chunk + *(DWORD*)(chunk+0x80/0x84/0x88/0x8c)`。
  - リスト走査は `p += (p[1] & 0x1f) * 4`、`type = *p` が 0 になるまで。
  - `list2` の type 1 レコード:
    - `rec+0x0c`: 参照 ID（DWORD）
    - `rec+0x20` / `rec+0x21`: kind バイト（判定は `rec+0x21`）
    - `rec+0x22`: `particleLife`（USHORT）
    - **クラス割り当て（原始資料で確定）**:
      - kind `0x0B` → `FindChunk(id, 0x1F)` → **EffectElementA**（ctor `0x403C40`, vtable `0x430204`）
      - kind `0x0E` → `FindChunk(id, 0x21)` → **EffectElementB**（ctor `0x402F60`, vtable `0x4301DC`）
      - kind `0x1D` → `FindChunk(id, 0x25)` → **EffectElementC**（インライン ctor, vtable `0x4301EC`）
      - kind `0x3D` → 描画エレメントではなくサウンド参照。`CreateEffectGroup()` が `FindChunk(id, 0x3D)` でサウンドチャンクを取得し `SpawnSoundElement(e, rec+0x22, id)` を呼ぶ
    - 参照チャンク未検出時はデバッグログ追記、`element` は設定されない（kind `0x3D` は対象外）
    - **現行再構築ソースは `0x0B → EffectElementC`、`0x1D → EffectElementA` と逆転しており
      要修正（描画未達の直接原因候補）**
  - `list2` の type `0x21〜0x2F` / `0x33〜0x36` / `0x39`:
    - `rec+0x08` の ID で type `0x19` チャンクを探索
    - `table5[type] = chunk + 0x10`
  - 未知 type は `LogAppend("%4.4s:[n] type%02X Unknown. Doesnt work\r\n", ...)`。

#### `LoadEffectGroup(g, file, id)` (0x4046D0)
```
if (!file->pdat || !file->dwSize) return FALSE;
flags = *(DWORD*)(file->pdat+4);
if ((flags & 0x7f) != 1 || ((flags>>7)&0x7ffff)==0 || ((flags>>7)&0x7ffff)*16 > file->dwSize)
    return FALSE;
chunk = file->FindChunk(id, 5);
if (!chunk) return FALSE;
g->file = file;
return ParseEffectGroupChunk(g, (BYTE*)chunk);
```

#### `CreateEffectGroup(e, duration, id)` (0x4055A0)
```
// 元は主要フィールドのみ初期化（table 類は ParseEffectGroupChunk でゼロクリア）。
// 再構築版は ZeroMemory(g, sizeof(EffectGroup))。SpawnSubEffect/SpawnSoundElement も同様。
g = new EffectGroup(); ZeroMemory(g, sizeof(EffectGroup));
g->duration = duration;
e->groups[e->groupCount++] = g;
LoadEffectGroup(g, e->file, id);
// 再構築版: list2 の type 1 / kind 0x3D レコードをサウンドとして SpawnSoundElement する
```

#### `SpawnSubEffect(e, param, id)` (0x403B90)
```
sub = new Effect(); ZeroMemory(sub, sizeof(Effect));
e->subEffects[e->subCount++] = sub;
FindMainChunk(sub, e->file, id);
```

#### `SpawnSoundElement(e, maxTime, id)` (0x403BE0)
```
s = new SoundElement(); ZeroMemory(s, sizeof(SoundElement));
s->maxTime = maxTime;
e->sounds[e->soundCount++] = s;
ParseSoundElement(s, e->file, id);
```

#### `ParseSoundElement(s, file, id)` (0x403800) / `InitSoundElement(s, chunk)` (0x403790)
```
if (!file->pdat || !file->dwSize) return FALSE;
flags = *(DWORD*)(file->pdat+4);
if ((flags & 0x7f) != 1 || ((flags>>7)&0x7ffff)==0) return FALSE;
// 元はさらに ((flags>>7)&0x7ffff)*16 > file->dwSize も検証（再構築版は欠落 → 追加要）
chunk = file->FindChunk(id, 0x3d);
if (!chunk) return FALSE;
s->file = file;
s->chunk = chunk; s->curTime = 0;
no = *(DWORD*)(chunk + 0x18);
s->soundNo = no;
if (LoadSe(no, fname)) s->wave = ImgLoad(fname);
return TRUE;
```

### 2.4 エレメント（Setup / Draw）

#### EffectElementA（vtable 0x430204、kind 0x0B、type 0x1F、ctor 0x403C40）
- **Setup (0x403C80)**:
  ```
  m_field28 = *(DWORD*)(chunk+0x10);
  m_numTex = (int)*(signed char*)(chunk+0x14);
  m_numGroups = (int)*(signed char*)(chunk+0x15);
  m_vertexCount = (int)*(short*)(chunk+0x16) * 3;
  sum = 0;
  for (i=0; i<4; i++) {
      if (m_numTex + m_numGroups <= i) break;
      m_counts[i] = *(short*)(chunk+0x16 + i*2);
      sum += m_counts[i];
  }
  if (m_vertexCount != sum * 3) LogAppend("... data missmatch ...");
  local_c = 0x1e;
  for (i=0; i<m_numTex; i++) {
      m_textures[i] = FindCachedTexture(chunk + local_c);  // 元は無制限、再構築版は 8 本上限
      local_c += 0x10;
  }
  m_vertices = (D3DTEXVERTEX*)(chunk + local_c);
  CreateVertexBuffer(m_vertexCount*0x24, 0, D3DFVF_TEXVERTEX, MANAGED, &m_pVB, NULL);
  Lock / CopyMemory / Unlock
  ```
- **Draw (0x403E20)**:
  ```
  if (!m_vertices) return FALSE;
  SetFVF(0x152);
  temp = new D3DTEXVERTEX[m_vertexCount + 0x32];
  memcpy(temp, m_vertices, m_vertexCount * 0x24);
  if (m_color != 0x80808080) {
      for each vertex:
          temp[i].color = MulColorARGB(temp[i].color, m_color);
          temp[i].tu += m_uvU; temp[i].tv += m_uvV;
  }
  v = 0; drawnGroups = 0;
  for (i=0; i<m_numTex; i++) {
      SetTexture(0, m_textures[i]);
      DrawPrimitiveUP(TRIANGLELIST, m_counts[i], temp + v*3, 0x24);
      v += 1 + m_counts[i]; drawnGroups++;      // 1 頂点分のギャップ
  }
  if (m_numGroups) SetTexture(0, NULL);
  for (k=0; k<m_numGroups; k++) {
      DrawPrimitiveUP(TRIANGLELIST, m_counts[drawnGroups+k], temp + v*3, 0x24);
      v += 1 + m_counts[drawnGroups+k];
  }
  delete[] temp;
  ```
- バッファは `D3DTEXVERTEX` 36 バイト（0x24）、FVF は 0x152。
  Setup で作る VB は Draw で未使用。`m_vertices` はチャンク内非所有ポインタ。

#### EffectElementB（vtable 0x4301DC、kind 0x0E、type 0x21、ctor 0x402F60）
- **Setup (0x402FA0)**:
  ```
  m_chunk = chunk;
  m_w28 = *(WORD*)(chunk+0x10);
  m_numLod = *(WORD*)(chunk+0x12);
  m_w2c = *(WORD*)(chunk+0x14);
  m_w2e = *(WORD*)(chunk+0x16);
  m_pTex = FindCachedTexture(chunk+0x18);
  ```
- **Draw (0x403030)**:
  ```
  if (!m_chunk) return FALSE;
  SetTexture(0, m_pTex); SetFVF(0x142);
  block = m_chunk + 0x28; sel = 0;
  if (m_numLod <= 0) return TRUE;             // 描画なし（元も TRUE）
  while ((float)sel / (float)m_numLod < t) {
      c = *(short*)(block+2);
      sel++;
      block += 4 + c*0x90;
      if (m_numLod <= sel) return TRUE;       // 早期終了
  }
  count = *(short*)(block+2);
  raw = new BYTE[count*0x90];
  memcpy(raw, block+4, count*0x90);
  for (i=0; i<count*6; i++) {                 // 全頂点に無条件
      color = MulColorARGB(color, m_color);
      u += m_uvU; v += m_uvV;
  }
  DrawPrimitiveUP(TRIANGLELIST, count*2, raw, 0x18);
  delete[] raw;
  ```

#### EffectElementC（vtable 0x4301EC、kind 0x1D、type 0x25、インライン ctor）
- **Setup (0x403580)**:
  ```
  m_chunk = chunk;
  m_chunkSize = ((*(DWORD*)(chunk+4) >> 7) & 0x7ffff) * 16;  // 再構築版の追加（現状未使用）
  m_w28 = *(short*)(chunk+0x10);
  m_w2a = *(WORD*)(chunk+0x12);
  m_w2c = (short)*(DWORD*)(chunk+0x14);        // 低 16bit を short として使用
  m_w2e = *(WORD*)(chunk+0x16);
  m_indices = (WORD*)(chunk + 0x10 + (short)*(DWORD*)(chunk+0x18));
  m_triCount = *(WORD*)(chunk+0x1a);
  m_colors = (DWORD*)(chunk + 0x10 + (short)*(DWORD*)(chunk+0x1c));
  m_uvs = (float*)(chunk + 0x10 + *(short*)(chunk+0x1e));
  m_pTex = FindCachedTexture(chunk+0x20);
  m_posA = (float*)(chunk + 0x30);
  m_posB = (float*)(chunk + (m_w2c + 3) * 16);
  ```
- **Draw (0x403650)**:
  ```
  if (!m_chunk) return FALSE;
  SetTexture(0, m_pTex); SetFVF(0x142);
  numVerts = m_triCount * 3;
  buf = new SimpleVertex[numVerts]; ZeroMemory(buf, numVerts * 0x18);  // ZeroMemory は再構築版の追加
  for (i=0; i<numVerts; i++) {
      // 再構築版の安全ガード:
      // 対象は g_effectFile 全体 (pdat .. pdat+dwSize)。
      // 範囲外ポインタ/インデックスはスキップし、その頂点はゼロのまま残す。
      idx = m_indices[i];
      a = m_posA + idx*3; b = m_posB + idx*3;
      buf[i].x = a[0] + (b[0]-a[0])*t;
      buf[i].y = a[1] + (b[1]-a[1])*t;
      buf[i].z = a[2] + (b[2]-a[2])*t;
      buf[i].u = m_uvs[i*2+0] + m_uvU;
      buf[i].v = m_uvs[i*2+1] + m_uvV;
      buf[i].color = MulColorARGB(m_colors[i], m_color);
  }
  DrawPrimitiveUP(TRIANGLELIST, m_triCount, buf, 0x18);
  ```

### 2.5 パーティクル / 更新

#### `UpdateParticle(g, p)` (0x403880)
```
if (p->age < g->particleLife) {
    if (g->table3[2])  p->pos[0..2] += p->dpos[0..2];
    if (g->table3[5])  p->rot[0..2] += p->drot[0..2];
    if (g->table3[8])  p->scale[0..2] += p->dscale[0..2];
    if (g->table3[0x27]) p->uv[0] += p->duv[0];
    if (g->table3[0x28]) p->uv[1] += p->duv[1];
    p->age++;
}
```
- 寿命切れ要素の削除は `_memmove(..., (count - i) * 4)` で 1 要素多くコピー（元）。
  再構築版は `count - i - 1`。

#### `UpdateParticleSystem(g)` (0x404750)
- 全体フローは機能設計 F-12。個別チャンクの意味:

| table2/table3 の type | 用途 | 読み込み位置 |
|---|---|---|
| 1 | 初期位置 | rec+0x14/+0x18/+0x1c |
| 2 / 3 | 位置速度（固定 / ランダム） | rec+4/+8/+0xc |
| 0x0b / 0x0c | 回転速度（固定 / ランダム） | rec+4/+8/+0xc |
| 0x12 / 0x13 | スケール速度（固定 / ランダム） | rec+4/+8/+0xc |
| 0x06 | ランダム半径＋回転オフセット | rec+4（半径係数）, rec+8（基準半径） |
| 0x07 | 方向インパルス | rec+0xc / +0x10 / +0x14（軸成分） |
| 0x08 / 0x41 | 速度（固定 / ランダム加算） | rec+4 |
| 0x09 / 0x0a | 回転初期値（固定 / ランダム加算） | rec+4/+8/+0xc |
| 0x0f / 0x10 / 0x11 | スケール初期値（固定 / ランダム加算 / 共通ランダム） | rec+4/+8/+0xc |
| 0x1f | 螺旋運動 | rec+4, +8, +0xc, +0x10, +0x14, +0x20, +0x24, +0x2c |
| 0x1e | ブレンド方法マスク（描画時） | rec+4 |
| 0x16 | 基本色（描画時） | rec+4 |
| 0x21〜0x23 | 位置キーフレーム（描画時） | table5[type] |
| 0x24〜0x26 | 回転キーフレーム | table5[type] |
| 0x27〜0x29 | スケールキーフレーム | table5[type] |
| 0x2a〜0x2d | 青/緑/赤/アルファキーフレーム | table5[type] |
| 0x2e / 0x2f | UV キーフレーム | table5[type] |
| table3 0x27 / 0x28 | UV 速度（初期値 rec+4） | table3 |
| table3 2 / 5 / 8 / 0x27 / 0x28 | 更新有効フラグ | table3 |

- 詳細式（レビューで逆アセンブリから確定した分）:
  - **type 6**: `r = rec[8] + rand()*RAND_SCALE*rec[4]`、
    ベクトル `(r, 0, 0)` を `D3DXMatrixRotationYawPitchRoll(乱数角3つ)` で回転し、
    結果を位置に加算。乱数消費は本 type で 4 回（r 用 1 + 角 3）。
  - **type 7**: `(1, 0, 0)` を乱数回転 → 成分乗算
    `(dir.x*rec+0xc, dir.y*rec+0x10, dir.z*rec+0x14)` → 正規化 →
    `pos += dir * (particleLife+1) * speed`、`dpos -= dir * speed`。
    基準位置 Y を掛ける処理は存在しない（Ghidra decompile の
    `local_100 * local_dc` はスタック変数の誤表示。asm 0x404B15〜0x404C65 で確認）。
  - **type 0x1F**: `rec+0x10` の項に `_DAT_004301FC = 0.0f` を乗算しており、
    Y 方向には加算されない。再構築版は `f14` をそのまま加算しており不一致。
  - 乱数: `rand() * RAND_SCALE`（`RAND_SCALE = 0x4301C0 ≈ 3.0518509e-5f`）。
    `srand` は呼ばれないため、**乱数消費順序が結果を左右**する。
  - 生成ループ: `curFrame < duration` かつ `curFrame % (*(WORD*)(chunk+0x76)+1) == 0`
    のとき `*(BYTE*)(chunk+0x78)+1` 個生成、ブロック内で `curFrame++`。
  - **元の評価順**: 各種初期化 → type 0x1F 螺旋処理（asm 0x404DE2〜0x404EB4）→
    `(table2[8] || table2[0x41]) && !table2[7]` の方向正規化
    （0x404EB5〜0x404FB4、螺旋移動後の pos から basePos を引いて正規化）。
    再構築版は方向正規化（Palladium.cpp 1929-1944）を 0x1F（1975-1990）より前に
    実行しており、両者を併用するレコードで dpos が異なる。
  - **再構築版の現状近似（要修正）**: type 6 は rec+4/+8 未使用・`(1,0,0)` 回転・
    乱数 3 回、type 7 は `(0,0,1)` 回転・軸スケール未使用・正規化なし、
    type 0x1F は Y 非加算の扱いが未反映。

#### `InterpKeyframe(key, t)` (0x403940)
```
t = clamp(t, 0.0, 1.0);
p = key; prev = key+1;
while (*p != 1.0f) {
    if (t == *p) break;
    if (*p <= t && t <= p[2])
        return (t - *p) * (p[3] - *prev) / (p[2] - *p) + *prev;
    prev = p + 3; p += 2;
}
return *prev;
```
- キーフレームは `(time, value)` の float ペア列、time==1.0 で終端。
  終端到達時の返り値は直前値。

#### `UpdateEffectFrame(e)` (0x4057A0)
```
if (!e->mainChunk) return FALSE;
rec = e->timeline;
if (rec && *rec != 0) {                       // ループではなく if
    delta = *(short*)(rec+4);
    arg   = *(short*)(rec+6);
    if (e->eventTime <= e->frame) {
        do {
            if (*rec == 0) break;
            if (*rec == 2)       CreateEffectGroup(e, arg, *(int*)(rec+8));
            else if (*rec == 3)  SpawnSubEffect(e, arg, *(int*)(rec+8));
            else if (*rec == 0x0a || *rec == 0x0b || *rec == 0x4a || *rec == 0x53 || *rec == 0x60) SpawnSoundElement(e, arg, *(int*)(rec+8));
            rec += (signed char)rec[1] * 4;  // 元: MOVSX。再構築版は unsigned char
            e->timeline = rec;
            e->eventTime += delta;
            delta = *(short*)(rec+4);
            arg   = *(short*)(rec+6);
        } while (e->eventTime <= e->frame && *rec != 0);
    }
    e->frame++;
}
for each group: UpdateParticleSystem
for each subEffect: UpdateEffectFrame
for each sound: if (chunk && curTime < maxTime) curTime++;
```
- 呼び出し側（メインループ）は 1 フレームに **2 回**呼ぶ。
- サブチャンクリストの長さ計算 `(byte1 & 0x1f) * 4` はタイムラインとは別物。

### 2.6 描画

#### `DrawParticleSprite(g, p)` (0x4050B0)
```
if (!g->chunk) return FALSE;
if (p->age < g->particleLife) {
    t = (float)p->age / (float)(g->particleLife + 1);
    pos = p->pos; rot = p->rot; scale = p->scale;
    if (g->table2[0x1e]) {
        mask = *(DWORD*)(g->table2[0x1e]+4);
        SetRenderState(D3DRS_BLENDOP, (mask&2)?REVSUBTRACT:ADD);
        SetRenderState(D3DRS_DESTBLEND, (mask&4)?INVSRCALPHA:ONE);
    }
    0x21..0x23: pos = InterpKeyframe(table5[...], t)
    0x24..0x26: rot = InterpKeyframe(table5[...], t)
    0x27..0x29: scale = InterpKeyframe(table5[...], t)
    // 色キーフレーム: 0x2a=Blue, 0x2b=Green, 0x2c=Red, 0x2d=Alpha
    if (g->table2[0x16] && g->element) {
        c = *(DWORD*)(g->table2[0x16]+4);
        SwapRedBlue(c);                       // R と B のみ入替、G 維持、alpha は旧 m_color の値保持
        element->SetAlpha((float)((c>>24)&0xff)/255.0f);
    }
    0x2a/0x2b/0x2c/0x2d: element->SetBlue/SetGreen/SetRed/SetAlpha(Interp)
    // Set* は正規化 float に 255.0f を乗算して int 切り捨て（元 0x402E60/90/C0/F0 の
    // FMUL [0x4301c8=255.0f] → __ftol2）。乗算を欠くと全アルファが 0 になり描画されない
    0x2e/0x2f: uv = Interp; element->m_uvU/V = uv
    // 元 asm 0x40543F〜0x405552 で確定:
    matWorld = Translation(0,0,0) * Scaling(scale)
             * RotY(rot[1]) * RotX(rot[0]) * RotZ(rot[2])
             * Translation(pos);
    SetTransform(D3DTS_WORLD, &matWorld);
    element->Draw(t);
}
```
- 元実装の行列は D3DX8 関数実行順で確定済み。再構築版の現在の
  `RotX → RotY` 順は誤り（要修正）。

#### `DrawEffectGroup(g)` (0x405610)
```
if (!g->chunk) return FALSE;
SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);           // 0xab = 1
SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);            // 0x1b = 1
SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);       // 0x13 = 5
SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);           // 0x14 = 2
SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE4X);   // 1 = 6
SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);     // 2 = 2
SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);     // 3 = 0
SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE4X);   // 4 = 6
SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);     // 5 = 2
SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);     // 6 = 0
SetTextureStageState(0, 0x10, 2);   // D3D8 D3DTSS_MAGFILTER = D3DTEXF_LINEAR
SetTextureStageState(0, 0x11, 2);   // D3D8 D3DTSS_MINFILTER = D3DTEXF_LINEAR
for each particle:
    SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    SetRenderState(D3DRS_ZENABLE, FALSE);
    DrawParticleSprite(g, particle);
```
- **D3D8→D3D9 の変換注意**:
  - `0x10` / `0x11` は D3D9 の `D3DTSS` ではない。
    `SetSamplerState(0, D3DSAMP_MAGFILTER(5), D3DTEXF_LINEAR(2))` と
    `SetSamplerState(0, D3DSAMP_MINFILTER(6), D3DTEXF_LINEAR(2))` に読み替える。
  - `D3DTA_DIFFUSE=0x00000000` / `D3DTA_CURRENT=0x00000001` は D3D8・D3D9 で共通。
    値変換は不要で、`D3DTA_DIFFUSE` シンボル指定のままで正しい。

#### `DrawEffectFrame(e)` (0x4058F0)
```
for each group: DrawEffectGroup(g)
for each subEffect: DrawEffectFrame(sub)
for each sound: if (s->chunk && !s->started && s->wave) { s->wave->Play(); s->started=1; }
```

#### `RenderFrame()` (0x405AB0)
- 詳細は機能設計 F-13。D3D9 ではフォント描画を `BeginScene`〜`EndScene` 内に置く。
- `GetClientRect` の矩形はメッセージ用（`top += height/3`）。デバッグログ HUD は
  **固定矩形 `{left=0, top=0, right=320, bottom=480}`、Format `0`、色 `0xFFFFFF00`**。
- Clear フラグ: `D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER` (3)、背景色 `0xff2a172d`。
- エフェクトなし: Clear 色 `0xff000000`、メッセージを
  `DT_CENTER(1)`・白（`0xFFFFFFFF`）で描画。
- 元 D3DX8 フォントは EndScene 後に `Begin`/`DrawText`/`End` を呼ぶ。
  再構築版 D3DX9 は `DrawTextA` を BeginScene 内で呼ぶ（差分）。
- **現行ソースの不一致（要修正）**: 再構築版は `DrawTextA(g_debugLog, -1, &rc, DT_CENTER, 0xFFFFFF00)`
  と 1/3 矩形・`DT_CENTER` を使用しており、元の固定矩形・Format 0 と異なる
  （色 `0xFFFFFF00` は一致）。
- D3D8 ステートの読み替え:
  - `D3DRS_SHADEMODE = 3`（`D3DSHADE_PHONG(3)` は D3D9 ヘッダにもあるが固定機能では非対応）
    → `D3DSHADE_GOURAUD(2)` にするか設定を外す。
  - `D3DRS_EDGEANTIALIAS(0x28) = 1` → D3D9 に同名ステートなし。
    `D3DRS_ANTIALIASEDLINEENABLE(176)` に読み替えるか設定を外す。
  - 現行ソースは `RenderFrame` で `(0x09,3)` と `(0x28,1)` をそのまま実行しており要修正。
  - `D3DRS_LIGHTING(0x89)=0`, `D3DRS_CULLMODE(0x16)=1` はそのまま D3D9 値と一致。
  - `D3DTA_DIFFUSE=0` は D3D8・D3D9 共通で値変換不要。

### 2.7 エフェクト管理

#### `LoadEffect()` (0x405E30)
- 詳細は機能設計 F-06。
- 4CC は `MAKEFOURCC('m','a','i','n')` を使用（元バイナリは定数 `0x6e69616d` を push）。
- タイトル形式:
  - 成功: `FFXITool5 %s [%d] %s %s`（名前、番号、短縮ファイル名、`Ver.8.02.05.0`）
  - 名前なし/失敗: `FFXITool5 [%d] %s %s`
- 名前が見つからない場合は **DAT ファイル先頭 4 バイト（4CC）を名前として補完**。

#### `FreeGroupData(g)` (0x403A00) / `FreeEffect(e)` (0x405990)
- `FreeGroupData`: 全パーティクル delete、element の `ReleaseChild()` + delete。
- `FreeEffect`: groups、subEffects（再帰）、sounds（`wave->CrearImg()` + delete）を解放し、
  `e->mainChunk = NULL`。
- 元実装はグループごとに `FreeMainChunkData` を 2 回呼ぶ等の細部あり。
- **元 WinMain は終了時に `FreeEffect` を呼ばない**（OS 終了任せ）。
  再構築版は音声スレッド停止のため終了時に追加（意図的差分）。
- 元の `WaveBuffer` deleting dtor (0x402CE0) は `CrearImg()` を呼ばない。
  再構築版は `~WaveBuffer()` が `CrearImg()` を呼ぶため、`FreeEffect` の
  `CrearImg()` と二重呼び出しになる（冪等なため実害は小さい）。

### 2.8 サウンド

#### `InitSoundDS` / `CleanUpDS` (0x4014A0 / 0x401540)
- DirectSoundCreate8(NULL, &g_pDSD, NULL) →
  `SetCooperativeLevel(hwnd, DSSCL_NORMAL)` →
  primary buffer (DSBCAPS_PRIMARYBUFFER) 作成。
- 元・再構築とも `g_pDSD` の NULL のみ検査（NULL なら 0 を返す）。
  `SetCooperativeLevel` / `CreateSoundBuffer` の HRESULT は未検査（両者同様）。
- CleanUp: primary → DirectSound8 を Release。

#### `WaveBuffer::Init(filename, header)` (0x402410)
- `BGMStream` / `SeWave` 判定、フィールドコピー
  - `nSamplesPerSec = (nazoLow + nazoHigh) & 0x7fffffff`
    （元はマスクあり。再構築 Palladium.cpp はマスクなし → 差分として要修正検討）
  - wFormatTag=PCM, nChannels=channel, wBitsPerSample=16,
    nBlockAlign=channel*16/8, nAvgBytesPerSec=nSamplesPerSec*nBlockAlign
- `wavefmt` 設定後 `InitPlayback()` 仮想呼び出し
- `CreateSoundBuffer`（`DSBCAPS_GETCURRENTPOSITION2 | LOCSOFTWARE | CTRLPAN |
  STICKYFOCUS | CTRLPOSITIONNOTIFY`）。元は CreateSoundBuffer 失敗チェックなし。
- `DSNEvent%x` イベント作成、`IDirectSoundNotify::SetNotificationPositions(2, ...)`
  （offset 0 と buffersize/2）。元は QueryInterface 失敗チェックなし。
- `FirstFill()`、`ResetEvent`、スレッド作成

#### `WaveBufferADPCM` (vtable 0x430128, 0x178 バイト)
- `InitPlayback` (0x4026A0): `buffersize = nBlockAlign << 15`, `sampleperwrite = 0x400`
- `FirstFill` (0x4026C0): `ReadData` → `Lock(0, buffersize/2)` →
  各サンプル `decodeADPCM` またはゼロ埋め → `Unlock`
- `ReadData` (0x401CE0): 0x30 + next*channels*9 から最大
  `sampleperwrite*channels*9` バイト読み込み、loop 対応
- `ThreadProc` (0x401FB0): 通知待ち→ResetEvent→ReadData→Lock→デコード→Unlock→
  idle カウント（`5 < idle` で終了、`idle==2` で Stop）→通知待ちループ
- `SaveWaveData` (0x4029C0): vtable スロット 5、現コードから未参照

#### `WaveBufferPCM` (vtable 0x430140, 0x168 バイト)
- `InitPlayback` (0x4027E0): `buffersize = nBlockAlign << 16`, `sampleperwrite = 0x8000`
- `FirstFill` (0x402800): `ReadData` → `Lock(0, buffersize/2)` → コピー＋ゼロ埋め → `Unlock`
- `ReadData` (0x401E50): 0x30 + next*nBlockAlign から読み込み、loop 対応
- `ThreadProc` (0x402180): PCM 版
- `SaveWaveData` (0x402AF0): vtable スロット 5、現コードから未参照

#### `decodeADPCM` (0x401A10)
```
Filter0[5] = { 0x0000, 0x00F0, 0x01CC, 0x0188, 0x01E8 }
Filter1[5] = { 0x0000, 0x0000, -0x00D0, -0x00DC, -0x00F0 }
for j = 0..7:
    c = in[0]; Scale = 0x0C - (c & 0x0F); Index = (c >> 4);
    if (Index < 5):
        c = in[j+1];
        Val = (c & 0x0F); if (Val >= 8) Val -= 16;
        tmp = (Val << Scale) + (preR*Filter0[Index] + prepreR*Filter1[Index])/256;
        prepreR = preR; preR = clamp(tmp); out[j*2*channels+0] = preR;
        Val = (c >> 4); if (Val >= 8) Val -= 16;
        tmp = (Val << Scale) + (preR*Filter0[Index] + prepreR*Filter1[Index])/256;
        prepreR = preR; preR = clamp(tmp); out[j*2*channels+channels] = preR;
        if (channels == 2) { 同様に in[9], in[j+10] で左チャンネル }
```
- クランプ: `> 0x7fff → 0x7fff`, `< -0x8000 → -0x8000`。
- 状態は `m_preR/m_prepreR/m_preL/m_prepreL`。状態リセットは独立関数ではなく
  `FirstFill_ADPCM` (0x4026C0) と `SaveWaveData_ADPCM` (0x4029C0) にインライン展開
  （`+0x168..+0x174` を 0 クリア）。`0x402CE0` は WaveBuffer の deleting destructor
  （vtable[0]）であり `decodeADPCMReset` ではない（ソースコメントも同様に誤記）。

#### `LoadSe(no, filename)` (0x4028F0)
```
for (i = 5; i >= 0; --i) {
    if (i == 0) wsprintfA(fname, "%ssound\\win\\se\\se%03d\\se%06d.spw", g_ffxiDir, no/1000, no);
    else        wsprintfA(fname, "%ssound%d\\win\\se\\se%03d\\se%06d.spw", g_ffxiDir, i, no/1000, no);
    if (CreateFileA(fname, 0, SHARE_READ|SHARE_WRITE, OPEN_EXISTING) != INVALID_HANDLE_VALUE) {
        CloseHandle; lstrcpyA(filename, fname); return TRUE;
    }
}
return FALSE;
```

#### `ImgLoad(fname)` (0x402BC0)
```
CreateFileA(fname, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING)
if (size < 0x31) return NULL;
ReadFile(header, 0x30);
raw = *(int*)(header + 0x0c);
if (raw == 0) obj = new WaveBufferADPCM();
else if (raw == 1) obj = new WaveBufferPCM();
else return NULL;
if (!obj->Init(fname, header)) { delete obj; return NULL; }
return obj;
```

### 2.9 WndProc / WinMain

#### `WndProc` (0x406120)
- キー処理は機能設計 F-02 の表のとおり。
- `WM_DESTROY`: `PostQuitMessage(0)`。
- `WM_SIZE`: `DefWindowProcA`。
- `WM_CREATE` / `WM_COMMAND`: 0 を返す。
- `k`/`m` のループは元は 1001 回（`iVar3=1000; while (0 <= iVar3)` 相当）。
  再構築版の現在の `for (i=0; i<1000; i++)` は 1000 回（要修正）。

#### `WinMain` (0x406350)
```
InitFFXIDataFolder();
hFont = CreateFontA(12, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0x30, "Arial");
WNDCLASSA wc = { ... WndProc, hIcon=LoadIconA(hInstance,"main"),
                 hCursor=LoadCursorA(NULL, IDC_ARROW),
                 hbrBackground=GetStockObject(BLACK_BRUSH),
                 lpszClassName="Palladium" };
if (!RegisterClassA(&wc)) { MessageBoxA("RegisterClass failed"); ExitProcess(1); }
g_hwndMain = CreateWindowExA(0, "Palladium", "FFXIエフェクトビュア",
                              WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                              0x280, 0x1e0, NULL, NULL, hInstance, NULL);
if (!g_hwndMain) return 0;
if (InitD3D(g_hwndMain)) { g_bD3DReady=1; D3DXCreateFontIndirectA(...); }
// フォント差分: 元は D3DXCreateFont(hDev, HFONT)（HFONT は CreateFontA(12,...,0x30,"Arial") 由来）。
// 再構築は D3DXFONT_DESCA（Height=12, Weight=FW_NORMAL, MipLevels=1, CharSet=DEFAULT_CHARSET,
// Quality=DEFAULT_QUALITY, Pitch=0x30, FaceName="Arial"）。
else MessageBoxA("Direct3D9の初期化に失敗・・(- -)");
if (!InitSoundDS(g_hwndMain)) MessageBoxA("DirectSound8の初期化に失敗・・(- -)");
ShowWindow(nCmdShow); UpdateWindow(); SetFocus();
effect.txt 読み込み（*EFFECT INFO、番号,名前）
LoadEffect();
dwTime = timeGetTime();
while (TRUE) {
    while (!PeekMessageA(&msg, NULL, 0, 0, 0)) {
        now = timeGetTime();
        if (now < dwTime) Sleep(2);
        else {
            if (g_pEffect) { UpdateEffectFrame(g_pEffect); UpdateEffectFrame(g_pEffect); }
            RenderFrame();
            dwTime += 0x21;                      // 33ms
            Sleep(1);
        }
    }
    if (!GetMessageA(&msg, NULL, 0, 0)) break;
    TranslateMessage(&msg); DispatchMessageA(&msg);
}
// 元: テクスチャキャッシュ全 Release → g_pFont->Release() →
//     DeleteObject(hFont) → CleanUpD3D() → CleanUpDS()
// 再構築: 上記に FreeEffect(g_pEffect); delete g_pEffect; を追加（意図的差分）
FreeEffect(g_pEffect); delete g_pEffect; g_pEffect=NULL;
テクスチャキャッシュ全 Release; g_texCount=0;
g_pFont->Release(); DeleteObject(hFont);
CleanUpD3D(); CleanUpDS();
return msg.wParam;
```

---

## 3. Direct3D 9 移植の詳細

### 3.1 インターフェース対応

| D3D8 | D3D9 | 備考 |
|---|---|---|
| `LPDIRECT3D8 g_pD3D` | `LPDIRECT3D9 g_pD3D` | `Direct3DCreate9(D3D_SDK_VERSION)` |
| `LPDIRECT3DDEVICE8 g_pD3DDevice` | `LPDIRECT3DDEVICE9 g_pD3DDevice` | `CreateDevice` |
| `D3DCAPS8` | `D3DCAPS9` | `GetDeviceCaps` |
| `IDirect3DTexture8*` | `IDirect3DTexture9*` | `CreateTexture(...,1,0,format,D3DPOOL_MANAGED,&tex,NULL)`（元 Levels=0 → 再構築 1） |
| `IDirect3DVertexBuffer8*` | `IDirect3DVertexBuffer9*` | `CreateVertexBuffer(...,&vb,NULL)` |
| `SetVertexShader(FVF)` | `SetFVF(FVF)` | 固定機能パイプライン |
| `ID3DXFont` (D3DX8) | `ID3DXFont` (D3DX9) | `D3DXCreateFontIndirectA`、`DrawTextA`（Begin/End なし） |
| `D3DXMatrix*` (D3DX8) | `D3DXMatrix*` (D3DX9) | 同名 API |
| `DSBCAPS_*` | 変更なし | DirectSound 8 のまま |

### 3.2 描画ステート

`DrawEffectGroup` / `DrawParticleSprite` / `RenderFrame` で設定する値:

| 元 D3D8 ステート / 値 | D3D9 での扱い |
|---|---|
| `D3DRS_LIGHTING` = FALSE | そのまま `D3DRS_LIGHTING = FALSE` |
| `D3DRS_ALPHABLENDENABLE` = TRUE | そのまま |
| `D3DRS_SRCBLEND` = `D3DBLEND_SRCALPHA`(5) | そのまま |
| `D3DRS_DESTBLEND` = `D3DBLEND_ONE`(2) / `D3DBLEND_INVSRCALPHA`(6) | そのまま |
| `D3DRS_BLENDOP` = `D3DBLENDOP_ADD`(1) / `D3DBLENDOP_REVSUBTRACT`(3) | そのまま |
| `D3DRS_CULLMODE` = `D3DCULL_NONE`(1) | そのまま |
| `D3DRS_ZENABLE` = FALSE | そのまま（D3D9 の `D3DZB_FALSE`） |
| `D3DRS_ZWRITEENABLE` = FALSE | そのまま |
| `D3DRS_SHADEMODE` = 3 (`D3DSHADE_PHONG`) | D3D9 ヘッダにも値はあるが固定機能では非対応。`D3DSHADE_GOURAUD`(2) または設定省略 |
| `D3DRS_EDGEANTIALIAS` 相当 `0x28` = 1 | D3D9 ではステート削除 / `D3DRS_ANTIALIASEDLINEENABLE`(176) に置換 |
| `D3DTSS_COLORARG2/ALPHAARG2` = 0 (`D3DTA_DIFFUSE`) | D3D8・D3D9 共通で `D3DTA_DIFFUSE=0`（`D3DTA_CURRENT=1` とは別物）。値変換不要 |
| `D3DTSS` 0x10 / 0x11 = 2 (D3D8 MAG/MINFILTER LINEAR) | `SetSamplerState(0, D3DSAMP_MAGFILTER=5/MINFILTER=6, D3DTEXF_LINEAR=2)` に移行 |
| `SetVertexShader(FVF)` | `SetFVF(FVF)` |

---

## 4. シーケンス詳細

### 4.1 エフェクト読み込みシーケンス

```
LoadEffect()
  ├─ FreeEffect(g_pEffect)
  ├─ g_texCache[0..g_texCount-1].pTex->Release()
  ├─ g_texCount = 0; g_debugLog[0] = 0
  ├─ g_effectFile.Load(g_effectNo)
  │   ├─ GetFileNameFromID(g_effectNo)
  │   │   ├─ GetFIDFromID: ROM5→1 で VTABLE/FTABLE 参照
  │   │   └─ wsprintfA("...ROMn\\dir\\file.DAT")
  │   └─ LoadFile: 全読み込み + SYSTEMTIME
  ├─ DAT 先頭チャンク検証 (type==1, next>0, next*16 <= size)
  ├─ チャンク走査:
  │   for each chunk:
  │     if (type & 0x7f == 0x20) RegisterTextureChunk(chunk+0x10)
  │       ├─ memcpy ID (16 bytes)
  │       └─ CreatTex(payload+0x11) → g_texCache[g_texCount].pTex
  ├─ new Effect (元は先頭 DWORD のみ 0 クリア、再構築は ZeroMemory)
  ├─ FindMainChunk('main', type 7) → SetupMainChunk
  ├─ effect.txt 名前一覧検索（g_effectNo、元は 4096 件）
  │   └─ 見つからなければ DAT 先頭 4 バイトを名前として使用
  └─ SetWindowTextA(g_hwndMain, title)
```

### 4.2 描画シーケンス（1 フレーム）

```
WinMain ループ:
  UpdateEffectFrame(g_pEffect)   // 1 回目
  UpdateEffectFrame(g_pEffect)   // 2 回目
  RenderFrame()
    ├─ if (!g_bD3DReady) return
    ├─ GetClientRect → 矩形 rc（top += height/3）※メッセージ用
    ├─ [エフェクトなし]
    │   ├─ Clear(0xff000000)
    │   ├─ BeginScene → EndScene
    │   ├─ font->DrawTextA("この番号のエフェクトはありません。", -1, &rc, DT_CENTER, 白)
    │   └─ Present
    └─ [エフェクトあり]
        ├─ D3DXMatrixLookAtLH(eye=(0,0.05,-5), at=(0,0,0), up=(0,-1,0))
        ├─ D3DXMatrixPerspectiveFovLH(fov=0.7853981, aspect=1.3333334, near=1, far=20)
        ├─ D3DXMatrixIdentity(World)   ※元は D3DXMatrixRotationYawPitchRoll(&w,0,0,0)、結果は単位行列
        ├─ SetTransform(VIEW/PROJECTION/WORLD)
        ├─ LightEnable(0,FALSE); SetRenderState(...)   // 上記 3.2 の読み替え
        ├─ Clear(0xff2a172d)
        ├─ BeginScene
        ├─ DrawEffectFrame(g_pEffect)
        │   for group: DrawEffectGroup
        │     ├─ SetRenderState(...); SetTextureStageState(...) / SetSamplerState(...)
        │     └─ for particle: SetRenderState(...) → DrawParticleSprite
        │          ├─ キーフレーム補間 / 色 / UV
        │          ├─ SetTransform(WORLD, &matWorld)
        │          └─ element->Draw(t) → DrawPrimitiveUP
        │   for subEffect: recursively DrawEffectFrame
        │   for sound: if (!started && wave) wave->Play(); started=1;
        ├─ font->DrawTextA(g_debugLog, -1, &hudRect{0,0,320,480}, 0, 0xFFFFFF00)
        ├─ EndScene → Present
```
- 元 D3DX8 フォントのデバッグログ描画は EndScene の後。

### 4.3 終了シーケンス

```
WM_DESTROY → PostQuitMessage → GetMessage==0 → ループ終了
  [元] テクスチャ全 Release → g_pFont->Release(); DeleteObject(hFont)
       → CleanUpD3D() → CleanUpDS() → return
  [再構築] 上記の前に追加:
       FreeEffect(g_pEffect)
         ├─ for groups: FreeGroupData(g) → particles delete, element ReleaseChild+delete; delete g
         ├─ for subEffects: FreeEffect(sub); delete sub
         └─ for sounds: wave->CrearImg(); delete wave; delete s
  CleanUpD3D(): pD3DDevice->Release(); pD3D->Release(); g_bSetupOK=FALSE
  CleanUpDS(): primary->Release(); pDSD->Release(); g_bDSOK=FALSE
```

---

## 5. エラー処理・境界条件（詳細）

| 場所 | 条件 | 処理 |
|---|---|---|
| `_GetFileNameFromIDsub` | dwV 範囲外 | 0 を返す |
| `_GetFileNameFromIDsub` | VTABLE 読めない / v==0 / dwID>=size | 0 を返す |
| `GetFIDFromID` | 全 ROM 失敗 | 0 |
| `GetFileNameFromID` | id==0 | FALSE |
| `FFXIFile::LoadFile` | CreateFile 失敗 | false |
| `FindMainChunk` | ルート/チャンクリスト不正 | FALSE（LoadEffect は失敗タイトル） |
| `ParseEffectGroupChunk` | 未知 type | `LogAppend` して継続 |
| `ParseEffectGroupChunk` | 参照チャンクなし | ログ追記、`element` は NULL のまま |
| `ParseSoundElement` | ルートチャンク不正 | 元は `next*16 <= size` も検証。再構築版は欠落（要修正） |
| `EffectElement*::Draw` | `m_chunk`/`m_vertices` なし | FALSE |
| `EffectElementA::Setup` / `Draw` | テクスチャ数 > 8 / カウント合計不一致 | 元は無制限（元の実体 4 枠を超え得る）。再構築版はテクスチャ 8 本上限、Draw のグループ描画ループは `ci >= 4` 打ち切り、Setup の不一致はログのみ |
| `EffectElementC::Draw` | インデックス/色/UV/位置がファイル範囲外 | 再構築版のみ: `g_effectFile` 全体に対するガードで該当頂点スキップ（ゼロのまま全三角形描画）。元は無検査でアクセス違反 |
| `UpdateParticleSystem` | `chunk`/`list2` なし | FALSE |
| `UpdateParticleSystem` | `particleCount` 上限超過 | 元・再構築とも未検査（配列 1024） |
| `CreateEffectGroup`/`SpawnSubEffect`/`SpawnSoundElement` | 配列上限超過 | 元・再構築とも未検査（各 256） |
| `LoadSe` | ファイルなし | FALSE |
| `ImgLoad` | サイズ < 0x31 / raw が 0,1 以外 | NULL |
| `InitSoundDS` | Create 失敗 | `g_pDSD` が NULL なら FALSE（メッセージ表示）。SetCooperativeLevel 等は未検査 |
| `InitD3D` | CreateDevice 全失敗 | FALSE（メッセージ） |

---

## 6. 検証設計

### 6.1 ビルド検証

- コマンド（MSBuild）:
  `MSBuild reconstructed\Palladium.sln /p:Configuration=Release /p:Platform=Win32`
- 合格: exit code 0、`reconstructed\Release\ffxitool5_rebuilt.exe` 生成。
- `reconstructed\build.bat` でも `reconstructed\ffxitool5_rebuilt.exe` が生成されること。
- 補助確認: 実行ファイルのインポートに `d3d9.dll` / `d3dx9_43.dll` / `dsound.dll` があり
  `d3d8.dll` を含まないこと。

### 6.2 起動・タイトル検証

- 起動して 4 秒後にウィンドウタイトルを取得。
- 期待値（エフェクト 2848）:
  `FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0`
- オリジナル `ffxitool5.exe` と一致すること。

### 6.3 描画検証

- 同一データ・同一エフェクト（2848）で、オリジナルと再構築版のスクリーンショットを取得し比較。
- 注意: オリジナルは現行 FFXI データでは起動後 4〜6 秒程度で `0xC0000005` により
  クラッシュする。比較はクラッシュ前の早いタイミングで行う。
- 確認項目:
  - 背景色 `0xff2a172d` が描画される
  - デバッグログが固定矩形（左上 320×480、左寄せ、黄色 `0xFFFFFF00`）で描画される
    （現行ソースは 1/3 矩形・DT_CENTER のため要修正）
  - **エフェクト本体（2848 の緑色シェル）が描画される**
  - テクスチャキャッシュ ID 照合で `EffectElementA`（kind 0x0B, type 0x1F）に
    テクスチャが正しく紐づくこと
  - パーティクルのワールド行列順 `Scale → RotY → RotX → RotZ → Translation` が反映されること
- 固定フレーム比較の可否: フレーム進行は経過時間依存のため完全な固定フレーム再現は
  現状難しく、複数時刻のスクリーンショット比較で評価する。厳密比較が必要なら
  テスト用フック（時刻固定）を別途検討する。

### 6.4 操作・音声検証

- キー送信（`Space`, `k`, `m`, `1`〜`0`, `Q`, `W`, `E`, `R`）でタイトルの番号が
  期待どおり変化すること。`k`/`m` は隣接する有効エフェクトへ移動することを確認。
- サウンド付きエフェクトで SE が再生され、エフェクト切替時にスレッドが終了し
  クラッシュ・ハングしないこと（`CrearImg` の待機処理）。

### 6.5 終了検証

- ウィンドウを閉じてプロセスが正常終了（exit code 0）すること。
- 終了時にクラッシュしないこと。

### 6.6 静的検証

- ソースに一時デバッグ出力（`DBG` / `dbg_render.txt` 等）が残っていないこと。
- ソース内の絶対パス出力がないこと。
- 設計書の kind 割り当て（0x0B→EffectElementA、0x1D→EffectElementC）と
  実装が一致すること。

---

## 7. 未確定事項・追加調査項目

1. **描画パリティの原因（最優先）**
   - オリジナルは緑色のシェルを描画し、再構築版は描画しない。
   - 最大の原因候補は `ParseEffectGroupChunk` の kind 割り当て逆転
     （再構築ソースが 0x0B→C / 0x1D→A になっている）。
   - 注: `_ghidra/REPORT.md` の「0x0B→vtable 0x4301EC」は誤り。本設計書
     （0x0B→0x430204、0x1D→0x4301EC）が実バイナリと一致する。
   - その他の調査対象:
     - テクスチャキャッシュ ID 照合（A は `chunk+0x1e+idx*0x10`、C は `chunk+0x20`）
     - `EffectElementC::Setup` の各ポインタ解釈（`m_indices`, `m_colors`, `m_uvs`,
       `m_posA`, `m_posB`）の妥当性
     - タイムライン生成結果のオリジナルとの一致
     - `DrawParticleSprite` のワールド行列順・カメラ・D3D9 ステート変換
     - 追加した範囲ガードが正常頂点までスキップしていないか
2. **パーティクル type 6/7/0x1F の式**
   - レビューで逆アセンブリから読み値を確定。再構築ソースの近似式を修正する必要あり
     （特に type 0x1F の Y 成分、type 6 の乱数消費順）。
3. **行列乗算順序**
   - 元 asm（0x40543F〜0x405552）から
     `Translation(0,0,0) * Scaling * RotY * RotX * RotZ * Translation(pos)` と確定。
     再構築ソースの `RotX → RotY` は要修正。
4. **範囲ガードの仕様**
   - オリジナル忠実（クラッシュ再現）か、ガード継続か要決定。
     現状は `EffectElementC::Draw` のみ・`g_effectFile` 全体・ゼロ頂点描画。
5. **サウンド**
   - 実機での再生、ADPCM デコード結果、スレッド終了、スレッド同期の確認。
   - `.spw` ヘッダの符号付き char 読みの一致確認。
6. **HUD フォント差**
   - D3DX8 と D3DX9 のフォントメトリクス差、EndScene 後描画 vs BeginScene 内描画の扱い。
7. **effect.txt 名前一覧の容量差**
   - 元 4096 件 / 再構築 4096 件（Task 5 で統一）、大小区別の `strncmp` に統一
     （MSVC CRT に `_strncmp` は存在しない）、カンマなし行の扱い。
8. **D3D9 差分**
   - `CreatTex` の Levels（元 0 / 再構築 1）、`D3DRS_SHADEMODE`、`D3DRS` 40、
     sampler state 移行、メッセージ文字列差、フォント生成（元 D3DXCreateFont(hDev, HFONT)
     vs 再構築 D3DXFont_INDIRECT/D3DXFONT_DESCA）の許容範囲。
   - `D3DTA_DIFFUSE=0` は D3D8・D3D9 共通で差分なし。
   - InitSoundDS 系は元・再構築とも `g_pDSD` の NULL のみ検査。
   - `.spw` の `nSamplesPerSec` は元が `& 0x7fffffff` あり、再構築はマスクなし。
   - `createEffectGroup` 等の ZeroMemory 差（元は主要フィールドのみ初期化）。
9. **デバッグ出力の除去**
   - 現在 `DBG()` と `dbg_render.txt` 出力がソースに残っている（承認後除去）。
