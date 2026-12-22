# エフェクト選択パネル設計

## 目的

`effect.txt` に定義されたカテゴリ(白魔法 / 黒魔法 / 忍術 / 歌 / 連携 / アビリティー / アイテム / その他)とエフェクト名を一覧から選び、
即座にエフェクトを切り替えられるパネルを追加する。現在は `k` / `m` / `1`〜`9` 等のキー操作のみで、
目的のエフェクト番号へ到達するには順送りが必要。

## 決定事項(ユーザー選択)

- パネルは **案3-B**: メインウィンドウが所有する独立のパレットウィンドウ(`WS_EX_TOOLWINDOW`)を右隣に置く。
  D3D9 の描画領域には重ねず、ちらつき・描画干渉を避ける。
- メインメニュー「表示(V)」→「エフェクトパネル(P)」(チェック式)で表示/非表示を切り替える。初期状態は表示。
- 行表示は `2801 ケアル`(番号 + 半角スペース + 名前)。
- 一覧の項目を選択した時点で即 `LoadEffect()` を実行する(ダブルクリック/Enter 確定は不要)。
- パネルの表示状態と選択状態を `ffxitool.ini` に保存し、次回起動時に復元する。

## 非目標

- パネル内への描画やカスタムスクロールバー(D3D オーバーレイ案は不採用)
- macOS 互換 / 既存のキー `k` / `m` / `1`〜`9` / `Q`〜`R` / Space の挙動変更
- パネルにフォーカスがある間のメインショートカットキー転送(エフェクト画面クリックで戻る)
- `effect.txt` のカテゴリ構成自体の編集機能

## 現状の構成(調査結果)

- メインウィンドウは `WinMain` で `CreateWindowExA("Palladium", ...)` により1枚だけ生成。メニューバーなし。`WM_SIZE` は `DefWindowProcA` に委譲。
- `InitD3D(g_hwndMain)` がメインウィンドウの HWND に直接 D3D9 デバイスを作成。`RenderFrame()` は `Present()` でクライアント領域全体を描画。
- `effect.txt` パーサは `*EFFECT INFO` セクションの `id,name` 行だけを `g_effectNames[]`(フラット配列)へ格納し、`//` 行をすべて無視している。
- `effect.txt` は UTF-8 で、読み込み時に名前を CP932 へ変換して `g_effectNames[].name` に保持している。
- `effect.txt` の `//` 行には 2 種類ある:
  - **カテゴリ見出し**: `//白魔法` など(カンマなし) = 8 個
  - **コメントアウトされた項目**: `//2910,br_s` など(カンマあり) = 無視する
- `ffxitool.ini` は現在 `[GENERIC] LEVEL` のみ(`InitD3D` 内で読み書き)。
- `g_effectNo` の初期値は `0xB20`(2848 = `シェル`)。

## 設計

### 1. データモデル(`effect.txt` パーサ拡張)

```cpp
struct EffectNameEntry {
    int  no;
    char name[64];
    int  category;   // 追加: g_categories のインデックス。カテゴリ外なら -1
};
#define MAX_EFFECT_CATEGORIES 16
struct EffectCategory {
    char name[64];
    int  first;      // g_effectNames 内の先頭インデックス
    int  count;      // このカテゴリの項目数
};
static EffectCategory g_categories[MAX_EFFECT_CATEGORIES];
static int g_categoryCount = 0;
```

- パース規則(`*EFFECT INFO` セクション内):
  - `//` で始まり、`//` 以降にカンマを含まない行 → カテゴリ名として `g_categories` に追加し、以降の項目をそのカテゴリに割り当てる。空行・BOM はスキップ。
  - `id,name` 行 → 従来どおり UTF-8→CP932 変換のうえ `g_effectNames` に追加し、`category` を設定。カテゴリより前の項目は `category = -1`(パネルには出さず、タイトル検索用のフラット配列には残す)。
- `g_effectNames` のフラット構造と既存のタイトル検索(`LoadEffect`)は維持する。
- 重複するエフェクト番号(例: 2967 サンダーIV / サンダーV、5160〜5163)は項目ごとに別行として扱う。
  パネル内の選択は**配列インデックス**で管理し、番号から同期するときは最初に一致した項目を選ぶ。

### 2. メニュー

`WinMain` でメニューをプログラム的に生成(`.rc` に日本語を置かず文字コード問題を回避):

```
表示(V)
  ☑ エフェクトパネル(P)   IDM_TOGGLE_PANEL (1001)
  ────
  終了(X)                IDM_EXIT (1002)
```

- `SetMenu(g_hwndMain, hMenu)` は `InitD3D` より前に呼ぶ(メニューバー分のクライアント縮小をバックバッファ生成に反映)。
- メイン `WndProc` の `WM_COMMAND` で:
  - `IDM_TOGGLE_PANEL`: パネルの表示状態を反転 → `ShowWindow` → `CheckMenuItem` 更新 → ini 保存
  - `IDM_EXIT`: `PostMessage(hWnd, WM_CLOSE, 0, 0)`
- `WM_DESTROY`: パネルウィンドウが存在すれば `DestroyWindow`。

### 3. パレットウィンドウ

- スタイル: `WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE` + `WS_EX_TOOLWINDOW`(タスクバー非表示)、オーナーは `g_hwndMain`。
- タイトル: `エフェクト一覧`。サイズ約 220×400(クライアント)。メインウィンドウの右隣に 8px 間隔で配置(画面外なら左側/クランプ)。
- 子コントロール:
  - カテゴリ: `COMBOBOX` `CBS_DROPDOWNLIST | WS_VSCROLL`(ID: `IDC_PANEL_CATEGORY`)
  - 項目: `LISTBOX` `LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL`(ID: `IDC_PANEL_LIST`)
  - 標準 LISTBOX のスクロールバー(▲▼とサム)をそのまま使う。
