# effect_renew.txt パス直読みローダー設計

## 目的

`effect_renew.txt`（`path,name` 形式）だけを使ってエフェクト DAT を読み込み、
VTABLE/FTABLE によるファイル番号解決をアプリから完全に取り除く。

## 対象外

- `effect_renew.txt` を生成するツール（`tools/convert_effect_list.ps1`）は
  変換時のみ VTABLE/FTABLE を参照する。アプリ本体は参照しない。
- `effect.txt`（番号形式）の互換読み込みは行わない。
- DAT 内部のチャンク ID（エフェクト種別、サウンド参照など）は従来どおり。

## 採用方式

- リストは `effect_renew.txt` のみ。各行は `path,name`、カテゴリ行は `//カテゴリ名`。
- 同じ DAT パスを複数行が指してよい。行の同一性は `g_effectNames` の行 index で扱う。
- 選択中の行は `g_effectIndex`（0 始まりの行 index）で保持する。
- 読み込みは選択行の `path` を `FFXIFile::LoadDirect(path)` に渡し、
  `g_ffxiDir + path` を直接開く。
- VTABLE/FTABLE 関連の関数・`effect.txt` フォールバック・番号キー操作を削除する。

## データ構造

```c
struct EffectNameEntry
{
    char path[256];
    char name[64];
    int  category;   // g_categories の index。カテゴリ外は -1
};
```

`EffectNameEntry::no` は削除する。`g_effectNo` / `g_effectPathMode` は削除し、
`g_effectIndex` に置き換える（初期値 0）。

## 読み込み処理

`FFXIFile`:
- 残す: `LoadFile()`, `LoadDirect(const char* relPath)`, `FindChunk()`
- 削除: `Load(DWORD fno)`, `GetFIDFromID()`, `GetFileNameFromID()`,
  `_GetFileNameFromIDsub()`

`WinMain`:
- `effect_renew.txt` を UTF-8 として開く。無ければリストなしで起動する。
- `*EFFECT INFO` セクションの `path,name` 行を `g_effectNames` に追加する。
- INI の `PANEL_INDEX`（数値、0 始まり）が範囲内かつカテゴリ所属なら
  `g_effectIndex` に復元する。旧 `PANEL_EFFECT` は読まない。
- `PANEL_CATEGORY` の復元は従来どおり。

`LoadEffect`:
- `g_effectIndex` が範囲外なら失敗。
- 対象行の `path` で `LoadDirect` する。
- タイトルは `FFXITool5 <name> <relative path> Ver.8.02.05.0`。
  読み込み失敗時は `FFXITool5 <name> Ver.8.02.05.0`、
  main チャンク失敗時は `FFXITool5 <relative path> Ver.8.02.05.0`。

## パネル・INI

- `PopulatePanelList` は名前のみ表示する。
- リスト選択時は `ApplyPanelEffect(entryIndex)` で `g_effectIndex` を更新して読み込む。
- `PanelSelectedNameForEffect(int effectIndex)` は選択行の global index が
  `effectIndex` と一致する場合のみ名前を返す。
- `SyncPanelToCurrentEffect` は `g_effectIndex` の行をカテゴリ・リスト上で選択する。
- `SavePanelState` は `PANEL_INDEX` に `g_effectIndex` を保存する。
  `PANEL_CATEGORY` / `PANEL` は従来どおり。

## キー操作

- `k` / `m`: `g_effectIndex` を前後に移動し、読み込みに成功した行で止まる。
- `1`〜`0`, `Q`〜`R` の番号キーショートカットは削除する。
- Space: 現在行を再読み込みする。

## 検証

- `build.bat` でビルド成功。
- 隔離した一時ディレクトリで `effect_renew.txt` のみを置いて起動し、
  タイトルが `FFXITool5 ケアル ROM\10\9.DAT Ver.8.02.05.0` になること。
- `PANEL_INDEX=47` を INI に書いて起動し、シェルが読まれること。
- パネルのリスト先頭行が番号なしの `ケアル` であること。