- フォント: `CreateFontA` で `MS Gothic` 9pt の `HFONT` を作り、両コントロールへ `WM_SETFONT`。
- パレット用ウィンドウクラス `"PalladiumPanel"` + `PanelWndProc` を追加。
- レイアウト: `WM_SIZE` でコンボは上部固定高、リストは残余全域へ `MoveWindow`。
- 閉じる操作(×ボタン / `WM_CLOSE`)は破棄せず非表示(`ShowWindow(SW_HIDE)`)にし、メニューのチェックを外して ini 保存。
- オーナー移動追従: メイン `WndProc` の `WM_MOVE` でパレットを同じ差分だけ移動(非表示なら何もしない)。

### 4. パネルの動作

- 初期化(`CreateEffectPanel`): カテゴリ一覧をコンボへ追加 → ini から表示状態・カテゴリ・エフェクト番号を読み込み → コンボ選択 → そのカテゴリの項目を `2801 ケアル` 形式でリストへ追加 → 起動エフェクトに対応する行を選択(スクロールして見える位置に)。
- カテゴリ変更(`CBN_SELCHANGE`): リストを `LB_RESETCONTENT` して該当カテゴリを再構築し、`g_effectNo` に一致する項目があれば選択。ini の `PANEL_CATEGORY` を更新。
- 項目選択(`LBN_SELCHANGE`): インデックスから項目の `no` を取り出し、`g_effectNo` と異なれば `g_effectNo = no; LoadEffect();`。ini の `PANEL_EFFECT` を更新。
- 外部からの変更との同期: `LoadEffect()` の末尾で `SyncPanelToCurrentEffect()` を呼び、
  - パネル未生成なら何もしない
  - `g_effectNo` に一致する項目のカテゴリ・インデックスを探し、見つかればコンボとリストの選択を更新(プログラム的更新による `LBN_SELCHANGE` の再入はガードフラグ `g_panelUpdating` で抑止)
  - 見つからなければ選択を解除
  - `k` / `m` / `1`〜`9` / `Q`〜`R` や起動時の `LoadEffect()` でもパネル表示が追従する。

### 5. 永続化(`ffxitool.ini`)

既存の `[GENERIC]` セクションに追記(`GetPrivateProfileIntA` / `WritePrivateProfileStringA`、パス `.\ffxitool.ini`):

| キー | 内容 | 既定値 |
|---|---|---|
| `PANEL` | パネル表示状態(1=表示, 0=非表示) | 1 |
| `PANEL_CATEGORY` | 選択中カテゴリの 0 始まりインデックス | 現在の `g_effectNo` を含むカテゴリ、無ければ 0 |
| `PANEL_EFFECT` | 最後に選択したエフェクト番号 | なし(未指定時は従来どおり `0xB20`) |

- 書き込みタイミング: パネル表示切替時、カテゴリ変更時、項目選択時。
- 読み込みタイミング: `CreateEffectPanel` 内。
- `PANEL_EFFECT` が有効(カテゴリ内に存在)なら、起動時の `g_effectNo` をその値にしてから `LoadEffect()` する。無効なら従来どおり `0xB20`。
- `PANEL_CATEGORY` が範囲外なら無視して既定値を使う。

### 6. 変更対象ファイル

| ファイル | 変更内容 |
|---|---|
| `Palladium.cpp` | パーサ拡張、カテゴリ配列、メニュー生成、パレットウィンドウ生成/Proc、`SyncPanelToCurrentEffect`、ini 読み書き、`WM_COMMAND`/`WM_MOVE`/`WM_DESTROY` 追加 |
| `ffxitool.ini` | 初回起動時に `PANEL` / `PANEL_CATEGORY` / `PANEL_EFFECT` が追記される |
| `README.md` | パネル・メニューの使い方と `ffxitool.ini` のキーを追記 |

### 7. 検証

1. `build.bat` でビルド成功。
2. 起動(パネルあり):
   - メイン右隣にパネルが表示され、コンボに 8 カテゴリ、リストに `2848 シェル` を含む行が並ぶ。
   - `ffxitool.ini` に `PANEL=1` / `PANEL_CATEGORY` / `PANEL_EFFECT` が書かれる。
3. メニュー「表示(V)」→「エフェクトパネル(P)」で非表示/再表示でき、チェック状態と `PANEL=` が同期する。
4. カテゴリを「黒魔法」に切替 → リストが入れ替わる → 項目クリックでウィンドウタイトルの番号・名前が変わり、エフェクトが切り替わる。
5. 終了→再起動で、パネルの表示状態・選択カテゴリ・選択エフェクトが復元される。
6. パネル非フォーカス時: `k` / `m` / `1`〜`9` が従来どおり動作し、パネルの選択表示が追従する。
7. 既存の `tools/verify_window.ps1 -WaitMs 2000 -Close` が `ALIVE=True` / `EXIT=0` で通る(タイトルが既定エフェクトのままなら OK。選択保存の影響で変わる場合は期待値どおりか確認)。
8. D3D 描画にちらつき・パネル消失がないこと(独立ウィンドウなので通常問題ない)。

## 未決事項・実装時の裁量

- パレットの正確な幅・高さ、配置間隔(220×400 / 8px を初期値)。
- 非表示状態で起動した場合もコンボ/リストの選択状態は生成時に復元しておく(再表示時に即引き継ぐ)。
- メインウィンドウが最小化されたときのパレットは非表示にせず独立維持でよい(オーナー付きなので前面には出ない)。
